#pragma once

#include <types.h>

#define GIC_IRQ_MASK        0x3FFU
#define GIC_SPURIOUS_MIN    1020U
#define GIC_MAX_IRQS        1020U
#define GIC_UART_IRQ        33U
#define GIC_VIRTUAL_TIMER_IRQ 27U

void gic_init(void);
void gic_init_cpu(void);
void gic_enable_irq(uint32_t irq);
uint32_t gic_acknowledge(void);
void gic_end_of_interrupt(uint32_t iar);
