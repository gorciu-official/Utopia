#include <exec/process.h>
#include <exec/signal.h>

sig_disposition_t signal_default_disposition(int sig) {
    switch (sig) {
    case SIGCHLD: case SIGURG: case SIGWINCH:                     return SIG_DISP_IGNORE;
    case SIGSTOP: case SIGTSTP: case SIGTTIN: case SIGTTOU:       return SIG_DISP_STOP;
    case SIGCONT:                                                 return SIG_DISP_CONTINUE;
    case SIGQUIT: case SIGILL: case SIGTRAP: case SIGABRT:
    case SIGBUS:  case SIGFPE: case SIGSEGV:                      return SIG_DISP_CORE;
    default:                                                      return SIG_DISP_TERMINATE;
    }
}

sig_disposition_t signal_disposition(const signal_state_t* s, int sig) {
    uint64_t h = s->actions[sig - 1].handler;
    if (h == SIG_IGN) return SIG_DISP_IGNORE;
    if (h == SIG_DFL) return signal_default_disposition(sig);
    return SIG_DISP_HANDLE;
}

// whether to ignore signal. this is only because not all things are now implemented
// (no way)
bool signal_is_ignored(const signal_state_t* s, int sig) {
    sig_disposition_t d = signal_disposition(s, sig);
    return d == SIG_DISP_IGNORE || d == SIG_DISP_STOP || d == SIG_DISP_CONTINUE;
}

static sigmask_t handler_block_mask(const sig_action_t* action, int sig) {
    sigmask_t self = (action->flags & SA_NODEFER) ? 0 : SIGBIT(sig);
    return (action->mask | self) & ~SIG_UNBLOCKABLE;
}

static sigmask_t take_saved_mask(signal_state_t* s) {
    if (!s->restore_mask_valid)
        return __atomic_load_n(&s->blocked, __ATOMIC_RELAXED);

    s->restore_mask_valid = false;
    return s->restore_mask;
}

static void prepare_delivery(process_t* proc, int sig, const sig_info_t* info, sig_delivery_t* out) {
    signal_state_t* s = &proc->signals;

    out->signo = sig;
    out->info = *info;
    out->action = s->actions[sig - 1];
    out->saved_mask = take_saved_mask(s);

    __atomic_fetch_or(&s->blocked, handler_block_mask(&out->action, sig), __ATOMIC_SEQ_CST);

    if (out->action.flags & SA_RESETHAND)
        s->actions[sig - 1] = (sig_action_t){ .handler = SIG_DFL };
}

sig_disposition_t signal_resolve(process_t* proc, int sig, const sig_info_t* info, sig_delivery_t* out) {
    sig_disposition_t d = signal_disposition(&proc->signals, sig);
    if (d == SIG_DISP_HANDLE)
        prepare_delivery(proc, sig, info, out);
    return d;
}
