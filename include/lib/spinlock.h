#pragma once

#include <types.h>
#include <constants.h>

typedef struct {
    volatile int locked;
} spinlock_t;

static inline void spinlock_init(spinlock_t *lock) {
    lock->locked = 0;
}

static inline void spinlock_acquire(spinlock_t *lock) {
#if (ARCHITECTURE == ARCHITECTURE_CODE_x86_64) || (ARCHITECTURE == ARCHITECTURE_CODE_RISCV64)
    while (__sync_lock_test_and_set(&lock->locked, 1)) {
        while (lock->locked) {
            __asm__ volatile("pause");
        }
    }
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    while (__atomic_test_and_set(&lock->locked, __ATOMIC_ACQUIRE)) {
        while (__atomic_load_n(&lock->locked, __ATOMIC_RELAXED)) {
            __asm__ volatile("yield");
        }
    }
#endif
}

static inline void spinlock_release(spinlock_t *lock) {
    __sync_lock_release(&lock->locked);
}
