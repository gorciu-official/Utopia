#include <arch/common.h>
#include <mm/fault.h>
#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/unix/signal.h>
#include <kernel/traps.h>
#include <kernel/panic.h>
#include <lib/screen.h>
#include <lib/extensions.h>
#include <drivers/fbpanic.h>

registers_t* trap_try_handle_page_fault(trap_page_fault_info_t info, registers_t* regs) {
    if (info.user && info.lazy_resolution_possible) {
        // it looks like we could recover from the page fault. let's ask the VMM to do
        // so, or throw an error if that is not possible. this is because we have lazy
        // file backed mmaps and shit
        bool recovered = vm_fault_in(process_get_current(), info.addr, info.write, info.fetch) == 0;
        if (recovered) return regs;
    } else if unlikely (!info.user) {
        // let's now handle the more unlikely option of a page fault inside the kernel.
        // this is generally unnegotiable, there is no way the kernel could recover from
        // this, so let's panic
        panic("Unexpected kernel-mode CPU page fault", regs);
    }

    // we are left with one case left, that being the program accessing invalid memory,
    // so let's kill it...
    locked_printf(
        "Segmentation fault! Trying to %s %p",
        info.fetch ? "fetch from" : info.write ? "write to" : "read from", info.addr
    );
    unix_signal_fault_current(SIGSEGV, info.lazy_resolution_possible ? SEGV_MAPERR : SEGV_ACCERR, info.addr, regs);
    return regs;
}
