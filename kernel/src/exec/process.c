#include <exec/scheduler.h>
#include <exec/process.h>
#include <exec/loader.h>
#include <exec/unix/itimer.h>
#include <mm/vmm.h>
#include <mm/pmm.h>
#include <mm/user.h>
#include <arch/memory.h>
#include <arch/common.h>
#include <lib/screen.h>
#include <lib/string.h>
#include <lib/spinlock.h>
#include <fs/filesystem.h>
#include <fs/procfs.h>
#include <drivers/framebuffer.h>
#include <drivers/keyboard.h>

spinlock_t process_lock;
static process_t* process_list_head = NULL;
static uint32_t next_pid = 1;

void process_init(void) {
    spinlock_init(&process_lock);
    process_list_head = NULL;
}

static void fill_info(const process_t* proc, process_info_t* out) {
    out->pid = proc->pid;
    out->ppid = proc->ppid;
    out->pgid = proc->pgid;
    out->sid = proc->sid;
    out->zombie = proc->zombie;
    out->threads = proc->live_threads;
    out->open_fds = 0;

    for (int i = 0; i < MAX_FILES_PER_PROCESS; i++)
        if (proc->fds[i].used) out->open_fds++;

    int i = 0;
    for (; i < (int)sizeof(out->name) - 1 && proc->name[i]; i++) out->name[i] = proc->name[i];
    out->name[i] = '\0';
}

process_t* process_get_locked(uint32_t pid) {
    for (process_t* p = process_list_head; p; p = p->next)
        if (p->pid == pid) return p;

    return NULL;
}

process_t* process_first_locked(void) {
    return process_list_head;
}

process_t* process_get_by_tid_locked(uint32_t tid) {
    for (process_t* p = process_list_head; p; p = p->next)
        if (process_find_thread(p, tid)) return p;

    return NULL;
}

process_t* process_get(uint32_t pid) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);

    process_t* p = process_get_locked(pid);

    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);

    return p;
}

bool process_get_info(uint32_t pid, process_info_t* out) {
    bool found = false;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);

    for (process_t* p = process_list_head; p; p = p->next) {
        if (p->pid != pid) continue;

        fill_info(p, out);
        found = true;
        break;
    }

    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return found;
}

int process_list_pids(uint32_t* out, int max) {
    int count = 0;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);

    for (process_t* p = process_list_head; p && count < max; p = p->next)
        out[count++] = p->pid;

    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return count;
}

uint32_t process_last_pid(void) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);

    uint32_t pid = next_pid - 1;

    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return pid;
}

int process_list_fds(uint32_t pid, int* out, int max) {
    int count = 0;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);

    for (process_t* p = process_list_head; p; p = p->next) {
        if (p->pid != pid) continue;

        for (int i = 0; i < MAX_FILES_PER_PROCESS && count < max; i++)
            if (p->fds[i].used) out[count++] = i;
        break;
    }

    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    return count;
}

process_t* process_create(const char* name, void (*entry_point)(void*), uint64_t arg, int ring, thread_stack_t* stack) {
    process_t* proc = (process_t*)malloc(sizeof(process_t));
    if (!proc) {
        printk(KMT_ERROR, "Process", "Failed to allocate PCB for '%s'!", name);
        return NULL;
    }

    uint64_t* pt = clone_page_table();
    if (!pt) {
        printk(KMT_ERROR, "Process", "Failed to clone page table for '%s'!", name);
        free(proc);
        return NULL;
    }

    memset(proc, 0, sizeof(process_t));
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    proc->pid = next_pid++;
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
    proc->ppid = 0;
    proc->pgid = proc->pid;
    proc->sid = proc->pid;
    strcpy(proc->name, name);
    proc->page_table = pt;

    thread_t* main_thread = thread_create(name, entry_point, arg, ring, stack);
    if (!main_thread) {
        printk(KMT_ERROR, "Process", "Failed to create main thread for '%s'!", name);
        free_page_table(pt);
        free(proc);
        return NULL;
    }
    process_attach_thread(proc, main_thread);
    proc->main_thread = main_thread;
    proc->brk_start = 0;
    proc->brk_current = 0;
    proc->mmap_start = 0x400000000000;
    proc->mmap_current = 0x400000000000;

    memset(proc->fds, 0, sizeof(proc->fds));
    proc->fds[0].used = true;
    proc->fds[1].used = true;
    proc->fds[2].used = true;

    proc->cwd[0] = '/';
    proc->cwd[1] = '\0';

    unsigned long list_irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    proc->next = process_list_head;
    process_list_head = proc;
    spinlock_release(&process_lock);
    arch_restore_interrupts(list_irq);

    return proc;
}

