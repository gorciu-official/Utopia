#pragma once

#include <types.h>

#define SIGHUP     1
#define SIGINT     2
#define SIGQUIT    3
#define SIGILL     4
#define SIGTRAP    5
#define SIGABRT    6
#define SIGIOT     SIGABRT
#define SIGBUS     7
#define SIGFPE     8
#define SIGKILL    9
#define SIGUSR1    10
#define SIGSEGV    11
#define SIGUSR2    12
#define SIGPIPE    13
#define SIGALRM    14
#define SIGTERM    15
#define SIGSTKFLT  16
#define SIGCHLD    17
#define SIGCONT    18
#define SIGSTOP    19
#define SIGTSTP    20
#define SIGTTIN    21
#define SIGTTOU    22
#define SIGURG     23
#define SIGXCPU    24
#define SIGXFSZ    25
#define SIGVTALRM  26
#define SIGPROF    27
#define SIGWINCH   28
#define SIGIO      29
#define SIGPOLL    SIGIO
#define SIGPWR     30
#define SIGSYS     31
#define SIGRTMIN   32
#define SIGRTMAX   SIG_MAX

#define SIG_MAX        64
#define SIGBIT(sig)    (1ULL << ((sig) - 1))
#define SIG_DFL        0ULL
#define SIG_IGN        1ULL
#define SIG_CORE_FLAG  0x80

#define SIG_UNBLOCKABLE (SIGBIT(SIGKILL) | SIGBIT(SIGSTOP))
#define SIG_SYNC_MASK   (SIGBIT(SIGSEGV) | SIGBIT(SIGBUS) | SIGBIT(SIGILL) | \
                         SIGBIT(SIGFPE)  | SIGBIT(SIGTRAP))

#define SA_NOCLDSTOP 0x00000001
#define SA_NOCLDWAIT 0x00000002
#define SA_SIGINFO   0x00000004
#define SA_RESTORER  0x04000000
#define SA_ONSTACK   0x08000000
#define SA_RESTART   0x10000000
#define SA_NODEFER   0x40000000
#define SA_RESETHAND 0x80000000

#define SI_USER    0
#define SI_KERNEL  0x80
#define SI_TKILL   (-6)

typedef struct {
    uint64_t handler;
    uint64_t flags;
    uint64_t restorer;
    sigmask_t mask;
} sig_action_t;

typedef struct {
    int signo;
    int code;
    uint32_t sender_pid;
    uint64_t addr;
} sig_info_t;

typedef struct {
    sig_action_t actions[SIG_MAX + 1];
    sig_info_t infos[SIG_MAX + 1];
    sigmask_t pending;
    sigmask_t blocked;
    sigmask_t restore_mask;
    bool restore_mask_valid;
    uint64_t altstack_sp;
    uint64_t altstack_size;
    int altstack_flags;
} signal_state_t;
