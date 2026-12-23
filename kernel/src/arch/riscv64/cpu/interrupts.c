#include <lib/screen.h>
#include <arch/common.h>
#include <types.h>
#include <kernel/panic.h>
#include <exec/scheduler.h>
#include <exec/process.h>
#include <exec/unix/signal.h>
#include <arch/signal.h>
#include <mm/fault.h>

#include "plic.h"

#define csrw(csr, val) \
    asm volatile ("csrw " #csr ", %0" : : "r"(val) : "memory")

extern void arch_interrupt_handler_asm(void);
extern void timer_schedule_next(registers_t** regs);
extern bool syscall_handler(registers_t* regs);

void arch_init_interrupts() {
    asm volatile("csrw sscratch, zero");
    csrw(0x105, (uintptr_t)arch_interrupt_handler_asm);

    plic_init();
}

// TODO: idk store this elsewhere i'm lazy
#define FAULT_SIGILL  4
#define FAULT_SIGTRAP 5
#define FAULT_SIGBUS  7
#define FAULT_SIGSEGV 11

extern void arch_uart_handler();

static int fault_signal(uint64_t cause) {
    switch (cause) {
    case 2:  return FAULT_SIGILL;
    case 3:  return FAULT_SIGTRAP;
    case 0: case 4: case 6:
             return FAULT_SIGBUS;
    default: return FAULT_SIGSEGV;
    }
}

#define SCAUSE_INSTRUCTION_PAGE_FAULT 12
#define SCAUSE_LOAD_PAGE_FAULT        13
#define SCAUSE_STORE_PAGE_FAULT       15
#define SSTATUS_SPP                   (1ULL << 8)

static bool is_page_fault(uint64_t cause) {
    return cause == SCAUSE_INSTRUCTION_PAGE_FAULT
        || cause == SCAUSE_LOAD_PAGE_FAULT
        || cause == SCAUSE_STORE_PAGE_FAULT;
}

static bool is_signal_return_fault(const registers_t* regs, uint64_t cause) {
    return cause == SCAUSE_INSTRUCTION_PAGE_FAULT
        && !(regs->sstatus & SSTATUS_SPP)
        && regs->stval == SIGNAL_RETURN_TRAMPOLINE;
}

static bool lazy_fault_resolved(registers_t* regs, uint64_t cause) {
    if (!is_page_fault(cause) || (regs->sstatus & SSTATUS_SPP)) return false;

    bool write = cause == SCAUSE_STORE_PAGE_FAULT;
    bool fetch = cause == SCAUSE_INSTRUCTION_PAGE_FAULT;
    return vm_fault_in(process_get_current(), regs->stval, write, fetch) == 0;
}

registers_t* arch_interrupt_handler(registers_t* regs) {
    bool is_interrupt = (regs->scause >> 63) & 1;
    uint64_t cause = regs->scause & ~(1ull << 63);

    if (!is_interrupt) {
        if (cause == 8) {
            if (!syscall_handler(regs))
                regs->sepc += 4;
            return regs;
        }

        if (is_signal_return_fault(regs, cause)) {
            if (!arch_signal_return(regs, process_get_current()))
                unix_signal_terminate_current(FAULT_SIGSEGV, true);
            return regs;
        }

        if (lazy_fault_resolved(regs, cause)) return regs;

        if (!(regs->sstatus & SSTATUS_SPP)) {
            int sig = fault_signal(cause);
            locked_printf(
                "Fatal signal %d at %p (scause=%d, stval=%p)\n",
                sig, regs->sepc, (int)cause, regs->stval
            );
            unix_signal_fault_current(sig, SEGV_MAPERR, regs->stval, regs);
            return regs;
        }

        panic("Unexpected CPU exception", regs);
    } else {
        uint32_t irq = IS_PLIC_INTERRUPT(cause) ? plic_claim() : 0;

        switch (cause) {
        case 5:
            timer_schedule_next(&regs);
            break;
        case 9:
            arch_uart_handler();
            break;
        default:
            break;
        }

        if (irq)
            plic_complete(irq);
    }

    return regs;
}
