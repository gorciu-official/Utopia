#include <arch/common.h>
#include <drivers/clock.h>
#include <exec/unix/futex.h>
#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/unix/signal.h>
#include <lib/spinlock.h>
#include <mm/user.h>
#include <mm/vmm.h>

#include "../syscalls/linux/common.h"

typedef struct futex_waiter {
    uint32_t* key;
    uint32_t bitset;
    uint64_t deadline_ns;
    bool woken;
    wait_queue_t wq;
    struct futex_waiter* next;
} futex_waiter_t;

static spinlock_t futex_lock;
static futex_waiter_t* waiters;

static unsigned long lock(void) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&futex_lock);
    return irq;
}

static void unlock(unsigned long irq) {
    spinlock_release(&futex_lock);
    arch_restore_interrupts(irq);
}

static int resolve_key(process_t* proc, uint64_t addr, uint32_t** key) {
    uint32_t value;
    if (addr & 3) return -EINVAL;
    if (copy_from_user(proc, &value, (void*)addr, sizeof(value)) != 0) return -EFAULT;

    *key = (uint32_t*)vm_user_to_kernel(proc->page_table, addr);
    return *key ? 0 : -EFAULT;
}

static void unlink_waiter(futex_waiter_t* waiter) {
    futex_waiter_t** link = &waiters;
    while (*link && *link != waiter) link = &(*link)->next;
    if (*link) *link = waiter->next;
}

static void append_waiter(futex_waiter_t* waiter) {
    futex_waiter_t** link = &waiters;
    while (*link) link = &(*link)->next;
    waiter->next = NULL;
    *link = waiter;
}

static bool is_expired(const futex_waiter_t* waiter, uint64_t now) {
    return waiter->deadline_ns && now >= waiter->deadline_ns;
}

void unix_futex_tick(void) {
    if (!__atomic_load_n(&waiters, __ATOMIC_ACQUIRE)) return;

    uint64_t now = clock_get_ns_time();
    unsigned long irq = lock();
    for (futex_waiter_t* w = waiters; w; w = w->next)
        if (is_expired(w, now)) scheduler_wake_all(&w->wq);
    unlock(irq);
}

int unix_futex_wait(process_t* proc, uint64_t addr, uint32_t expected, uint32_t bitset, uint64_t deadline_ns) {
    futex_waiter_t self = { .bitset = bitset, .deadline_ns = deadline_ns, .wq = WAIT_QUEUE_INIT };
    int err = resolve_key(proc, addr, &self.key);
    if (err) return err;

    unsigned long irq = lock();
    if (__atomic_load_n(self.key, __ATOMIC_SEQ_CST) != expected) {
        unlock(irq);
        return -EAGAIN;
    }
    append_waiter(&self);

    bool interrupted = false;
    while (!self.woken) {
        if (is_expired(&self, clock_get_ns_time())) { err = -ETIMEDOUT; break; }
        if (interrupted) { err = deadline_ns ? SIGERR_INTR : SIGERR_RESTART; break; }

        uint64_t seq = wait_queue_snapshot(&self.wq);
        unlock(irq);
        interrupted = !scheduler_wait_interruptible(&self.wq, seq);
        irq = lock();
    }

    if (!self.woken) unlink_waiter(&self);
    unlock(irq);
    return self.woken ? 0 : err;
}

static int wake_locked(uint32_t* key, int count, uint32_t bitset) {
    int woken = 0;
    futex_waiter_t** link = &waiters;

    while (*link && woken < count) {
        futex_waiter_t* waiter = *link;
        if (waiter->key != key || !(waiter->bitset & bitset)) {
            link = &waiter->next;
            continue;
        }
        *link = waiter->next;
        waiter->woken = true;
        scheduler_wake_all(&waiter->wq);
        woken++;
    }
    return woken;
}

int unix_futex_wake(process_t* proc, uint64_t addr, int count, uint32_t bitset) {
    uint32_t* key;
    int err = resolve_key(proc, addr, &key);
    if (err) return err;

    unsigned long irq = lock();
    int woken = wake_locked(key, count, bitset);
    unlock(irq);
    return woken;
}

static int move_locked(uint32_t* from, uint32_t* to, int count) {
    int moved = 0;
    for (futex_waiter_t* w = waiters; w && moved < count; w = w->next) {
        if (w->key != from) continue;
        w->key = to;
        moved++;
    }
    return moved;
}

int unix_futex_requeue(process_t* proc, uint64_t from, uint64_t to, int wake, int move, const uint32_t* expected) {
    uint32_t* from_key;
    uint32_t* to_key;
    int err = resolve_key(proc, from, &from_key);
    if (!err) err = resolve_key(proc, to, &to_key);
    if (err) return err;

    unsigned long irq = lock();
    int result = -EAGAIN;
    if (!expected || __atomic_load_n(from_key, __ATOMIC_SEQ_CST) == *expected) {
        result = wake_locked(from_key, wake, FUTEX_BITSET_ANY);
        int moved = from_key == to_key ? 0 : move_locked(from_key, to_key, move);
        if (expected) result += moved;
    }
    unlock(irq);
    return result;
}
