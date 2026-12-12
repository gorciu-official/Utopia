#include <exec/process.h>
#include <exec/signal.h>

#include "lock.h"

static bool valid_signal(int sig) {
    return sig >= 1 && sig <= SIG_MAX;
}

static void discard_pending(signal_state_t* s, int sig) {
    __atomic_fetch_and(&s->pending, ~SIGBIT(sig), __ATOMIC_SEQ_CST);
}

int signal_action_get(process_t* proc, int sig, sig_action_t* out) {
    if (!valid_signal(sig))
        return SIGERR_INVAL;

    unsigned long irq = signal_lock();
    *out = proc->signals.actions[sig - 1];
    signal_unlock(irq);

    return 0;
}

int signal_action_set(process_t* proc, int sig, const sig_action_t* act, sig_action_t* old) {
    if (!valid_signal(sig))
        return SIGERR_INVAL;

    if (act && (SIGBIT(sig) & SIG_UNBLOCKABLE))
        return SIGERR_INVAL;

    signal_state_t* s = &proc->signals;
    unsigned long irq = signal_lock();

    if (old)
        *old = s->actions[sig - 1];

    if (act) {
        s->actions[sig - 1] = *act;
        s->actions[sig - 1].mask &= ~SIG_UNBLOCKABLE;

        if (signal_is_ignored(s, sig))
            discard_pending(s, sig);
    }

    signal_unlock(irq);
    return 0;
}

static sigmask_t apply_mask_op(int how, sigmask_t cur, sigmask_t set) {
    switch (how) {
    case SIG_BLOCK:   return cur | set;
    case SIG_UNBLOCK: return cur & ~set;
    default:          return set;
    }
}

int signal_mask_change(process_t* proc, int how, const sigmask_t* set, sigmask_t* old) {
    signal_state_t* s = &proc->signals;
    sigmask_t cur = __atomic_load_n(&s->blocked, __ATOMIC_RELAXED);

    if (old)
        *old = cur;

    if (!set)
        return 0;

    if (how != SIG_BLOCK && how != SIG_UNBLOCK && how != SIG_SETMASK)
        return SIGERR_INVAL;

    signal_mask_restore(proc, apply_mask_op(how, cur, *set));
    return 0;
}

void signal_mask_restore(process_t* proc, sigmask_t mask) {
    __atomic_store_n(&proc->signals.blocked, mask & ~SIG_UNBLOCKABLE, __ATOMIC_SEQ_CST);
}

sigmask_t signal_pending_mask(process_t* proc) {
    signal_state_t* s = &proc->signals;
    return __atomic_load_n(&s->pending, __ATOMIC_SEQ_CST) &
           __atomic_load_n(&s->blocked, __ATOMIC_RELAXED);
}

void signal_suspend_begin(process_t* proc, sigmask_t mask) {
    signal_state_t* s = &proc->signals;

    s->restore_mask = __atomic_load_n(&s->blocked, __ATOMIC_RELAXED);
    s->restore_mask_valid = true;
    signal_mask_restore(proc, mask);
}

void signal_suspend_end(process_t* proc) {
    signal_state_t* s = &proc->signals;

    if (!s->restore_mask_valid)
        return;

    s->restore_mask_valid = false;
    signal_mask_restore(proc, s->restore_mask);
}
