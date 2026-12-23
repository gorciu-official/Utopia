#include <exec/process.h>
#include <exec/unix/signal.h>

#include "lock.h"

#define VALID_SIGNAL(sig) \
    (sig >= 0 && sig <= SIG_MAX)

#define LIVE_TARGET(p) \
    (!p->zombie && p->main_thread)

int unix_signal_send_pgrp(uint32_t pgid, int sig, const sig_info_t* info) {
    if (pgid == 0 || !VALID_SIGNAL(sig))
        return SIGERR_INVAL;

    int delivered = 0;
    unsigned long irq = signal_lock();

    for (process_t* p = process_first_locked(); p; p = p->next) {
        if (p->pgid != pgid || !LIVE_TARGET(p))
            continue;

        unix_signal_send_locked(p, sig, info);
        delivered++;
    }

    signal_unlock(irq);
    return delivered ? 0 : SIGERR_SRCH;
}

int unix_signal_send_all(const process_t* sender, int sig, const sig_info_t* info) {
    if (!VALID_SIGNAL(sig))
        return SIGERR_INVAL;

    int delivered = 0;
    unsigned long irq = signal_lock();

    for (process_t* p = process_first_locked(); p; p = p->next) {
        if (p == sender || p->pid == 1 || !LIVE_TARGET(p))
            continue;

        unix_signal_send_locked(p, sig, info);
        delivered++;
    }

    signal_unlock(irq);
    return delivered ? 0 : SIGERR_SRCH;
}
