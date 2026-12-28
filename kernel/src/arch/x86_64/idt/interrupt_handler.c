#include <drivers/arch-specific/acpi.h>
#include <drivers/arch-specific/ps2.h>
#include <arch/x86_64/common.h>
#include <arch/x86_64/registers.h>
#include <types.h>
#include <lib/screen.h>
#include <arch/x86_64/pmio.h>
#include <exec/scheduler.h>
#include <exec/unix/signal.h>
#include <exec/process.h>
#include <mm/fault.h>
#include <kernel/panic.h>
#include <kernel/traps.h>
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

static int user_exception_signal(uint64_t int_no) {
    switch (int_no) {
    case 0: case 16: case 19: return SIGFPE;
    case 1: case 3:           return SIGTRAP;
    case 6:                   return SIGILL;
    case 17:                  return SIGBUS;
    case 13:                  return SIGSEGV;
    default:                  return 0;
    }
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
        if (regs->int_no == 14) {
            return trap_try_handle_page_fault((trap_page_fault_info_t){
                .addr = read_pf_addr(), .user = regs->err_code & PF_ERR_USER,
                .write = regs->err_code & PF_ERR_WRITE, .fetch = regs->err_code & PF_ERR_FETCH,
                .lazy_resolution_possible = !(regs->err_code & PF_ERR_PRESENT)
            }, regs);
        }

        int fault_sig = (regs->cs & 3) == 3 ? user_exception_signal(regs->int_no) : 0;
        if (fault_sig) {
            locked_printf("Fatal signal %d at %p (user-mode exception %d)", fault_sig, regs->rip, regs->int_no);
            unix_signal_fault_current(fault_sig, SI_KERNEL, regs->rip, regs);
            return regs;
        }

        panic("Unexpected CPU exception", regs);
    }

    // --- end of interrupt
    if (regs->int_no == 39 && !(pic_read_isr() & (1 << 7))) {
        return regs;
    }
    if (regs->int_no == 47 && !(pic_read_isr() & (1 << 15))) {
        arch_outb(0x20, 0x20);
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
    } else if (regs->int_no >= 32 && regs->int_no < 48) {
        acpi_irq_dispatch(regs->int_no - 32);
    }

    return regs;
}
