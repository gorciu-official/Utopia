#include <config.h>

#include <fs/vnode.h>
#include <mm/user.h>

#include "common.h"
#include "vt.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define VT_COUNT_MAX 63

struct vt_stat {
    uint16_t v_active;
    uint16_t v_signal;
    uint16_t v_state;
};

struct vt_mode {
    uint8_t mode;
    uint8_t waitv;
    uint16_t relsig;
    uint16_t acqsig;
    uint16_t frsig;
};

static int active_vt = 1;
static struct vt_mode vt_mode;

static int copy_out(process_t* process, void* arg, const void* value, size_t size) {
    return (arg && copy_to_user(process, arg, value, size) == 0) ? 0 : -EFAULT;
}

static int get_state(process_t* process, void* arg) {
    struct vt_stat state = { .v_active = (uint16_t)active_vt, .v_state = 1u << 1 };
    return copy_out(process, arg, &state, sizeof(state));
}

static int set_mode(process_t* process, const void* arg) {
    struct vt_mode mode;
    if (!arg || copy_from_user(process, &mode, arg, sizeof(mode)) != 0)
        return -EFAULT;

    vt_mode = mode;
    return 0;
}

static int activate(int vt) {
    if (vt < 1 || vt > VT_COUNT_MAX) return -EINVAL;

    active_vt = vt;
    return 0;
}

bool is_vt_ioctl(unsigned long cmd) {
    return cmd >= VT_OPENQRY && cmd <= VT_WAITACTIVE;
}

int ioctl_vt(process_t* process, unsigned long cmd, void* arg) {
    switch (cmd) {
    case VT_OPENQRY:    return copy_out(process, arg, &active_vt, sizeof(active_vt));
    case VT_GETMODE:    return copy_out(process, arg, &vt_mode, sizeof(vt_mode));
    case VT_SETMODE:    return set_mode(process, arg);
    case VT_GETSTATE:   return get_state(process, arg);
    case VT_ACTIVATE:   return activate((int)(uintptr_t)arg);
    case VT_RELDISP:
    case VT_WAITACTIVE: return 0;
    default:            return -EINVAL;
    }
}

#endif
