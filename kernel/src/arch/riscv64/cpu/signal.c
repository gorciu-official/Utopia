#include <types.h>
#include <arch/signal.h>
#include <exec/process.h>
#include <mm/user.h>

#define offsetof __builtin_offsetof
#define SSTATUS_SPP_BIT   (1UL << 8)
#define SIGINFO_SIZE      128
#define SIGSET_PAD        120

typedef struct {
    uint64_t regs[32];
    uint8_t fpstate[528];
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
    return !(regs->sstatus & SSTATUS_SPP_BIT);
}

static siginfo_t build_siginfo(const sig_info_t* info) {
    siginfo_t out = { .signo = info->signo, .code = info->code };

    if (info->code > 0 && info->code != SI_KERNEL)
        out.u.addr = info->addr;
    else
        out.u.sender.pid = (int32_t)info->sender_pid;

    return out;
}

static void save_context(sigcontext_t* sc, const registers_t* r) {
    sc->regs[0] = r->sepc;
    for (int i = 1; i < 32; i++)
        sc->regs[i] = r->x[i];
}

static uint64_t frame_address(uint64_t sp) {
    return (sp - sizeof(rt_sigframe_t)) & ~(uint64_t)15;
}

bool arch_signal_setup_frame(registers_t* regs, process_t* proc, const sig_delivery_t* d) {
    uint64_t sp = unix_signal_select_stack(proc, &d->action, regs->x[2]);
    uint64_t frame = frame_address(sp);

    rt_sigframe_t out = { .info = build_siginfo(&d->info) };
    out.uc.stack_sp = proc->signals.altstack_sp;
    out.uc.stack_size = proc->signals.altstack_size;
    out.uc.stack_flags = proc->signals.altstack_flags;
    out.uc.sigmask = d->saved_mask;
    save_context(&out.uc.mcontext, regs);

    if (copy_to_user(proc, (void*)frame, &out, sizeof(out)) != 0)
        return false;

    regs->x[2] = frame;
    regs->x[1] = SIGNAL_RETURN_TRAMPOLINE;
    regs->x[10] = d->signo;
    regs->x[11] = frame + offsetof(rt_sigframe_t, info);
    regs->x[12] = frame + offsetof(rt_sigframe_t, uc);
    regs->sepc = d->action.handler;
    return true;
}

bool arch_signal_return(registers_t* regs, process_t* proc) {
    uint64_t frame = regs->x[2];
    ucontext_t uc;

    if (copy_from_user(proc, &uc, (const void*)(frame + offsetof(rt_sigframe_t, uc)), sizeof(uc)) != 0)
        return false;

    for (int i = 1; i < 32; i++)
        regs->x[i] = uc.mcontext.regs[i];
    regs->sepc = uc.mcontext.regs[0];

    unix_signal_mask_restore(proc, uc.sigmask);
    return true;
}

void arch_syscall_restart(registers_t* regs, uint64_t syscall_no, uint64_t arg1) {
    (void)syscall_no;
    regs->x[10] = arg1;
}

void arch_syscall_advance(registers_t* regs) {
    regs->sepc += 4;
}
