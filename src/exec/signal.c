#include <exec/process.h>
#include <exec/signal.h>
#include <lib/spinlock.h>
#include <lib/bug.h>

extern spinlock_t process_lock; // declaration from exec/process.c

typedef enum { ACT_TERM, ACT_CORE, ACT_IGN, ACT_STOP, ACT_CONT } sig_default_t;

static sig_default_t default_action(int sig) {
    switch (sig) {
    case SIGCHLD: case SIGURG: case SIGWINCH:                     return ACT_IGN;
    case SIGSTOP: case SIGTSTP: case SIGTTIN: case SIGTTOU:       return ACT_STOP;
    case SIGCONT:                                                 return ACT_CONT;
    case SIGQUIT: case SIGILL: case SIGTRAP: case SIGABRT:
    case SIGBUS:  case SIGFPE: case SIGSEGV:                      return ACT_CORE;
    default:                                                      return ACT_TERM;
    }
}

// whether to ignore signal. this is only because not all things are now implemented
// (no way)
static bool is_ignored(const signal_state_t* s, int sig) {
    uint64_t h = s->actions[sig - 1].handler;
    if (h == SIG_IGN) return true;
    if (h != SIG_DFL) return false;

    sig_default_t d = default_action(sig);
    return d == ACT_IGN || d == ACT_STOP || d == ACT_CONT;
}

int signal_send_locked(process_t* proc, int sig, const sig_info_t* info) {
    if (sig < 0 || sig > SIG_MAX)
        return -22;
    if (!proc || !proc->main_thread || proc->zombie)
        return -3;

    // for some reason signal 0 has this weird property of returning 0???
    // idk let's leave it as is...
    if (sig == 0) return 0;

    signal_state_t* s = &proc->signals;
    sigmask_t bit = SIGBIT(sig);

    if (
        (proc->pid == 1 && s->actions[sig - 1].handler <= SIG_IGN) ||
        is_ignored(s, sig)
    ) return 0;

    // TODO: damn i really need to do some black magic behind the scenes in macros
    //       in lib/extensions.h cuz this is ugly
    if (!(__atomic_load_n(&s->pending, __ATOMIC_RELAXED) & bit)) {
        sig_info_t i = info ? *info : (sig_info_t){ .code = SI_USER };
        i.signo = sig;
        s->infos[sig - 1] = i;
    }

    __atomic_fetch_or(&s->pending, bit, __ATOMIC_SEQ_CST);

    if (sig == SIGKILL || !(__atomic_load_n(&s->blocked, __ATOMIC_RELAXED) & bit))
        BUG("do you really think i implemented it");

    return 0;
}

void signal_send(process_t* proc, int sig, const sig_info_t* info) {
    spinlock_acquire(&process_lock);
    signal_send_locked(proc, sig, info);
    spinlock_release(&process_lock);
}
