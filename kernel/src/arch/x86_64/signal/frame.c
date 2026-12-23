#include <types.h>
#include <arch/signal.h>
#include <exec/process.h>
#include <exec/scheduler.h>
#include <mm/user.h>
#include <mm/pmm.h>

#define offsetof __builtin_offsetof
#define RED_ZONE_SIZE      128
#define FPSTATE_ALIGN      64
#define SIGINFO_SIZE       128
#define USER_EFLAGS_MASK   0x40DD5UL
#define HANDLER_CLEAR_FLAGS (0x100UL | 0x400UL | 0x4000UL)

typedef struct {
    uint64_t r8, r9, r10, r11, r12, r13, r14, r15;
    uint64_t rdi, rsi, rbp, rbx, rdx, rax, rcx, rsp, rip, eflags;
    uint16_t cs, gs, fs, ss;
    uint64_t err, trapno, oldmask, cr2;
    uint64_t fpstate;
    uint64_t reserved[8];
} sigcontext_t;

typedef struct {
    uint64_t flags;
    uint64_t link;
    uint64_t stack_sp;
    int32_t stack_flags;
    int32_t stack_pad;
    uint64_t stack_size;
    sigcontext_t mcontext;
    uint64_t sigmask;
} ucontext_t;

typedef struct {
    int32_t signo;
    int32_t err;
    int32_t code;
    int32_t pad;
    union {
        struct { int32_t pid; uint32_t uid; } sender;
        uint64_t addr;
    } u;
    uint8_t rest[SIGINFO_SIZE - 16 - 8];
} siginfo_t;

typedef struct {
    uint64_t pretcode;
    ucontext_t uc;
    siginfo_t info;
} rt_sigframe_t;

bool arch_user_mode(const registers_t* regs) {
    return (regs->cs & 3) == 3;
}

static void save_context(sigcontext_t* sc, const registers_t* r, sigmask_t oldmask, uint64_t fpstate) {
    *sc = (sigcontext_t){
        .r8 = r->r8, .r9 = r->r9, .r10 = r->r10, .r11 = r->r11,
        .r12 = r->r12, .r13 = r->r13, .r14 = r->r14, .r15 = r->r15,
        .rdi = r->rdi, .rsi = r->rsi, .rbp = r->rbp, .rbx = r->rbx,
        .rdx = r->rdx, .rax = r->rax, .rcx = r->rcx, .rsp = r->rsp,
        .rip = r->rip, .eflags = r->rflags, .cs = r->cs, .ss = r->ss,
        .err = r->err_code, .trapno = r->int_no, .oldmask = oldmask,
        .fpstate = fpstate,
    };
}

static siginfo_t build_siginfo(const sig_info_t* info) {
    siginfo_t out = { .signo = info->signo, .code = info->code };

    if (info->code > 0 && info->code != SI_KERNEL)
        out.u.addr = info->addr;
    else
        out.u.sender.pid = (int32_t)info->sender_pid;

    return out;
}

static uint64_t fpstate_area(uint64_t sp, size_t size) {
    return (sp - size) & ~(uint64_t)(FPSTATE_ALIGN - 1);
}

static uint64_t frame_address(uint64_t sp) {
    return ((sp - sizeof(rt_sigframe_t)) & ~(uint64_t)15) - 8;
}

static uint64_t pick_stack(process_t* proc, const sig_delivery_t* d, const registers_t* regs) {
    uint64_t sp = unix_signal_select_stack(proc, &d->action, regs->rsp);
    return sp == regs->rsp ? sp - RED_ZONE_SIZE : sp;
}

static void enter_handler(registers_t* regs, const sig_delivery_t* d, uint64_t frame) {
    regs->rsp = frame;
    regs->rip = d->action.handler;
    regs->rdi = d->signo;
    regs->rsi = frame + offsetof(rt_sigframe_t, info);
    regs->rdx = frame + offsetof(rt_sigframe_t, uc);
    regs->rax = 0;
    regs->rflags &= ~HANDLER_CLEAR_FLAGS;
}