void fd_entry_ref(file_desc_t* fd) {
    if (!fd || !fd->used || !fd->vnode) return;
    if (fd->vnode->ops && fd->vnode->ops->ref)
        fd->vnode->ops->ref(fd->vnode);
}

void fd_entry_release(file_desc_t* fd) {
    if (!fd || !fd->used) return;

    vnode_t* node = fd->vnode;

    fd->vnode = NULL;
    fd->offset = 0;
    fd->flags = 0;
    fd->used = false;
    fd->path[0] = '\0';

    if (node && node->ops && node->ops->release)
        node->ops->release(node);
}

void process_close_cloexec_fds(process_t* proc) {
    for (int i = 0; i < MAX_FILES_PER_PROCESS; i++) {
        if (proc->fds[i].used && (proc->fds[i].flags & O_CLOEXEC))
            fd_entry_release(&proc->fds[i]);
    }
}

void process_terminate(process_t* proc) {
    if (!proc) return;

    framebuffer_release_graphics(proc->pid);
    keyboard_release_mode(proc->pid);

    for (int i = 0; i < MAX_FILES_PER_PROCESS; i++) {
        if (proc->fds[i].used) {
            fd_entry_release(&proc->fds[i]);
        } else {
            proc->fds[i].vnode = NULL;
            proc->fds[i].path[0] = '\0';
        }
    }

    if (proc->main_thread) {
        proc->main_thread->state = THREAD_STATE_TERMINATED;
        proc->main_thread->process = NULL;
    }

    if (proc->page_table) {
        if (page_table_l4) {
            arch_set_page_table_root(kernel_page_table_phys());
        }
        free_page_table(proc->page_table);
        proc->page_table = NULL;
    }
    vm_page_list_free(&proc->owned_pages);
    vma_free_all(&proc->vmas);

    proc->main_thread = NULL;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);

    unix_itimer_real_disarm_locked(proc);

    process_t* init = NULL;
    for (process_t* p = process_list_head; p; p = p->next)
        if (p->pid == 1 && !p->zombie && p != proc) init = p;

    bool init_has_new_zombie = false;
    for (process_t* p = process_list_head; p; p = p->next) {
        if (p == proc || p->ppid != proc->pid) continue;
        p->ppid = init ? 1 : 0;
        if (init && p->zombie) init_has_new_zombie = true;
    }

    process_t** pp = &process_list_head;
    while (*pp) {
        process_t* p = *pp;
        if (p != proc && p->zombie && p->ppid == 0) { *pp = p->next; free(p); }
        else pp = &p->next;
    }
    if (init && init_has_new_zombie) scheduler_wake_all(&init->child_wq);

    process_t* parent = NULL;
    if (proc->ppid) {
        for (process_t* p = process_list_head; p; p = p->next)
            if (p->pid == proc->ppid && !p->zombie) { parent = p; break; }
    }

    if (parent) {
        proc->zombie = true;
        unix_signal_child_exited(parent, proc);
        scheduler_wake_all(&parent->child_wq);
        spinlock_release(&process_lock);
        arch_restore_interrupts(irq);
        return;
    }

    pp = &process_list_head;
    while (*pp && *pp != proc) pp = &(*pp)->next;
    if (*pp) *pp = proc->next;
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);

    free(proc);
}

int process_wait_child_ex(process_t* parent, int pid, int* status_out, uint32_t* pid_out, bool reap) {
    if (!parent) return -1;

    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);

    bool have_child = false;
    process_t* found = NULL;
    for (process_t* p = process_list_head; p; p = p->next) {
        if (p->ppid != parent->pid) continue;
        if (pid > 0 && (int)p->pid != pid) continue;
        have_child = true;
        if (p->zombie) { found = p; break; }
    }

    int ret = have_child ? 0 : -1;
    if (found) {
        if (reap) {
            process_t** pp = &process_list_head;
            while (*pp && *pp != found) pp = &(*pp)->next;
            if (*pp) *pp = found->next;
        }
        ret = (int)found->pid;
        if (pid_out) *pid_out = found->pid;
        if (status_out) *status_out = found->exit_status;
    }

    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);

    if (found && reap) free(found);
    return ret;
}

int process_wait_child(process_t* parent, int pid, int* status_out) {
    return process_wait_child_ex(parent, pid, status_out, NULL, true);
}

process_t* process_get_current(void) {
    extern thread_t* scheduler_get_current_thread(void);
    thread_t* t = scheduler_get_current_thread();
    if (t) return t->process;
    return NULL;
}

static void process_register(process_t* proc) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    proc->next = process_list_head;
    process_list_head = proc;
    spinlock_release(&process_lock);
    arch_restore_interrupts(irq);
}

