#include <types.h>
#include <exec/scheduler.h>
#include <exec/process.h>
#include <lib/screen.h>
#include <arch/common.h>
#include <arch/signal.h>
#include <exec/unix/signal.h>

#include "common.h"

extern SYSCALL_ABI_DECLARE(own);

#ifdef CONFIG_SYSCALL_ABI_LINUX
extern SYSCALL_ABI_DECLARE(linux);
#endif

static inline syscall_abi_t get_process_abi(process_t* proc) {
    switch (proc->syscall_conv) {
#ifdef CONFIG_SYSCALL_ABI_LINUX
    case 1:
        return syscall_abi_linux;
#endif
    case 0: default:
        return syscall_abi_own;
    }
}

static bool process_can_restart(const process_t* process) {
    return process->syscall_conv == 1;
}

static void restart_syscall(registers_t* regs, const syscall_regs_t* sregs) {
    arch_syscall_restart(regs, sregs->syscall_no, sregs->arg1);
}

static uint64_t demote_restart(const syscall_abi_t* abi, process_t* process, registers_t* regs, uint64_t retval) {
    if ((int64_t)retval != SIGERR_RESTART || process_can_restart(process))
        return retval;

    abi->set_ret_value(SIGERR_INTR, regs);
    return (uint64_t)SIGERR_INTR;
}

static bool deliver_after_syscall(
    const syscall_abi_t* abi, process_t* process, registers_t* regs,
    const syscall_regs_t* sregs, uint64_t retval
) {
    bool interrupted = (int64_t)demote_restart(abi, process, regs, retval) == SIGERR_RESTART;
    sig_delivery_t delivery;

    if (!unix_signal_next_delivery(&delivery)) {
        if (interrupted) restart_syscall(regs, sregs);
        return interrupted;
    }

    if (interrupted && (delivery.action.flags & SA_RESTART))
        restart_syscall(regs, sregs);
    else if (interrupted)
        abi->set_ret_value(SIGERR_INTR, regs);

    if (!interrupted || !(delivery.action.flags & SA_RESTART))
        arch_syscall_advance(regs);

    return unix_signal_enter_handler(regs, &delivery);
}

bool syscall_handler(registers_t* regs) {
    thread_t* current_thread       = scheduler_get_current_thread();
    process_t* current_process     = current_thread->process;
    syscall_abi_t current_abi      = get_process_abi(current_process);

#if ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    uint64_t sstatus;
    asm volatile("csrr %0, sstatus" : "=r"(sstatus));
    sstatus |= (1ULL << 18);
    asm volatile("csrw sstatus, %0" :: "r"(sstatus));
    asm volatile("csrr %0, sstatus" : "=r"(sstatus));
#endif

    syscall_regs_t sregs = current_abi.to_sregs(regs);
    sregs.frame = regs;
    uint64_t syscall_num = sregs.syscall_no;

    dprintk(
        "Syscall", "Invoked %d with args arg1=%p arg2=%p arg3=%p", sregs.syscall_no,
        sregs.arg1, sregs.arg2, sregs.arg3
    );
    dprintk(
        "Syscall", "                     arg4=%p arg5=%p arg6=%p",
        sregs.arg4, sregs.arg5, sregs.arg6
    );

    uint64_t retval = 0;

    if (
        syscall_num < current_abi.table_size &&
        (*current_abi.table)[syscall_num]
    ) {
        syscall_result_t res = (*current_abi.table)[syscall_num](&sregs, current_process, current_thread);
        if (res.type == SYSCALL_RESULT_TYPE_FRAME_REPLACED)
            return true;
        retval = res.code;
    } else {
        dprintk("Syscall", "Called non-existing syscall %d", sregs.syscall_no);
        retval = current_abi.not_found_error;
    }

    current_abi.set_ret_value(retval, regs);

    dprintk("Syscall", "Return value %p (decimal %d)", retval, (int64_t)retval);

    return deliver_after_syscall(&current_abi, current_process, regs, &sregs, retval);
}
