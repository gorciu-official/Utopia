#include <types.h>
#include <config.h>
#include <mm/user.h>
#include <exec/unix/signal.h>
#include <exec/scheduler.h>
#include <arch/signal.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

typedef struct {
    uint64_t handler;
    uint64_t flags;
#if ARCHITECTURE != ARCHITECTURE_CODE_RISCV64
    uint64_t restorer;
#endif
    uint64_t mask;
} linux_sigaction_t;

typedef struct {
    uint64_t sp;
    int32_t flags;
    int32_t pad;
    uint64_t size;
} linux_stack_t;

static uint64_t user_sp(const syscall_regs_t* regs) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    return regs->frame->rsp;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    return regs->frame->x[2];
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    return regs->frame->sp;
#endif
}

static bool valid_sigset_size(uint64_t size) {
    return size == sizeof(sigmask_t);
}

static sig_info_t sender_info(const process_t* process, int code) {
    return (sig_info_t){ .code = code, .sender_pid = process->pid };
}

static void wait_for_signal(process_t* process) {
    while (!unix_signal_pending_current()) {
        uint64_t seq = wait_queue_snapshot(&process->signal_wq);
        if (unix_signal_pending_current())
            break;
        scheduler_wait(&process->signal_wq, seq);
    }
}

SYSCALL_DEFINE_LINUX(pause) {
    (void)regs; (void)thread;
    if (!process) return SCRC(-EINVAL);

    wait_for_signal(process);
    return SCRC(-EINTR);
}

static int kill_target(process_t* process, int pid, int sig) {
    sig_info_t info = sender_info(process, SI_USER);

    if (pid > 0)  return unix_signal_send_pid(pid, sig, &info);
    if (pid == 0) return unix_signal_send_pgrp(process->pgid, sig, &info);
    if (pid == -1) return unix_signal_send_all(process, sig, &info);
    return unix_signal_send_pgrp((uint32_t)(-(int64_t)pid), sig, &info);
}

SYSCALL_DEFINE_LINUX(kill) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    return SCRC(kill_target(process, (int)regs->arg1, (int)regs->arg2));
}

SYSCALL_DEFINE_LINUX(tkill) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    sig_info_t info = sender_info(process, SI_TKILL);
    return SCRC(unix_signal_send_tid(0, (int)regs->arg1, (int)regs->arg2, &info));
}

SYSCALL_DEFINE_LINUX(tgkill) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    if ((int)regs->arg1 <= 0)
        return SCRC(-EINVAL);

    sig_info_t info = sender_info(process, SI_TKILL);
    return SCRC(unix_signal_send_tid((int)regs->arg1, (int)regs->arg2, (int)regs->arg3, &info));
}

static sig_action_t action_from_user(const linux_sigaction_t* in) {
    sig_action_t out = { .handler = in->handler, .flags = in->flags, .mask = in->mask };
#if ARCHITECTURE != ARCHITECTURE_CODE_RISCV64
    out.restorer = in->restorer;
#endif
    return out;
}

static linux_sigaction_t action_to_user(const sig_action_t* in) {
    linux_sigaction_t out = { .handler = in->handler, .flags = in->flags, .mask = in->mask };
#if ARCHITECTURE != ARCHITECTURE_CODE_RISCV64
    out.restorer = in->restorer;
#endif
    return out;
}

SYSCALL_DEFINE_LINUX(rt_sigaction) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    const void* uact = (const void*)regs->arg2;
    void* uold = (void*)regs->arg3;

    if (!valid_sigset_size(regs->arg4))
        return SCRC(-EINVAL);

    linux_sigaction_t user_act;
    sig_action_t act, old;

    if (uact) {
        if (copy_from_user(process, &user_act, uact, sizeof(user_act)) != 0)
            return SCRC(-EFAULT);
        act = action_from_user(&user_act);
    }

    int rc = unix_signal_action_set(process, (int)regs->arg1, uact ? &act : NULL, &old);
    if (rc != 0)
        return SCRC(rc);

    if (uold) {
        linux_sigaction_t user_old = action_to_user(&old);
        if (copy_to_user(process, uold, &user_old, sizeof(user_old)) != 0)
            return SCRC(-EFAULT);
    }

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(rt_sigprocmask) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    const void* uset = (const void*)regs->arg2;
    void* uold = (void*)regs->arg3;

    if (!valid_sigset_size(regs->arg4))
        return SCRC(-EINVAL);

    sigmask_t set, old;

    if (uset && copy_from_user(process, &set, uset, sizeof(set)) != 0)
        return SCRC(-EFAULT);

    int rc = unix_signal_mask_change(process, (int)regs->arg1, uset ? &set : NULL, &old);
    if (rc != 0)
        return SCRC(rc);

    if (uold && copy_to_user(process, uold, &old, sizeof(old)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(rt_sigpending) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    if (!valid_sigset_size(regs->arg2))
        return SCRC(-EINVAL);

    sigmask_t pending = unix_signal_pending_mask(process);
    if (copy_to_user(process, (void*)regs->arg1, &pending, sizeof(pending)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(rt_sigsuspend) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    if (!valid_sigset_size(regs->arg2))
        return SCRC(-EINVAL);

    sigmask_t mask;
    if (copy_from_user(process, &mask, (const void*)regs->arg1, sizeof(mask)) != 0)
        return SCRC(-EFAULT);

    unix_signal_suspend_begin(process, mask);
    wait_for_signal(process);
    return SCRC(-EINTR);
}

SYSCALL_DEFINE_LINUX(rt_sigreturn) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    if (!arch_signal_return(regs->frame, process))
        unix_signal_terminate_current(SIGSEGV, true);

    return SCRC_FRAME_REPLACED();
}

SYSCALL_DEFINE_LINUX(sigaltstack) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    const void* uss = (const void*)regs->arg1;
    void* uold = (void*)regs->arg2;

    linux_stack_t user_ss;
    sig_altstack_t ss, old;

    if (uss) {
        if (copy_from_user(process, &user_ss, uss, sizeof(user_ss)) != 0)
            return SCRC(-EFAULT);
        ss = (sig_altstack_t){ .sp = user_ss.sp, .size = user_ss.size, .flags = user_ss.flags };
    }

    int rc = unix_signal_altstack_set(process, user_sp(regs), uss ? &ss : NULL, &old);
    if (rc != 0)
        return SCRC(rc);

    if (uold) {
        linux_stack_t user_old = { .sp = old.sp, .flags = old.flags, .size = old.size };
        if (copy_to_user(process, uold, &user_old, sizeof(user_old)) != 0)
            return SCRC(-EFAULT);
    }

    return SCRC(0);
}

#endif
