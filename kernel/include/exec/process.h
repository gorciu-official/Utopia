#pragma once

#include <types.h>
#include <exec/scheduler.h>
#include <exec/signal.h>
#include <lib/spinlock.h>
#include <mm/vmm.h>
#include <mm/vma.h>

#define MAX_PROCESSES 256
#define MAX_FILES_PER_PROCESS 32

#define FD_PATH_MAX 256
#define PROCESS_CWD_MAX 256

struct vnode;

typedef struct file_desc {
    struct vnode* vnode;
    uint64_t offset;
    int flags;
    bool used;
    char path[FD_PATH_MAX];
} file_desc_t;

typedef struct process {
    uint32_t pid;
    uint32_t ppid;
    uint32_t pgid;
    uint32_t sid;
    char name[32];
    uint64_t* page_table;
    uint64_t brk_start;
    uint64_t brk_current;
    uint64_t mmap_start;
    uint64_t mmap_current;
    struct thread* main_thread;
    struct process* next;
    file_desc_t fds[MAX_FILES_PER_PROCESS];
    char cwd[PROCESS_CWD_MAX];
    int syscall_conv;
    vm_page_list_t owned_pages;
    vm_area_list_t vmas;

    bool         zombie;
    int          exit_status;
    uint32_t     main_tid;
    wait_queue_t child_wq;
    wait_queue_t signal_wq;

    signal_state_t signals;
    int exit_signal;

    uint64_t itimer_real_deadline_ns;
    uint64_t itimer_real_interval_ns;
} process_t;

typedef struct process_info {
    uint32_t pid;
    uint32_t ppid;
    char name[32];
    bool zombie;
    uint32_t open_fds;
} process_info_t;

void process_init(void);

extern bool process_get_info(uint32_t pid, process_info_t* out);
extern spinlock_t process_lock;

extern process_t* process_get(uint32_t pid);
extern process_t* process_get_locked(uint32_t pid);
extern process_t* process_get_by_tid_locked(uint32_t tid);
extern process_t* process_first_locked(void);
extern int process_list_pids(uint32_t* out, int max);
extern int process_list_fds(uint32_t pid, int* out, int max);

extern void fd_entry_ref(file_desc_t* fd);
extern void fd_entry_release(file_desc_t* fd);
extern void process_close_cloexec_fds(process_t* proc);

extern process_t* process_create(const char* name, void (*entry_point)(void*), uint64_t arg, int ring, thread_stack_t* stack);
extern void process_terminate(process_t* proc);

extern int process_wait_child(process_t* parent, int pid, int* status_out);
extern int process_wait_child_ex(process_t* parent, int pid, int* status_out, uint32_t* pid_out, bool reap);
extern process_t* process_get_current(void);

extern int process_resolve_at(process_t* proc, int dirfd, const char* path, char* out);
extern int process_chdir(process_t* proc, const char* resolved_path);

struct registers;
struct exec_prepared;

typedef struct {
    uint64_t child_stack;
    bool     set_tls;
    uint64_t tls;
    uint64_t child_tid_addr;
} process_clone_opts_t;

process_t* process_clone(process_t* parent, thread_t* parent_thread, const struct registers* frame, const process_clone_opts_t* opts);

void process_replace(process_t* proc, thread_t* thread, struct registers* frame, struct exec_prepared* prepared, const char* name);
