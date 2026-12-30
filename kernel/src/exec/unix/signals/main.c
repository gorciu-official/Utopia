#include <exec/process.h>
#include <exec/unix/signal.h>
#include <lib/spinlock.h>
#include <lib/extensions.h>

#include "lock.h"

static inline sigmask_t deliverable(const signal_state_t* s) {
    sigmask_t blocked = scheduler_get_current_thread()->blocked_signals & ~SIG_UNBLOCKABLE;
    return __atomic_load_n(&s->pending, __ATOMIC_SEQ_CST) & ~blocked;
}

#define STOP_SIGNALS (SIGBIT(SIGSTOP) | SIGBIT(SIGTSTP) | SIGBIT(SIGTTIN) | SIGBIT(SIGTTOU))

static void wake_target(process_t* proc) {
    scheduler_wake_all(&proc->signal_wq);
    process_interrupt_threads(proc);
}

static void apply_job_control(process_t* proc, int sig) {
    signal_state_t* s = &proc->signals;

    if (sig == SIGCONT) {
        __atomic_fetch_and(&s->pending, ~STOP_SIGNALS, __ATOMIC_SEQ_CST);
        __atomic_store_n(&s->stopped, false, __ATOMIC_SEQ_CST);
        wake_target(proc);
    } else if (SIGBIT(sig) & STOP_SIGNALS) {
        __atomic_fetch_and(&s->pending, ~SIGBIT(SIGCONT), __ATOMIC_SEQ_CST);
    }
}

static bool discards_signal(const process_t* proc, int sig) {
    const signal_state_t* s = &proc->signals;

    if (proc->pid == 1 && sig == SIGKILL) return false;
    if (proc->main_thread->blocked_signals & SIGBIT(sig)) return false;
    if (proc->pid == 1 && s->actions[sig - 1].handler <= SIG_IGN) return true;

    return unix_signal_is_ignored(s, sig);
}

int unix_signal_send_locked(process_t* proc, int sig, const sig_info_t* info) {
    if (sig < 0 || sig > SIG_MAX)
        return SIGERR_INVAL;
    if (!proc || !proc->main_thread || proc->zombie)
        return SIGERR_SRCH;

    // for some reason signal 0 has this weird property of returning 0???
    // idk let's leave it as is...
    if (sig == 0) return 0;

    signal_state_t* s = &proc->signals;
    sigmask_t bit = SIGBIT(sig);

    apply_job_control(proc, sig);

    if (discards_signal(proc, sig)) return 0;

    // TODO: damn i really need to do some black magic behind the scenes in macros
    //       in lib/extensions.h cuz this is ugly
    if (!(__atomic_load_n(&s->pending, __ATOMIC_RELAXED) & bit)) {
        sig_info_t i = info ? *info : (sig_info_t){ .code = SI_USER };
        i.signo = sig;
        s->infos[sig - 1] = i;
    }

    __atomic_fetch_or(&s->pending, bit, __ATOMIC_SEQ_CST);

    wake_target(proc);

    return 0;
}

void unix_signal_send(process_t* proc, int sig, const sig_info_t* info) {
    unsigned long irq = signal_lock();
    unix_signal_send_locked(proc, sig, info);
    signal_unlock(irq);
}

int unix_signal_send_pid(int pid, int sig, const sig_info_t* info) {
    if (pid <= 0)
        return SIGERR_INVAL;

    unsigned long irq = signal_lock();

    process_t* p = process_get_locked(pid);
    int rc = p ? unix_signal_send_locked(p, sig, info) : SIGERR_SRCH;

    signal_unlock(irq);
    return rc;
}

int unix_signal_send_tid(int tgid, int tid, int sig, const sig_info_t* info) {
    if (tid <= 0 || tgid < 0)
        return SIGERR_INVAL;

    unsigned long irq = signal_lock();

    process_t* p = process_get_by_tid_locked(tid);
    bool matches = p && (tgid == 0 || (int)p->pid == tgid);
    int rc = matches ? unix_signal_send_locked(p, sig, info) : SIGERR_SRCH;

    signal_unlock(irq);
    return rc;
}

void unix_signal_force(process_t* proc, int sig, const sig_info_t* info) {
    if (sig < 1 || sig > SIG_MAX)
        return;

    unsigned long irq = signal_lock();

    signal_state_t* s = &proc->signals;
    thread_t* self = scheduler_get_current_thread();
    bool blocked = self->blocked_signals & SIGBIT(sig);

    if (blocked || s->actions[sig - 1].handler == SIG_IGN) {
        s->actions[sig - 1] = (sig_action_t){ .handler = SIG_DFL };
        self->blocked_signals &= ~SIGBIT(sig);
    }

    unix_signal_send_locked(proc, sig, info);
    signal_unlock(irq);
}

static int child_exit_code(int status) {
    if ((status & 0x7f) == 0) return CLD_EXITED;
    return (status & SIG_CORE_FLAG) ? CLD_DUMPED : CLD_KILLED;
}

void unix_signal_child_exited(process_t* parent, const process_t* child) {
    if (!child->exit_signal)
        return;

    sig_info_t info = {
        .code = child_exit_code(child->exit_status),
        .sender_pid = child->pid,
    };
    unix_signal_send_locked(parent, child->exit_signal, &info);
}

bool unix_signal_pending_current(void) {
    process_t* p = process_get_current();
    return p && (process_thread_must_exit(scheduler_get_current_thread()) || deliverable(&p->signals) != 0);
}

static int take_first(signal_state_t* s, sigmask_t avail, sig_info_t* out) {
    if (!avail) return 0;

    // some linux magic
    sigmask_t pick = avail & SIGBIT(SIGKILL);
    if (!pick) pick = avail & SIG_SYNC_MASK;
    if (!pick) pick = avail;

    // let's flex with the most useless C functions. this converts to binary:
    //  40 = 101000 (40 is an example)
    //          ^^^
    // we have 3 trailing zeros at the end. idk why linux needs such a useless thing
    // for signals but ig...
    int sig = __builtin_ctzll(pick) + 1;
    *out = s->infos[sig - 1];

    // it's getting painfull
    __atomic_fetch_and(&s->pending, ~SIGBIT(sig), __ATOMIC_SEQ_CST);

    return sig;
}

int unix_signal_dequeue(process_t* p, sig_info_t* out) {
    return take_first(&p->signals, deliverable(&p->signals), out);
}

int unix_signal_take(process_t* p, sigmask_t wanted, sig_info_t* out) {
    sigmask_t pending = __atomic_load_n(&p->signals.pending, __ATOMIC_SEQ_CST);
    return take_first(&p->signals, pending & wanted, out);
}
