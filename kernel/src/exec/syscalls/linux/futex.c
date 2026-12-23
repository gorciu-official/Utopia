#include <config.h>
#include <drivers/clock.h>
#include <exec/unix/futex.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define FUTEX_WAIT        0
#define FUTEX_WAKE        1
#define FUTEX_REQUEUE     3
#define FUTEX_CMP_REQUEUE 4
#define FUTEX_WAIT_BITSET 9
#define FUTEX_WAKE_BITSET 10
#define FUTEX_CMD_MASK    0x7f

static int read_deadline(process_t* process, uint64_t utime, bool relative, uint64_t* out) {
    *out = 0;
    if (!utime) return 0;

    struct linux_timespec ts;
    if (copy_from_user(process, &ts, (void*)utime, sizeof(ts)) != 0) return -EFAULT;
    if (ts.tv_sec < 0 || ts.tv_nsec < 0 || ts.tv_nsec >= 1000000000) return -EINVAL;

    *out = (uint64_t)ts.tv_sec * 1000000000ULL + (uint64_t)ts.tv_nsec;
    if (relative) *out += clock_get_ns_time();
    if (!*out) *out = 1;
    return 0;
}

SYSCALL_DEFINE_LINUX(futex) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    uint64_t addr = regs->arg1;
    int cmd = (int)regs->arg2 & FUTEX_CMD_MASK;
    uint32_t val = (uint32_t)regs->arg3;
    uint32_t val3 = (uint32_t)regs->arg6;

    bool bitset_op = cmd == FUTEX_WAIT_BITSET || cmd == FUTEX_WAKE_BITSET;
    uint32_t bitset = bitset_op ? val3 : FUTEX_BITSET_ANY;
    if (!bitset) return SCRC(-EINVAL);

    switch (cmd) {
    case FUTEX_WAIT:
    case FUTEX_WAIT_BITSET: {
        uint64_t deadline;
        int err = read_deadline(process, regs->arg4, cmd == FUTEX_WAIT, &deadline);
        if (err) return SCRC(err);
        return SCRC(unix_futex_wait(process, addr, val, bitset, deadline));
    }
    case FUTEX_WAKE:
    case FUTEX_WAKE_BITSET:
        return SCRC(unix_futex_wake(process, addr, (int)val, bitset));
    case FUTEX_REQUEUE:
        return SCRC(unix_futex_requeue(process, addr, regs->arg5, (int)val, (int)regs->arg4, NULL));
    case FUTEX_CMP_REQUEUE:
        return SCRC(unix_futex_requeue(process, addr, regs->arg5, (int)val, (int)regs->arg4, &val3));
    default:
        return SCRC(-ENOSYS);
    }
}

#endif