static void thread_stack_release(thread_stack_t* st) {
    if (!st) return;
    if (st->base) free(st->base);
    free(st);
}

void thread_apply_clone_opts(thread_t* t, const process_clone_opts_t* opts) {
    if (opts->child_stack) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
        t->regs->rsp = opts->child_stack;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
        t->regs->x[2] = opts->child_stack;
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
        t->regs->sp = opts->child_stack;
#endif
    }
    if (opts->set_tls) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64 || ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
        t->fs_base = opts->tls;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
        t->regs->x[4] = opts->tls;
#endif
    }
    t->clear_child_tid = opts->clear_tid_addr;
}

static void publish_tid(process_t* proc, uint64_t addr, uint32_t tid) {
    if (addr) copy_to_user(proc, (void*)addr, &tid, sizeof(tid));
}

int process_spawn_thread(process_t* proc, thread_t* parent, const struct registers* frame, const process_clone_opts_t* opts) {
    uint64_t fs_base = ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
        ? parent->fs_base
        : arch_read_thread_pointer();
    thread_t* t = thread_clone_user(parent, frame, NULL, fs_base);
    if (!t) return -1;

    t->blocked_signals = parent->blocked_signals;
    thread_apply_clone_opts(t, opts);
    publish_tid(proc, opts->parent_tid_addr, t->id);
    publish_tid(proc, opts->child_tid_addr, t->id);

    int tid = (int)t->id;
    process_attach_thread(proc, t);
    scheduler_enqueue(t);
    return tid;
}

process_t* process_clone(process_t* parent, thread_t* parent_thread, const struct registers* frame, const process_clone_opts_t* opts) {
    if (!parent || !parent_thread || !frame) return NULL;

    const uint64_t stack_lo = USER_STACK_TOP - USER_STACK_SIZE;

    process_t* child = (process_t*)malloc(sizeof(process_t));
    if (!child) return NULL;
    memset(child, 0, sizeof(process_t));

    child->exit_signal = opts->exit_signal;

    child->page_table = clone_user_address_space(parent->page_table, stack_lo, USER_STACK_TOP, &child->owned_pages);
    if (!child->page_table) {
        printk(KMT_LOG, "Process", "clone: failed to copy the address space of pid %d", parent->pid);
        free(child);
        return NULL;
    }

    if (vma_clone(&child->vmas, &parent->vmas) != 0) goto fail_pt;

    thread_stack_t* stack = (thread_stack_t*)malloc(sizeof(thread_stack_t));
    void* block = stack ? page_alloc(USER_STACK_SIZE / 0x1000) : NULL;
    if (!block) {
        if (stack) free(stack);
        goto fail_pt;
    }
    memset(block, 0, USER_STACK_SIZE);

    stack->base = block;
    stack->size = USER_STACK_SIZE;
    stack->user_mapped = true;

    for (uint64_t off = 0; off < USER_STACK_SIZE; off += 0x1000) {
        if (map_page_4k(child->page_table, stack_lo + off, hhdm_virt_to_phys((uint8_t*)block + off),
                        VMF_USER | VMF_WRITE) != 0) {
            thread_stack_release(stack);
            goto fail_pt;
        }
    }

    uint64_t user_sp = 0;
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    user_sp = frame->rsp;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    user_sp = frame->x[2];
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    user_sp = frame->sp;
#endif
    stack->ptr = (void*)user_sp;

    uint64_t copy_from = (user_sp >= 128) ? user_sp - 128 : 0;
    if (copy_from < stack_lo || copy_from > USER_STACK_TOP) copy_from = stack_lo;
    if (user_sp < stack_lo || user_sp > USER_STACK_TOP) copy_from = stack_lo; // odd rsp: be safe, copy all
    memcpy((uint8_t*)block + (copy_from - stack_lo), (void*)copy_from, USER_STACK_TOP - copy_from);

    unsigned long pid_irq = arch_save_interrupts();
    spinlock_acquire(&process_lock);
    child->pid = next_pid++;
    spinlock_release(&process_lock);
    arch_restore_interrupts(pid_irq);
    child->ppid = parent->pid;
    child->pgid = parent->pgid;
    child->sid = parent->sid;
    memcpy(child->name, parent->name, sizeof(child->name));
    child->brk_start     = parent->brk_start;
    child->brk_current   = parent->brk_current;
    child->mmap_start    = parent->mmap_start;
    child->mmap_current  = parent->mmap_current;
    child->syscall_conv  = parent->syscall_conv;
    memcpy(child->fds, parent->fds, sizeof(child->fds));
    for (int i = 0; i < MAX_FILES_PER_PROCESS; i++)
        fd_entry_ref(&child->fds[i]);
    memcpy(child->cwd, parent->cwd, sizeof(child->cwd));
    unix_signal_state_fork(&child->signals, &parent->signals);

    uint64_t fs_base = ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
        ? parent_thread->fs_base
        : arch_read_thread_pointer();
    thread_t* t = thread_clone_user(parent_thread, frame, stack, fs_base);
    if (!t) {
        thread_stack_release(stack);
        goto fail_pt;
    }
    process_attach_thread(child, t);
    child->main_thread = t;
    child->main_tid = t->id;
    t->blocked_signals = parent_thread->blocked_signals;

    if (opts) {
        thread_apply_clone_opts(t, opts);
        if (opts->child_tid_addr) {
            uint32_t* slot = (uint32_t*)vm_user_to_kernel(child->page_table, opts->child_tid_addr);
            if (slot) *slot = t->id;
        }
    }

    process_register(child);
    scheduler_enqueue(t);
    return child;

fail_pt:
    free_page_table(child->page_table);
    vm_page_list_free(&child->owned_pages);
    vma_free_all(&child->vmas);
    free(child);
    return NULL;
}

