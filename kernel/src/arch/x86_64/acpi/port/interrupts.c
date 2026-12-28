#include <arch/common.h>
#include <arch/x86_64/common.h>
#include <drivers/arch-specific/acpi.h>
#include <uacpi/kernel_api.h>

#include "work.h"

#define PIC_IRQ_COUNT 16

typedef struct {
    uacpi_interrupt_handler handler;
    uacpi_handle context;
} irq_slot_t;

static irq_slot_t irq_slots[PIC_IRQ_COUNT];
static uint32_t irqs_in_flight = 0;

void acpi_irq_dispatch(uint32_t irq) {
    __atomic_fetch_add(&irqs_in_flight, 1, __ATOMIC_ACQUIRE);

    uacpi_interrupt_handler handler = __atomic_load_n(&irq_slots[irq].handler, __ATOMIC_ACQUIRE);

    if (handler)
        handler(irq_slots[irq].context);

    __atomic_fetch_sub(&irqs_in_flight, 1, __ATOMIC_RELEASE);
}

void acpi_wait_for_irqs(void) {
    while (__atomic_load_n(&irqs_in_flight, __ATOMIC_ACQUIRE))
        __builtin_ia32_pause();
}

uacpi_status uacpi_kernel_install_interrupt_handler(
    uacpi_u32 irq, uacpi_interrupt_handler handler, uacpi_handle context, uacpi_handle* out_irq_handle
) {
    if (irq >= PIC_IRQ_COUNT)
        return UACPI_STATUS_INVALID_ARGUMENT;

    if (irq_slots[irq].handler)
        return UACPI_STATUS_ALREADY_EXISTS;

    irq_slots[irq].context = context;
    __atomic_store_n(&irq_slots[irq].handler, handler, __ATOMIC_RELEASE);
    arch_x86_64_pic_set_level_triggered(irq);
    arch_x86_64_pic_unmask(irq);

    *out_irq_handle = &irq_slots[irq];
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_uninstall_interrupt_handler(
    uacpi_interrupt_handler handler, uacpi_handle irq_handle
) {
    irq_slot_t* slot = irq_handle;

    if (slot->handler != handler)
        return UACPI_STATUS_NOT_FOUND;

    __atomic_store_n(&slot->handler, NULL, __ATOMIC_RELEASE);
    return UACPI_STATUS_OK;
}