static bool write_fpstate(process_t* proc, thread_t* thread, uint64_t addr, size_t size) {
    arch_fpu_save(thread->fpu_state);
    return copy_to_user(proc, (void*)addr, thread->fpu_state, size) == 0;
}

static void reset_fpu_for_handler(thread_t* thread) {
    arch_fpu_init_state(thread->fpu_state);
    arch_fpu_restore(thread->fpu_state);
}

bool arch_signal_setup_frame(registers_t* regs, process_t* proc, const sig_delivery_t* d) {
    thread_t* thread = scheduler_get_current_thread();
    size_t fpsize = arch_fpu_state_size();

    if (!(d->action.flags & SA_RESTORER) || !thread->fpu_state)
        return false;

    uint64_t sp = pick_stack(proc, d, regs);
    uint64_t fpstate = fpstate_area(sp, fpsize);
    uint64_t frame = frame_address(fpstate);

    rt_sigframe_t out = { .pretcode = d->action.restorer, .info = build_siginfo(&d->info) };
    out.uc.stack_sp = proc->signals.altstack_sp;
    out.uc.stack_size = proc->signals.altstack_size;
    out.uc.stack_flags = proc->signals.altstack_flags;
    out.uc.sigmask = d->saved_mask;
    save_context(&out.uc.mcontext, regs, d->saved_mask, fpstate);

    if (!write_fpstate(proc, thread, fpstate, fpsize))
        return false;
    if (copy_to_user(proc, (void*)frame, &out, sizeof(out)) != 0)
        return false;

    reset_fpu_for_handler(thread);
    enter_handler(regs, d, frame);
    return true;
}

static void restore_gprs(registers_t* r, const sigcontext_t* sc) {
    r->r8 = sc->r8; r->r9 = sc->r9; r->r10 = sc->r10; r->r11 = sc->r11;
    r->r12 = sc->r12; r->r13 = sc->r13; r->r14 = sc->r14; r->r15 = sc->r15;
    r->rdi = sc->rdi; r->rsi = sc->rsi; r->rbp = sc->rbp; r->rbx = sc->rbx;
    r->rdx = sc->rdx; r->rax = sc->rax; r->rcx = sc->rcx;
    r->rsp = sc->rsp; r->rip = sc->rip;
    r->rflags = (r->rflags & ~USER_EFLAGS_MASK) | (sc->eflags & USER_EFLAGS_MASK) | 0x202;
}

static bool restore_fpstate(process_t* proc, thread_t* thread, uint64_t addr) {
    if (!addr || !thread->fpu_state)
        return true;

    size_t size = arch_fpu_state_size();
    if (copy_from_user(proc, thread->fpu_state, (const void*)addr, size) != 0)
        return false;
    if (!arch_fpu_state_valid(thread->fpu_state))
        return false;

    arch_fpu_restore(thread->fpu_state);
    return true;
}

bool arch_signal_return(registers_t* regs, process_t* proc) {
    thread_t* thread = scheduler_get_current_thread();
    uint64_t frame = regs->rsp - sizeof(uint64_t);
    ucontext_t uc;

    if (copy_from_user(proc, &uc, (const void*)(frame + offsetof(rt_sigframe_t, uc)), sizeof(uc)) != 0)
        return false;
    if (!restore_fpstate(proc, thread, uc.mcontext.fpstate))
        return false;

    restore_gprs(regs, &uc.mcontext);
    unix_signal_mask_restore(proc, uc.sigmask);
    return true;
}

void arch_syscall_restart(registers_t* regs, uint64_t syscall_no, uint64_t arg1) {
    (void)arg1;
    regs->rip -= 2;
    regs->rax = syscall_no;
}

void arch_syscall_advance(registers_t* regs) {
    (void)regs;
}