void process_replace(process_t* proc, thread_t* thread, struct registers* frame, struct exec_prepared* prepared, const char* name) {
    (void)frame;

    uint64_t* old_pt = proc->page_table;
    thread_stack_t* old_stack = thread->stacks.main;

    proc->page_table = prepared->l4;
    arch_set_page_table_root(hhdm_virt_to_phys(prepared->l4));

    free_page_table(old_pt);
    vm_page_list_free(&proc->owned_pages);
    vma_free_all(&proc->vmas);
    thread_stack_release(old_stack);

    process_close_cloexec_fds(proc);
    unix_signal_state_exec(&proc->signals);

    proc->owned_pages = prepared->pages;
    thread->stacks.main = prepared->stack;
    prepared->l4 = NULL;
    prepared->stack = NULL;
    memset(&prepared->pages, 0, sizeof(prepared->pages));

    proc->brk_start     = prepared->brk_start;
    proc->brk_current   = prepared->brk_start;
    proc->mmap_start    = 0x400000000000;
    proc->mmap_current  = proc->mmap_start;

    if (name) {
        size_t i = 0;
        for (; name[i] && i < sizeof(proc->name) - 1; i++) proc->name[i] = name[i];
        proc->name[i] = '\0';
    }

    thread->fs_base = 0;
    if (thread->fpu_state) {
        arch_fpu_init_state(thread->fpu_state);
        arch_fpu_restore(thread->fpu_state);
    }
    arch_write_thread_pointer(0);
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64

    memset(frame, 0, sizeof(*frame));
    frame->rip    = prepared->entry;
    frame->rsp    = prepared->sp;
    frame->rflags = 0x202;
    frame->cs     = 0x1b;
    frame->ss     = 0x23;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    uint64_t sstatus = frame->sstatus;
    uint64_t scause  = frame->scause;
    memset(frame, 0, sizeof(*frame));
    frame->sstatus = sstatus;
    frame->scause  = scause;
    frame->x[2]    = prepared->sp;
    frame->sepc    = prepared->entry - 4;
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    memset(frame, 0, sizeof(*frame));
    frame->sp      = prepared->sp;
    frame->elr_el1 = prepared->entry;
#endif
}

int process_resolve_at(process_t* proc, int dirfd, const char* path, char* out) {
    if (!proc || !path || !out) {
        return -VFS_EINVAL;
    }

    char expanded[VFS_PATH_MAX];
    if (procfs_expand_self(path, proc->pid, expanded) == 0) {
        path = expanded;
    }

    if (path[0] == '/' || path[0] == '\0' || dirfd == VFS_AT_FDCWD) {
        return vfs_resolve_path(proc->cwd, path, out);
    }

    if (dirfd < 0 || dirfd >= MAX_FILES_PER_PROCESS || !proc->fds[dirfd].used) {
        return -VFS_EBADF;
    }

    file_desc_t* fd = &proc->fds[dirfd];
    if (!fd->vnode || fd->vnode->type != VNODE_TYPE_DIR) {
        return -VFS_ENOTDIR;
    }
    if (!fd->path[0]) {
        return -VFS_ENOENT;
    }

    return vfs_resolve_path(fd->path, path, out);
}

int process_chdir(process_t* proc, const char* resolved_path) {
    if (!proc || !resolved_path || resolved_path[0] != '/') {
        return -VFS_EINVAL;
    }

    int len = strlen(resolved_path);
    if (len >= PROCESS_CWD_MAX) {
        return -VFS_ENAMETOOLONG;
    }

    memcpy(proc->cwd, resolved_path, len + 1);
    return 0;
}
