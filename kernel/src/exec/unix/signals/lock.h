#pragma once

#include <exec/process.h>
#include <arch/common.h>
#include <lib/spinlock.h>

static inline unsigned long signal_lock(void) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    return irq;
}

static inline void signal_unlock(unsigned long irq) {
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
}
