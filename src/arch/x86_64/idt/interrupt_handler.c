#include <drivers/arch-specific/ps2.h>
#include <arch/x86_64/common.h>
#include <arch/x86_64/registers.h>
#include <types.h>
#include <lib/screen.h>
#include <arch/x86_64/pmio.h>
#include <exec/scheduler.h>
#include <exec/process.h>
#include <mm/fault.h>
#include <kernel/panic.h>
#include <arch/x86_64/clock.h>

extern void arch_com1_handler();

static uint16_t pic_read_isr(void) {
    arch_outb(0x20, 0x0B);
    arch_outb(0xA0, 0x0B);
    return (uint16_t)(arch_inb(0xA0) << 8) | arch_inb(0x20);
}

#define PF_ERR_PRESENT (1 << 0)
#define PF_ERR_WRITE   (1 << 1)
#define PF_ERR_USER    (1 << 2)
#define PF_ERR_FETCH   (1 << 4)

static bool lazy_fault_resolved(registers_t* regs) {
    if (!(regs->err_code & PF_ERR_USER) || (regs->err_code & PF_ERR_PRESENT)) return false;

    bool write = regs->err_code & PF_ERR_WRITE;
    bool fetch = regs->err_code & PF_ERR_FETCH;
    return vm_fault_in(process_get_current(), read_pf_addr(), write, fetch) == 0;
}

registers_t* isr_handler(registers_t* regs) {
    // -- panic killer
    if (regs->int_no == 2) {
        for (;;) {
            arch_cli();
            arch_wfi();
        }
    }

    // -- cpu exceptions
    if (regs->int_no < 32) {
        if (regs->int_no == 14 && lazy_fault_resolved(regs)) {
            return regs;
        } else if (
            (regs->int_no == 14 && regs->err_code & (1 << 2))
        ) {
            locked_printf(
                "Segmentation fault at %p (%s %p; %s)\n", regs->rip,
                (regs->err_code & (1 << 1)) ? "writing to" : "reading",
                read_pf_addr(),
                (regs->err_code & (1 << 0)) ? "protection violation" : "non-present"
            );
            thread_exit_status(11);
            return scheduler_schedule(regs);
        } else if (
            (regs->int_no == 13 && (regs->cs & 3) == 3)
        ) {
            locked_printf(
                "Segmentation fault at %p (user-mode #GP)",
                regs->rip
            );
            thread_exit_status(11);
            return scheduler_schedule(regs);
        } else {
            panic("Unexpected CPU exception", regs);
        }
    }

    // --- end of interrupt
    if (regs->int_no == 39 && !(pic_read_isr() & (1 << 7))) {
        return regs; // spurious IRQ7: no EOI
    }
    if (regs->int_no == 47 && !(pic_read_isr() & (1 << 15))) {
        arch_outb(0x20, 0x20); // spurious IRQ15: EOI master only
        return regs;
    }

    if (regs->int_no >= 32 && regs->int_no <= 47) {
        if (regs->int_no >= 40) {
            arch_outb(0xA0, 0x20);  // slave EOI (we now have modern slavery frfr)
        }
        arch_outb(0x20, 0x20);      // master EOI
    }

    // -- hardware interrupts
    if (regs->int_no == 32) {
        pit_increase_ticks();
        regs = scheduler_schedule(regs);
    } else if (regs->int_no == 33) {
#ifdef CONFIG_IO_PS2_KEYBOARD_SUPPORT
        ps2_interrupt_handler();
#endif
    } else if (regs->int_no == 36) {
        arch_com1_handler();
    } else if (regs->int_no == 0x40) {
        regs = lapic_timer_handler(regs);
    } else if (regs->int_no == 0x41) {
        regs = scheduler_schedule(regs); // thread put itself to sleep, switch away
    }

    return regs;
}
