#include <config.h>

#include <exec/unix/itimer.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define ITIMER_REAL     0
#define ITIMER_VIRTUAL  1
#define ITIMER_PROF     2

#define LINUX_USEC_PER_SEC  1000000ULL
#define ITIMER_MAX_SECONDS  (1ULL << 32)

struct linux_itimerval {
    struct linux_timeval it_interval;
    struct linux_timeval it_value;
};

static bool timeval_valid(const struct linux_timeval* tv) {
    return tv->tv_sec >= 0 && tv->tv_usec >= 0 && tv->tv_usec < (int64_t)LINUX_USEC_PER_SEC;
}

static uint64_t timeval_to_ns(const struct linux_timeval* tv) {
    uint64_t sec = (uint64_t)tv->tv_sec;
    if (sec > ITIMER_MAX_SECONDS) sec = ITIMER_MAX_SECONDS;
    return sec * LINUX_NS_PER_SEC + (uint64_t)tv->tv_usec * LINUX_NS_PER_USEC;
}

static struct linux_timeval ns_to_timeval_ceil(uint64_t ns) {
    uint64_t usec_total = (ns + LINUX_NS_PER_USEC - 1) / LINUX_NS_PER_USEC;
    return (struct linux_timeval){
        .tv_sec = (int64_t)(usec_total / LINUX_USEC_PER_SEC),
        .tv_usec = (int64_t)(usec_total % LINUX_USEC_PER_SEC)
    };
}

static int check_which(int which) {
    if (which == ITIMER_REAL) return 0;
    if (which == ITIMER_VIRTUAL || which == ITIMER_PROF) return -ENOSYS;
    return -EINVAL;
}

static int read_itimerval(process_t* process, const void* uval, struct linux_itimerval* out) {
    if (!uval) {
        *out = (struct linux_itimerval){0};
        return 0;
    }
    if (copy_from_user(process, out, uval, sizeof(*out)) != 0) return -EFAULT;
    if (!timeval_valid(&out->it_value) || !timeval_valid(&out->it_interval)) return -EINVAL;
    return 0;
}

static int write_itimerval(process_t* process, void* uval, uint64_t value_ns, uint64_t interval_ns) {
    struct linux_itimerval val = {
        .it_interval = ns_to_timeval_ceil(interval_ns),
        .it_value = ns_to_timeval_ceil(value_ns)
    };
    return copy_to_user(process, uval, &val, sizeof(val)) != 0 ? -EFAULT : 0;
}

SYSCALL_DEFINE_LINUX(alarm) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    uint64_t seconds = (uint32_t)regs->arg1;
    uint64_t old_value_ns;
    unix_itimer_real_set(process, seconds * LINUX_NS_PER_SEC, 0, &old_value_ns, NULL);

    return SCRC((old_value_ns + LINUX_NS_PER_SEC - 1) / LINUX_NS_PER_SEC);
}

SYSCALL_DEFINE_LINUX(getitimer) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = check_which((int)regs->arg1);
    if (err) return SCRC(err);
    if (!regs->arg2) return SCRC(-EFAULT);

    uint64_t value_ns, interval_ns;
    unix_itimer_real_get(process, &value_ns, &interval_ns);

    return SCRC(write_itimerval(process, (void*)regs->arg2, value_ns, interval_ns));
}

SYSCALL_DEFINE_LINUX(setitimer) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    int err = check_which((int)regs->arg1);
    if (err) return SCRC(err);

    struct linux_itimerval val;
    err = read_itimerval(process, (const void*)regs->arg2, &val);
    if (err) return SCRC(err);

    uint64_t old_value_ns, old_interval_ns;
    unix_itimer_real_set(process, timeval_to_ns(&val.it_value), timeval_to_ns(&val.it_interval), &old_value_ns, &old_interval_ns);

    if (regs->arg3)
        return SCRC(write_itimerval(process, (void*)regs->arg3, old_value_ns, old_interval_ns));
    return SCRC(0);
}

#endif
