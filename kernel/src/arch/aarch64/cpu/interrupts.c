#include <types.h>
#include <lib/screen.h>
#include <arch/common.h>
#include <arch/signal.h>
#include <arch/aarch64/context.h>
#include <arch/aarch64/clock.h>
#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/unix/signal.h>
#include <kernel/panic.h>

#include "gic.h"
#include "exceptions.h"

#define VECTOR_TYPE_MASK    3
#define VECTOR_TYPE_SYNC    0
#define VECTOR_TYPE_IRQ     1

extern void arch_exception_vectors(void);
extern void arch_uart_handler(void);

typedef void (*irq_handler_t)(void);

static irq_handler_t irq_handlers[GIC_MAX_IRQS];

static void irq_register(uint32_t irq, irq_handler_t handler) {
    irq_handlers[irq] = handler;
    gic_enable_irq(irq);
}

static registers_t* reschedule(registers_t* regs) {
    registers_t* next = scheduler_schedule(regs);

    return next == regs ? regs : arch_place_resume_frame(next);
}

static registers_t* irq_dispatch(registers_t* regs) {
    uint32_t iar = gic_acknowledge();
    uint32_t irq = iar & GIC_IRQ_MASK;

    if (irq >= GIC_SPURIOUS_MIN) return regs;

    if (irq == GIC_VIRTUAL_TIMER_IRQ) {
        generic_timer_rearm();
        gic_end_of_interrupt(iar);
        return reschedule(regs);
    }

    if (irq_handlers[irq])
        irq_handlers[irq]();

    gic_end_of_interrupt(iar);
    return regs;
}

static registers_t* sync_dispatch(registers_t* regs) {
    if (arch_user_mode(regs)) {
        handle_user_exception(regs);
        return regs;
    }

    if (exception_class(regs) == ESR_EC_SVC64)
        return reschedule(regs);

    panic("Unexpected CPU exception", regs);
    return regs;
}

static void load_vector_table(void) {
    asm volatile(
        "msr vbar_el1, %0\n"
        "isb"
        :: "r"(arch_exception_vectors) : "memory"
    );
}

void arch_init_interrupts(void) {
    load_vector_table();
    gic_init();
    irq_register(GIC_UART_IRQ, arch_uart_handler);
}

void arch_init_interrupts_cpu(void) {
    load_vector_table();
    gic_init_cpu();
}

void arch_enable_interrupts(void) {
    asm volatile("msr daifclr, #2" ::: "memory");
}

registers_t* arch_interrupt_handler(registers_t* regs, uint64_t vector) {
    switch (vector & VECTOR_TYPE_MASK) {
    case VECTOR_TYPE_IRQ:
        return irq_dispatch(regs);
    case VECTOR_TYPE_SYNC:
        return sync_dispatch(regs);
    default:
        panic("Unexpected CPU exception", regs);
        return regs;
    }
}
