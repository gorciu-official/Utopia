#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/unix/signal.h>
#include <arch/signal.h>

void unix_signal_terminate_current(int sig, bool core) {
    process_exit_group(sig | (core ? SIG_CORE_FLAG : 0));
}

static void apply_default(process_t* proc, sig_disposition_t d, int sig) {
    switch (d) {
    case SIG_DISP_TERMINATE: unix_signal_terminate_current(sig, false); break;
    case SIG_DISP_CORE:      unix_signal_terminate_current(sig, true);  break;
    case SIG_DISP_STOP:      unix_signal_stop_current(proc);            break;
    default:                                                       break;
    }
}

int unix_signal_next_delivery(sig_delivery_t* out) {
    process_t* proc = process_get_current();
    if (!proc)
        return 0;

    if (process_thread_must_exit(scheduler_get_current_thread()))
        thread_exit_status(proc->exit_status);

    sig_info_t info;
    int sig;

    while ((sig = unix_signal_dequeue(proc, &info))) {
        sig_disposition_t d = unix_signal_resolve(proc, sig, &info, out);

        if (d == SIG_DISP_HANDLE)
            return sig;

        apply_default(proc, d, sig);
    }

    return 0;
}

bool unix_signal_enter_handler(registers_t* regs, const sig_delivery_t* delivery) {
    if (!arch_signal_setup_frame(regs, process_get_current(), delivery))
        unix_signal_terminate_current(SIGSEGV, true);

    return true;
}

bool unix_signal_deliver_interrupt(registers_t* regs) {
    sig_delivery_t delivery;

    return unix_signal_next_delivery(&delivery) && unix_signal_enter_handler(regs, &delivery);
}

void unix_signal_fault_current(int sig, int code, uint64_t addr, registers_t* regs) {
    process_t* proc = process_get_current();
    if (!proc)
        return;

    sig_info_t info = { .code = code, .addr = addr };
    unix_signal_force(proc, sig, &info);

    if (!unix_signal_deliver_interrupt(regs))
        unix_signal_terminate_current(sig, true);
}
