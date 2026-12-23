#include <arch/common.h>
#include <drivers/clock.h>
#include <exec/unix/itimer.h>
#include <exec/unix/signal.h>
#include <lib/spinlock.h>

static int armed_timers = 0;

static unsigned long itimer_lock(void) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    return irq;
}

static void itimer_unlock(unsigned long irq) {
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
}

static bool is_armed(const process_t* proc) {
    return proc->itimer_real_deadline_ns != 0;
}

static uint64_t remaining_ns(const process_t* proc, uint64_t now) {
    if (!is_armed(proc)) return 0;
    if (proc->itimer_real_deadline_ns <= now) return 1;
    return proc->itimer_real_deadline_ns - now;
}

void unix_itimer_real_disarm_locked(process_t* proc) {
    if (!is_armed(proc)) return;
    proc->itimer_real_deadline_ns = 0;
    proc->itimer_real_interval_ns = 0;
    __atomic_fetch_sub(&armed_timers, 1, __ATOMIC_ACQ_REL);
}

static void arm_locked(process_t* proc, uint64_t now, uint64_t value_ns, uint64_t interval_ns) {
    if (!value_ns) {
        unix_itimer_real_disarm_locked(proc);
        return;
    }
    if (!is_armed(proc))
        __atomic_fetch_add(&armed_timers, 1, __ATOMIC_ACQ_REL);
    proc->itimer_real_deadline_ns = now + value_ns;
    proc->itimer_real_interval_ns = interval_ns;
}

void unix_itimer_real_set(process_t* proc, uint64_t value_ns, uint64_t interval_ns, uint64_t* old_value_ns, uint64_t* old_interval_ns) {
    uint64_t now = clock_get_ns_time();
    unsigned long irq = itimer_lock();

    if (old_value_ns) *old_value_ns = remaining_ns(proc, now);
    if (old_interval_ns) *old_interval_ns = proc->itimer_real_interval_ns;
    arm_locked(proc, now, value_ns, interval_ns);

    itimer_unlock(irq);
}

void unix_itimer_real_get(process_t* proc, uint64_t* value_ns, uint64_t* interval_ns) {
    uint64_t now = clock_get_ns_time();
    unsigned long irq = itimer_lock();

    *value_ns = remaining_ns(proc, now);
    *interval_ns = proc->itimer_real_interval_ns;

    itimer_unlock(irq);
}

static void expire_locked(process_t* proc, uint64_t now) {
    uint64_t interval = proc->itimer_real_interval_ns;

    if (interval)
        proc->itimer_real_deadline_ns += (1 + (now - proc->itimer_real_deadline_ns) / interval) * interval;
    else
        unix_itimer_real_disarm_locked(proc);

    sig_info_t info = { .signo = SIGALRM, .code = SI_KERNEL };
    unix_signal_send_locked(proc, SIGALRM, &info);
}

void unix_itimer_tick(void) {
    if (!__atomic_load_n(&armed_timers, __ATOMIC_ACQUIRE)) return;

    uint64_t now = clock_get_ns_time();
    unsigned long irq = itimer_lock();

    for (process_t* p = process_first_locked(); p; p = p->next) {
        if (is_armed(p) && now >= p->itimer_real_deadline_ns)
            expire_locked(p, now);
    }

    itimer_unlock(irq);
}
