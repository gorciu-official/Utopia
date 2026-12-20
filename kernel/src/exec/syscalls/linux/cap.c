#include <config.h>

#include <lib/string.h>
#include <mm/user.h>

#include "../common.h"
#include "common.h"

#ifdef CONFIG_SYSCALL_ABI_LINUX

#define CAPABILITY_VERSION_1 0x19980330
#define CAPABILITY_VERSION_2 0x20071026
#define CAPABILITY_VERSION_3 0x20080522

#define ALL_CAPABILITIES 0xffffffffu

#define PR_SET_PDEATHSIG      1
#define PR_GET_PDEATHSIG      2
#define PR_GET_DUMPABLE       3
#define PR_SET_DUMPABLE       4
#define PR_GET_KEEPCAPS       7
#define PR_SET_KEEPCAPS       8
#define PR_SET_NAME           15
#define PR_GET_NAME           16
#define PR_GET_SECUREBITS     27
#define PR_SET_SECUREBITS     28
#define PR_SET_TIMERSLACK     29
#define PR_GET_TIMERSLACK     30
#define PR_CAPBSET_READ       23
#define PR_CAPBSET_DROP       24
#define PR_SET_CHILD_SUBREAPER 36
#define PR_SET_NO_NEW_PRIVS   38
#define PR_GET_NO_NEW_PRIVS   39

#define TASK_COMM_LEN 16

struct cap_header {
    uint32_t version;
    int32_t pid;
};

struct cap_data {
    uint32_t effective;
    uint32_t permitted;
    uint32_t inheritable;
};

static int cap_words(uint32_t version) {
    switch (version) {
    case CAPABILITY_VERSION_1: return 1;
    case CAPABILITY_VERSION_2:
    case CAPABILITY_VERSION_3: return 2;
    default:                   return 0;
    }
}

static int load_header(process_t* process, const void* uheader, struct cap_header* header) {
    if (!uheader || copy_from_user(process, header, uheader, sizeof(*header)) != 0) return -EFAULT;
    return 0;
}

static int reject_unknown_version(process_t* process, void* uheader, struct cap_header* header) {
    header->version = CAPABILITY_VERSION_3;
    if (copy_to_user(process, uheader, header, sizeof(*header)) != 0) return -EFAULT;
    return -EINVAL;
}

// Utopia has no capability model: every process is root with every capability.
SYSCALL_DEFINE_LINUX(capget) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    struct cap_header header;
    int err = load_header(process, (const void*)regs->arg1, &header);
    if (err) return SCRC(err);

    int words = cap_words(header.version);
    if (!words) return SCRC(reject_unknown_version(process, (void*)regs->arg1, &header));
    if (!regs->arg2) return SCRC(0);

    struct cap_data data[2] = {0};
    for (int i = 0; i < words; i++)
        data[i].effective = data[i].permitted = ALL_CAPABILITIES;

    if (copy_to_user(process, (void*)regs->arg2, data, words * sizeof(data[0])) != 0)
        return SCRC(-EFAULT);
    return SCRC(0);
}

SYSCALL_DEFINE_LINUX(capset) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    struct cap_header header;
    int err = load_header(process, (const void*)regs->arg1, &header);
    if (err) return SCRC(err);

    if (!cap_words(header.version))
        return SCRC(reject_unknown_version(process, (void*)regs->arg1, &header));
    return SCRC(0);
}

static int copy_task_name(process_t* process, void* uname) {
    char name[TASK_COMM_LEN];
    memset(name, 0, sizeof(name));
    for (int i = 0; i < TASK_COMM_LEN - 1 && process->name[i]; i++)
        name[i] = process->name[i];

    return copy_to_user(process, uname, name, sizeof(name)) != 0 ? -EFAULT : 0;
}

static int store_int(process_t* process, void* uvalue, int value) {
    return (!uvalue || copy_to_user(process, uvalue, &value, sizeof(value)) != 0) ? -EFAULT : 0;
}

SYSCALL_DEFINE_LINUX(prctl) {
    (void)thread;
    if (!process) return SCRC(-EINVAL);

    switch ((int)regs->arg1) {
    case PR_SET_PDEATHSIG:
    case PR_SET_DUMPABLE:
    case PR_SET_KEEPCAPS:
    case PR_SET_NAME:
    case PR_SET_SECUREBITS:
    case PR_SET_TIMERSLACK:
    case PR_SET_CHILD_SUBREAPER:
    case PR_SET_NO_NEW_PRIVS:
    case PR_CAPBSET_DROP:
        return SCRC(0);

    case PR_GET_PDEATHSIG:  return SCRC(store_int(process, (void*)regs->arg2, 0));
    case PR_GET_NAME:       return SCRC(copy_task_name(process, (void*)regs->arg2));
    case PR_GET_DUMPABLE:   return SCRC(1);
    case PR_GET_KEEPCAPS:
    case PR_GET_SECUREBITS:
    case PR_GET_NO_NEW_PRIVS:
        return SCRC(0);
    case PR_GET_TIMERSLACK: return SCRC(50000);
    case PR_CAPBSET_READ:   return SCRC(1);

    default:
        return SCRC(-EINVAL);
    }
}

#endif
