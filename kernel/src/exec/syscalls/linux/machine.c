#include <lib/string.h>

#include <mm/pmm.h>
#include <mm/user.h>

#include <drivers/clock.h>

#include <exec/scheduler.h>

#include "../common.h"
#include "common.h"

static char linux_hostname[65] = "utopia-pc";

SYSCALL_DEFINE_LINUX(uname) {
    (void)thread;

    void* uptr = (void*)regs->arg1;
    if (!uptr) return SCRC(-EFAULT);

    struct utsname k;
    memset(&k, 0, sizeof(k));
    strcpy(k.sysname, "Utopia");
    strcpy(k.nodename, linux_hostname);
    strcpy(k.release, UTOPIA_VERSION);
    strcpy(k.version, "(no build information)");
#if ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    strcpy(k.machine, "riscv64");
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    strcpy(k.machine, "aarch64");
#else
    strcpy(k.machine, "x86_64");
#endif
    strcpy(k.domainname, "");

    if (copy_to_user(process, uptr, &k, sizeof(k)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(sethostname) {
    (void)thread;

    const char* uname = (const char*)regs->arg1;
    size_t len = (size_t)regs->arg2;

    if (len > 64)
        return SCRC(-EINVAL);
    if (len && !uname)
        return SCRC(-EFAULT);

    if (len) {
        char tmp[65];
        if (copy_from_user(process, tmp, uname, len) != 0)
            return SCRC(-EFAULT);
        memcpy(linux_hostname, tmp, len);
    }
    linux_hostname[len] = '\0';

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(clock_gettime) {
    (void)thread;

    int64_t clock_id = (int64_t)regs->arg1;
    void* uts = (void*)regs->arg2;

    if (!uts) return SCRC(-EFAULT);

    switch (clock_id) {
        case LINUX_CLOCK_REALTIME:
        case LINUX_CLOCK_REALTIME_COARSE:
        case LINUX_CLOCK_MONOTONIC:
        case LINUX_CLOCK_MONOTONIC_RAW:
        case LINUX_CLOCK_MONOTONIC_COARSE:
        case LINUX_CLOCK_BOOTTIME:
        case LINUX_CLOCK_PROCESS_CPUTIME_ID:
        case LINUX_CLOCK_THREAD_CPUTIME_ID:
            break;
        default:
            return SCRC(-EINVAL);
    }

    uint64_t ns = clock_get_ns_time();
    struct linux_timespec ts;
    ts.tv_sec  = (int64_t)(ns / LINUX_NS_PER_SEC);
    ts.tv_nsec = (int64_t)(ns % LINUX_NS_PER_SEC);

    if (copy_to_user(process, uts, &ts, sizeof(ts)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(gettimeofday) {
    (void)thread;

    void* utv = (void*)regs->arg1;
    if (!utv) return SCRC(0);

    uint64_t ns = clock_get_ns_time();
    struct linux_timeval tv;
    tv.tv_sec  = (int64_t)(ns / LINUX_NS_PER_SEC);
    tv.tv_usec = (int64_t)(ns % LINUX_NS_PER_SEC / LINUX_NS_PER_USEC);

    if (copy_to_user(process, utv, &tv, sizeof(tv)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(time) {
    (void)thread;

    int64_t seconds = (int64_t)(clock_get_ns_time() / LINUX_NS_PER_SEC);
    void* utime = (void*)regs->arg1;

    if (utime && copy_to_user(process, utime, &seconds, sizeof(seconds)) != 0)
        return SCRC(-EFAULT);

    return SCRC(seconds);
}

SYSCALL_DEFINE_LINUX(nanosleep) {
    (void)thread;

    void* ureq = (void*)regs->arg1;
    void* urem = (void*)regs->arg2;

    struct linux_timespec req;
    if (!ureq || copy_from_user(process, &req, ureq, sizeof(req)) != 0)
        return SCRC(-EFAULT);

    if (req.tv_sec < 0 || req.tv_nsec < 0 || req.tv_nsec >= (int64_t)LINUX_NS_PER_SEC)
        return SCRC(-EINVAL);

    uint64_t deadline = clock_get_ns_time() + LINUX_NS_PER_SEC * (uint64_t)req.tv_sec + (uint64_t)req.tv_nsec;
    bool completed = scheduler_sleep_until(deadline);

    struct linux_timespec rem = {0};
    uint64_t now = clock_get_ns_time();
    if (!completed && deadline > now) {
        rem.tv_sec = (deadline - now) / LINUX_NS_PER_SEC;
        rem.tv_nsec = (deadline - now) % LINUX_NS_PER_SEC;
    }

    if (urem && copy_to_user(process, urem, &rem, sizeof(rem)) != 0)
        return SCRC(-EFAULT);

    return SCRC(completed ? 0 : -EINTR);
}

SYSCALL_DEFINE_LINUX(clock_nanosleep) {
    (void)thread;

    int64_t clock_id = (int64_t)regs->arg1;
    int64_t flags = (int64_t)regs->arg2;
    void* ureq = (void*)regs->arg3;

    if (!ureq) return SCRC(-EFAULT);

    struct linux_timespec req;
    if (copy_from_user(process, &req, ureq, sizeof(req)) != 0)
        return SCRC(-EFAULT);

    switch (clock_id) {
        case LINUX_CLOCK_REALTIME:
        case LINUX_CLOCK_MONOTONIC:
        case LINUX_CLOCK_BOOTTIME:
        case LINUX_CLOCK_PROCESS_CPUTIME_ID:
            break;
        default:
            return SCRC(-EINVAL);
    }

    if (flags & ~(int64_t)LINUX_TIMER_ABSTIME)
        return SCRC(-EINVAL);

    int64_t sec = req.tv_sec;
    int64_t nsec = req.tv_nsec;

    if (sec < 0 || nsec < 0 || nsec >= (int64_t)LINUX_NS_PER_SEC)
        return SCRC(-EINVAL);

    uint64_t base = (flags & LINUX_TIMER_ABSTIME) ? 0 : clock_get_ns_time();
    uint64_t span = LINUX_NS_PER_SEC * (uint64_t)sec + (uint64_t)nsec;
    uint64_t deadline;

    if ((uint64_t)sec > ((~0ULL) - (uint64_t)nsec) / LINUX_NS_PER_SEC ||
        span > (~0ULL) - base)
        deadline = (~0ULL);
    else
        deadline = base + span;

    return SCRC(scheduler_sleep_until(deadline) ? 0 : -EINTR);
}

SYSCALL_DEFINE_LINUX(sysinfo) {
    (void)thread;

    void* uinfo = (void*)regs->arg1;
    if (!uinfo) return SCRC(-EFAULT);

    struct linux_sysinfo info;
    memset(&info, 0, sizeof(info));
    info.uptime   = (int64_t)(clock_get_ns_time() / LINUX_NS_PER_SEC);
    info.mem_unit = 1;
    memory_get_stats(&info.totalram, &info.freeram);

    if (copy_to_user(process, uinfo, &info, sizeof(info)) != 0)
        return SCRC(-EFAULT);

    return SCRC(0);
}
