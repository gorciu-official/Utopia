#include <exec/process.h>
#include <exec/scheduler.h>
#include <exec/signal.h>

void signal_terminate_current(int sig, bool core) {
    thread_exit_status(sig | (core ? SIG_CORE_FLAG : 0));
}

static bool handle_fatal(sig_disposition_t d, int sig) {
    if (d != SIG_DISP_TERMINATE && d != SIG_DISP_CORE)
        return false;

    signal_terminate_current(sig, d == SIG_DISP_CORE);
    return true;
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

        if (handle_fatal(d, sig))
            return 0;
    }

    return 0;
}
