#pragma once

#include <types.h>
#include <arch/common.h>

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

#define CLD_EXITED  1
#define CLD_KILLED  2
#define CLD_DUMPED  3

#define SEGV_MAPERR  1
#define SEGV_ACCERR  2

#define SIG_BLOCK    0
#define SIG_UNBLOCK  1
#define SIG_SETMASK  2

#define SS_ONSTACK   1
#define SS_DISABLE   2
#define MINSIGSTKSZ  2048

#define SIGERR_PERM   (-1)
#define SIGERR_SRCH   (-3)
#define SIGERR_NOMEM  (-12)
#define SIGERR_INVAL  (-22)
#define SIGERR_RESTART (-512)
#define SIGERR_INTR    (-4)

struct process;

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
    bool stopped;
    uint64_t altstack_sp;
    uint64_t altstack_size;
    int altstack_flags;
} signal_state_t;

typedef enum {
    SIG_DISP_IGNORE,
    SIG_DISP_HANDLE,
    SIG_DISP_TERMINATE,
    SIG_DISP_CORE,
    SIG_DISP_STOP,
    SIG_DISP_CONTINUE
} sig_disposition_t;

typedef struct {
    uint64_t sp;
    uint64_t size;
    int flags;
} sig_altstack_t;

typedef struct {
    int signo;
    sig_info_t info;
    sig_action_t action;
    sigmask_t saved_mask;
} sig_delivery_t;

void unix_signal_state_init(signal_state_t* s);
void unix_signal_state_fork(signal_state_t* child, const signal_state_t* parent);
void unix_signal_state_exec(signal_state_t* s);

int unix_signal_send_locked(struct process* proc, int sig, const sig_info_t* info);
void unix_signal_send(struct process* proc, int sig, const sig_info_t* info);
int unix_signal_send_pid(int pid, int sig, const sig_info_t* info);
int unix_signal_send_pgrp(uint32_t pgid, int sig, const sig_info_t* info);
int unix_signal_send_all(const struct process* sender, int sig, const sig_info_t* info);
int unix_signal_send_tid(int tgid, int tid, int sig, const sig_info_t* info);
void unix_signal_force(struct process* proc, int sig, const sig_info_t* info);
void unix_signal_child_exited(struct process* parent, const struct process* child);

bool unix_signal_pending_current(void);
int unix_signal_dequeue(struct process* proc, sig_info_t* out);
int unix_signal_take(struct process* proc, sigmask_t wanted, sig_info_t* out);

sig_disposition_t unix_signal_default_disposition(int sig);
sig_disposition_t unix_signal_disposition(const signal_state_t* s, int sig);
bool unix_signal_is_ignored(const signal_state_t* s, int sig);
sig_disposition_t unix_signal_resolve(struct process* proc, int sig, const sig_info_t* info, sig_delivery_t* out);

int unix_signal_next_delivery(sig_delivery_t* out);
bool unix_signal_enter_handler(registers_t* regs, const sig_delivery_t* delivery);
bool unix_signal_deliver_interrupt(registers_t* regs);
void unix_signal_stop_current(struct process* proc);
void unix_signal_fault_current(int sig, int code, uint64_t addr, registers_t* regs);
void unix_signal_terminate_current(int sig, bool core);

int unix_signal_action_get(struct process* proc, int sig, sig_action_t* out);
int unix_signal_action_set(struct process* proc, int sig, const sig_action_t* act, sig_action_t* old);

int unix_signal_mask_change(struct process* proc, int how, const sigmask_t* set, sigmask_t* old);
void unix_signal_mask_restore(struct process* proc, sigmask_t mask);
sigmask_t unix_signal_pending_mask(struct process* proc);

void unix_signal_suspend_begin(struct process* proc, sigmask_t mask);
void unix_signal_suspend_end(struct process* proc);

int unix_signal_altstack_get(struct process* proc, uint64_t cur_sp, sig_altstack_t* out);
int unix_signal_altstack_set(struct process* proc, uint64_t cur_sp, const sig_altstack_t* ss, sig_altstack_t* old);
uint64_t unix_signal_select_stack(struct process* proc, const sig_action_t* action, uint64_t user_sp);
