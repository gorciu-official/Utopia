#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/signal.h>
#include <arch/signal.h>

void signal_terminate_current(int sig, bool core) {
    thread_exit_status(sig | (core ? SIG_CORE_FLAG : 0));
}

static void apply_default(process_t* proc, sig_disposition_t d, int sig) {
    switch (d) {
    case SIG_DISP_TERMINATE: signal_terminate_current(sig, false); break;
    case SIG_DISP_CORE:      signal_terminate_current(sig, true);  break;
    case SIG_DISP_STOP:      signal_stop_current(proc);            break;
    default:                                                       break;
    }
}

int signal_next_delivery(sig_delivery_t* out) {
    process_t* proc = process_get_current();
    if (!proc)
        return 0;

    sig_info_t info;
    int sig;

    while ((sig = signal_dequeue(proc, &info))) {
        sig_disposition_t d = signal_resolve(proc, sig, &info, out);

        if (d == SIG_DISP_HANDLE)
            return sig;

        apply_default(proc, d, sig);
    }

    return 0;
}

bool signal_enter_handler(registers_t* regs, const sig_delivery_t* delivery) {
    if (!arch_signal_setup_frame(regs, process_get_current(), delivery))
        signal_terminate_current(SIGSEGV, true);

    return true;
}

bool signal_deliver_interrupt(registers_t* regs) {
    sig_delivery_t delivery;

    return signal_next_delivery(&delivery) && signal_enter_handler(regs, &delivery);
}

void signal_fault_current(int sig, int code, uint64_t addr, registers_t* regs) {
    process_t* proc = process_get_current();
    if (!proc)
        return;

    sig_info_t info = { .code = code, .addr = addr };
    signal_force(proc, sig, &info);

    if (!signal_deliver_interrupt(regs))
        signal_terminate_current(sig, true);
}
