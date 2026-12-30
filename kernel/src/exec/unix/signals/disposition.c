#include <exec/process.h>
#include <exec/unix/signal.h>

sig_disposition_t unix_signal_default_disposition(int sig) {
    switch (sig) {
    case SIGCHLD: case SIGURG: case SIGWINCH:                     return SIG_DISP_IGNORE;
    case SIGSTOP: case SIGTSTP: case SIGTTIN: case SIGTTOU:       return SIG_DISP_STOP;
    case SIGCONT:                                                 return SIG_DISP_CONTINUE;
    case SIGQUIT: case SIGILL: case SIGTRAP: case SIGABRT:
    case SIGBUS:  case SIGFPE: case SIGSEGV:                      return SIG_DISP_CORE;
    default:                                                      return SIG_DISP_TERMINATE;
    }
}

sig_disposition_t unix_signal_disposition(const signal_state_t* s, int sig) {
    uint64_t h = s->actions[sig - 1].handler;
    if (h == SIG_IGN) return SIG_DISP_IGNORE;
    if (h == SIG_DFL) return unix_signal_default_disposition(sig);
    return SIG_DISP_HANDLE;
}

bool unix_signal_is_ignored(const signal_state_t* s, int sig) {
    return unix_signal_disposition(s, sig) == SIG_DISP_IGNORE;
}

static sigmask_t handler_block_mask(const sig_action_t* action, int sig) {
    sigmask_t self = (action->flags & SA_NODEFER) ? 0 : SIGBIT(sig);
    return (action->mask | self) & ~SIG_UNBLOCKABLE;
}

static sigmask_t take_saved_mask(thread_t* self) {
    if (!self->restore_mask_valid)
        return self->blocked_signals;

    self->restore_mask_valid = false;
    return self->restore_mask;
}

static void prepare_delivery(process_t* proc, int sig, const sig_info_t* info, sig_delivery_t* out) {
    signal_state_t* s = &proc->signals;

    out->signo = sig;
    out->info = *info;
    out->action = s->actions[sig - 1];
    thread_t* self = scheduler_get_current_thread();
    out->saved_mask = take_saved_mask(self);

    self->blocked_signals |= handler_block_mask(&out->action, sig);

    if (out->action.flags & SA_RESETHAND)
        s->actions[sig - 1] = (sig_action_t){ .handler = SIG_DFL };
}

sig_disposition_t unix_signal_resolve(process_t* proc, int sig, const sig_info_t* info, sig_delivery_t* out) {
    sig_disposition_t d = unix_signal_disposition(&proc->signals, sig);
    if (proc->pid == 1 && sig != SIGKILL && proc->signals.actions[sig - 1].handler == SIG_DFL)
        return SIG_DISP_IGNORE;
    if (d == SIG_DISP_HANDLE)
        prepare_delivery(proc, sig, info, out);
    return d;
}
