#include <arch/common.h>
#include <drivers/clock.h>
#include <exec/scheduler.h>
#include <lib/spinlock.h>
#include <mm/pmm.h>
#include <uacpi/kernel_api.h>

#define WAIT_FOREVER 0xFFFF

typedef struct {
    uint32_t units;
} semaphore_t;

uacpi_handle uacpi_kernel_create_semaphore(uacpi_u32 initial_units) {
    semaphore_t* semaphore = malloc(sizeof(*semaphore));

    if (semaphore)
        semaphore->units = initial_units;

    return semaphore;
}

void uacpi_kernel_free_semaphore(uacpi_handle handle) {
    free(handle);
}

static bool try_take(semaphore_t* semaphore) {
    uint32_t units = __atomic_load_n(&semaphore->units, __ATOMIC_RELAXED);

    while (units) {
        if (__atomic_compare_exchange_n(&semaphore->units, &units, units - 1, false,
                                        __ATOMIC_ACQUIRE, __ATOMIC_RELAXED))
            return true;
    }

    return false;
}

uacpi_status uacpi_kernel_wait_for_semaphore(uacpi_handle handle, uacpi_u16 timeout_ms) {
    uint64_t deadline = clock_get_ns_time() + (uint64_t)timeout_ms * 1000000;

    while (!try_take(handle)) {
        if (timeout_ms != WAIT_FOREVER && clock_get_ns_time() >= deadline)
            return UACPI_STATUS_TIMEOUT;

        __builtin_ia32_pause();
    }

    return UACPI_STATUS_OK;
}

void uacpi_kernel_signal_semaphore(uacpi_handle handle) {
    semaphore_t* semaphore = handle;
    __atomic_fetch_add(&semaphore->units, 1, __ATOMIC_RELEASE);
}

uacpi_thread_id uacpi_kernel_get_thread_id(void) {
    return scheduler_get_current_thread();
}

uacpi_interrupt_state uacpi_kernel_disable_interrupts(void) {
    return arch_save_interrupts();
}

void uacpi_kernel_restore_interrupts(uacpi_interrupt_state state) {
    arch_restore_interrupts(state);
}

uacpi_handle uacpi_kernel_create_spinlock(void) {
    spinlock_t* lock = malloc(sizeof(*lock));

    if (lock)
        spinlock_init(lock);

    return lock;
}

void uacpi_kernel_free_spinlock(uacpi_handle handle) {
    free(handle);
}

uacpi_cpu_flags uacpi_kernel_lock_spinlock(uacpi_handle handle) {
    uacpi_cpu_flags flags = arch_save_interrupts();
    spinlock_acquire(handle);
    return flags;
}

void uacpi_kernel_unlock_spinlock(uacpi_handle handle, uacpi_cpu_flags flags) {
    spinlock_release(handle);
    arch_restore_interrupts(flags);
}
