#include <types.h>
#include <arch/signal.h>
#include <arch/aarch64/context.h>
#include <arch/aarch64/fpu.h>
#include <exec/process.h>
#include <exec/scheduler.h>
#include <mm/pmm.h>
#include <mm/user.h>

#define offsetof __builtin_offsetof

#define SIGINFO_SIZE        128
#define SIGSET_PAD          120
#define FPSIMD_MAGIC        0x46508001U
#define VREGS_SIZE          (32 * 16)

typedef struct {
    uint32_t magic;
    uint32_t size;
    uint32_t fpsr;
    uint32_t fpcr;
    uint8_t  vregs[VREGS_SIZE];
} fpsimd_context_t;

typedef struct {
    fpsimd_context_t fpsimd;
    uint64_t         terminator[2];
} sigcontext_reserved_t;

typedef struct {
    uint64_t fault_address;
    uint64_t regs[31];
    uint64_t sp;
    uint64_t pc;
    uint64_t pstate;
    sigcontext_reserved_t reserved __attribute__((aligned(16)));
} sigcontext_t;

typedef struct {
    uint64_t flags;
    uint64_t link;
    uint64_t stack_sp;
    int32_t stack_flags;
    int32_t stack_pad;
    uint64_t stack_size;
    uint64_t sigmask;
    uint8_t sigset_pad[SIGSET_PAD];
    sigcontext_t mcontext __attribute__((aligned(16)));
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
    siginfo_t info;
    ucontext_t uc;
} rt_sigframe_t;

bool arch_user_mode(const registers_t* regs) {
    return (regs->spsr_el1 & AARCH64_SPSR_MODE_MASK) == AARCH64_SPSR_EL0T;
}

static siginfo_t build_siginfo(const sig_info_t* info) {
    siginfo_t out = { .signo = info->signo, .code = info->code };

    if (info->code > 0 && info->code != SI_KERNEL)
        out.u.addr = info->addr;
    else
        out.u.sender.pid = (int32_t)info->sender_pid;

    return out;
}

static void save_fpsimd(fpsimd_context_t* out) {
    aarch64_fpu_state_t state;
    arch_fpu_save(&state);

    out->magic = FPSIMD_MAGIC;
    out->size = sizeof(*out);
    out->fpsr = state.fpsr;
    out->fpcr = state.fpcr;
    memcpy(out->vregs, state.vregs, VREGS_SIZE);
}

static void restore_fpsimd(const fpsimd_context_t* in) {
    if (in->magic != FPSIMD_MAGIC || in->size != sizeof(*in)) return;

    aarch64_fpu_state_t state = { .fpsr = in->fpsr, .fpcr = in->fpcr };
    memcpy(state.vregs, in->vregs, VREGS_SIZE);
    arch_fpu_restore(&state);
}

static void save_context(sigcontext_t* sc, const registers_t* r) {
    memcpy(sc->regs, r->x, sizeof(sc->regs));
    sc->sp = r->sp;
    sc->pc = r->elr_el1;
    sc->pstate = r->spsr_el1;
    save_fpsimd(&sc->reserved.fpsimd);
}

static void restore_context(registers_t* r, const sigcontext_t* sc) {
    memcpy(r->x, sc->regs, sizeof(sc->regs));
    r->sp = sc->sp;
    r->elr_el1 = sc->pc;
    r->spsr_el1 = AARCH64_SPSR_EL0T | (sc->pstate & AARCH64_SPSR_NZCV);
    restore_fpsimd(&sc->reserved.fpsimd);
}

static uint64_t frame_address(uint64_t sp) {
    return (sp - sizeof(rt_sigframe_t)) & ~(uint64_t)15;
}

static uint64_t return_address(const sig_action_t* action) {
    return (action->flags & SA_RESTORER) ? action->restorer : SIGNAL_RETURN_TRAMPOLINE;
}

bool arch_signal_setup_frame(registers_t* regs, process_t* proc, const sig_delivery_t* d) {
    uint64_t sp = unix_signal_select_stack(proc, &d->action, regs->sp);
    uint64_t frame = frame_address(sp);

    rt_sigframe_t out = { .info = build_siginfo(&d->info) };
    out.uc.stack_sp = proc->signals.altstack_sp;
    out.uc.stack_size = proc->signals.altstack_size;
    out.uc.stack_flags = proc->signals.altstack_flags;
    out.uc.sigmask = d->saved_mask;
    save_context(&out.uc.mcontext, regs);

    if (copy_to_user(proc, (void*)frame, &out, sizeof(out)) != 0)
        return false;

    regs->sp = frame;
    regs->x[0] = d->signo;
    regs->x[1] = frame + offsetof(rt_sigframe_t, info);
    regs->x[2] = frame + offsetof(rt_sigframe_t, uc);
    regs->x[30] = return_address(&d->action);
    regs->elr_el1 = d->action.handler;
    return true;
}

bool arch_signal_return(registers_t* regs, process_t* proc) {
    uint64_t frame = regs->sp;
    ucontext_t uc;

    if (copy_from_user(proc, &uc, (const void*)(frame + offsetof(rt_sigframe_t, uc)), sizeof(uc)) != 0)
        return false;

    restore_context(regs, &uc.mcontext);
    unix_signal_mask_restore(proc, uc.sigmask);
    return true;
}

void arch_syscall_restart(registers_t* regs, uint64_t syscall_no, uint64_t arg1) {
    (void)syscall_no;
    regs->x[0] = arg1;
    regs->elr_el1 -= AARCH64_SVC_SIZE;
}

void arch_syscall_advance(registers_t* regs) {
    (void)regs;
}
