#include <types.h>
#include <lib/screen.h>
#include <arch/common.h>
#include <arch/signal.h>
#include <exec/process.h>
#include <exec/unix/signal.h>
#include <kernel/traps.h>

#include "exceptions.h"

#define ESR_DATA_WRITE              (1ULL << 6)
#define ESR_DATA_CACHE_MAINTENANCE  (1ULL << 8)
#define ESR_FAULT_STATUS_TYPE       0x3C
#define ESR_FAULT_STATUS_TRANSLATE  0x04

extern bool syscall_handler(registers_t* regs);

static bool is_signal_return_fault(const registers_t* regs) {
    return exception_class(regs) == ESR_EC_INSTRUCTION_LOW
        && regs->far_el1 == SIGNAL_RETURN_TRAMPOLINE;
}

static void return_from_signal(registers_t* regs) {
    if (!arch_signal_return(regs, process_get_current()))
        unix_signal_terminate_current(SIGSEGV, true);
}

static void handle_page_fault(registers_t* regs) {
    bool fetch = exception_class(regs) == ESR_EC_INSTRUCTION_LOW;
    bool write = !fetch
        && (regs->esr_el1 & ESR_DATA_WRITE)
        && !(regs->esr_el1 & ESR_DATA_CACHE_MAINTENANCE);

    trap_try_handle_page_fault((trap_page_fault_info_t){
        .addr = regs->far_el1,
        .user = true,
        .write = write,
        .fetch = fetch,
        .lazy_resolution_possible =
            (regs->esr_el1 & ESR_FAULT_STATUS_TYPE) == ESR_FAULT_STATUS_TRANSLATE
    }, regs);
}

static int exception_signal(uint32_t class) {
    switch (class) {
    case ESR_EC_PC_ALIGNMENT:
    case ESR_EC_SP_ALIGNMENT:
        return SIGBUS;
    case ESR_EC_FP_EXCEPTION:
        return SIGFPE;
    case ESR_EC_BREAKPOINT_LOW:
    case ESR_EC_SOFT_STEP_LOW:
    case ESR_EC_WATCHPOINT_LOW:
    case ESR_EC_BRK64:
        return SIGTRAP;
    default:
        return SIGILL;
    }
}

static void raise_exception_signal(registers_t* regs) {
    int sig = exception_signal(exception_class(regs));

    locked_printf("Fatal signal %d at %p (esr=%p)\n", sig, regs->elr_el1, regs->esr_el1);
    unix_signal_fault_current(sig, SI_KERNEL, regs->elr_el1, regs);
}

void handle_user_exception(registers_t* regs) {
    if (exception_class(regs) == ESR_EC_SVC64) {
        syscall_handler(regs);
    } else if (is_signal_return_fault(regs)) {
        return_from_signal(regs);
    } else if (exception_class(regs) == ESR_EC_INSTRUCTION_LOW
            || exception_class(regs) == ESR_EC_DATA_LOW) {
        handle_page_fault(regs);
    } else {
        raise_exception_signal(regs);
    }
}
