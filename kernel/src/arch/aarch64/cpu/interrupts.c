#include <types.h>
#include <lib/screen.h>
#include <arch/common.h>
#include <kernel/panic.h>

#include "gic.h"

#define VECTOR_TYPE_MASK    3
#define VECTOR_TYPE_SYNC    0
#define VECTOR_TYPE_IRQ     1

#define ESR_EC_SHIFT        26
#define ESR_EC_MASK         0x3F

extern void arch_exception_vectors(void);
extern void arch_uart_handler(void);

typedef void (*irq_handler_t)(void);

static irq_handler_t irq_handlers[GIC_MAX_IRQS];

static void irq_register(uint32_t irq, irq_handler_t handler) {
    irq_handlers[irq] = handler;
    gic_enable_irq(irq);
}

static void irq_dispatch(void) {
    uint32_t iar = gic_acknowledge();
    uint32_t irq = iar & GIC_IRQ_MASK;

    if (irq >= GIC_SPURIOUS_MIN) return;

    if (irq_handlers[irq])
        irq_handlers[irq]();

    gic_end_of_interrupt(iar);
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
    uint64_t type = vector & VECTOR_TYPE_MASK;

    if (type == VECTOR_TYPE_IRQ) {
        irq_dispatch();
        return regs;
    }

    panic("Unexpected CPU exception", regs);

    return regs;
}
