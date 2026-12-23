#include <arch/common.h>
#include <exec/unix/futex.h>
#include <exec/process.h>
#include <mm/user.h>

static unsigned long group_lock(process_t* proc) {
    unsigned long irq = arch_save_interrupts();
    spinlock_acquire(&proc->thread_lock);
    return irq;
}

static void group_unlock(process_t* proc, unsigned long irq) {
    spinlock_release(&proc->thread_lock);
    arch_restore_interrupts(irq);
}

void process_attach_thread(process_t* proc, thread_t* t) {
    unsigned long irq = group_lock(proc);
    t->process = proc;
    t->sibling = proc->threads;
    proc->threads = t;
    proc->live_threads++;
    group_unlock(proc, irq);
}

static void unlink_thread(process_t* proc, thread_t* t) {
    thread_t** link = &proc->threads;
    while (*link && *link != t) link = &(*link)->sibling;
    if (!*link) return;

    *link = t->sibling;
    proc->live_threads--;
}

bool process_detach_thread(process_t* proc, thread_t* t) {
    unsigned long irq = group_lock(proc);
    unlink_thread(proc, t);

    bool last = proc->live_threads == 0;
    if (!last) {
        // the user stack stays mapped, so a survivor has to own it
        if (t->stacks.main) {
            proc->threads->stacks.main = t->stacks.main;
            t->stacks.main = NULL;
        }
        if (proc->main_thread == t) proc->main_thread = proc->threads;
        scheduler_wake_all(&proc->thread_exit_wq);
    }

    group_unlock(proc, irq);
    return last;
}

thread_t* process_find_thread(process_t* proc, uint32_t tid) {
    unsigned long irq = group_lock(proc);
    thread_t* t = proc->threads;
    while (t && t->id != tid) t = t->sibling;
    group_unlock(proc, irq);
    return t;
}

void process_interrupt_threads(process_t* proc) {
    unsigned long irq = group_lock(proc);
    for (thread_t* t = proc->threads; t; t = t->sibling)
        scheduler_interrupt(t);
    group_unlock(proc, irq);
}

bool process_thread_must_exit(const thread_t* t) {
    const process_t* proc = t->process;
    return proc->exiting || (proc->exec_owner && proc->exec_owner != t);
}

void process_begin_exit(process_t* proc, int status) {
    unsigned long irq = group_lock(proc);
    if (!proc->exiting) {
        proc->exiting = true;
        proc->exit_status = status;
    }
    group_unlock(proc, irq);
}

void process_exit_group(int status) {
    process_t* proc = process_get_current();
    if (proc) {
        process_begin_exit(proc, status);
        process_interrupt_threads(proc);
    }
    thread_exit_status(status);
}

int process_kill_siblings(process_t* proc, thread_t* self) {
    unsigned long irq = group_lock(proc);
    bool taken = proc->exiting || proc->exec_owner;
    if (!taken) proc->exec_owner = self;
    group_unlock(proc, irq);
    if (taken) return -1;

    process_interrupt_threads(proc);

    for (;;) {
        uint64_t seq = wait_queue_snapshot(&proc->thread_exit_wq);
        if (__atomic_load_n(&proc->live_threads, __ATOMIC_ACQUIRE) <= 1) break;
        scheduler_wait(&proc->thread_exit_wq, seq);
    }

    proc->main_thread = self;
    proc->exec_owner = NULL;
    return 0;
}

void thread_clear_child_tid(thread_t* t) {
    uint64_t addr = t->clear_child_tid;
    if (!addr) return;
    t->clear_child_tid = 0;

    uint32_t zero = 0;
    if (copy_to_user(t->process, (void*)addr, &zero, sizeof(zero)) == 0)
        unix_futex_wake(t->process, addr, 1, FUTEX_BITSET_ANY);
}
