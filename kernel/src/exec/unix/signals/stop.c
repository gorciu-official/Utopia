#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/unix/signal.h>

static bool should_stay_stopped(signal_state_t* s) {
    bool killed = __atomic_load_n(&s->pending, __ATOMIC_SEQ_CST) & SIGBIT(SIGKILL);
    return __atomic_load_n(&s->stopped, __ATOMIC_SEQ_CST) && !killed;
}

void unix_signal_stop_current(process_t* proc) {
    signal_state_t* s = &proc->signals;

    __atomic_store_n(&s->stopped, true, __ATOMIC_SEQ_CST);

    while (should_stay_stopped(s)) {
        uint64_t seq = wait_queue_snapshot(&proc->signal_wq);
        if (!should_stay_stopped(s))
            break;
        scheduler_wait(&proc->signal_wq, seq);
    }

    __atomic_store_n(&s->stopped, false, __ATOMIC_SEQ_CST);
}
