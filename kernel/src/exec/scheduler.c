#include <constants.h>
#include <arch/memory.h>
#include <arch/common.h>
#include <exec/scheduler.h>
#include <exec/process.h>
#include <exec/unix/signal.h>
#include <exec/unix/itimer.h>
#include <exec/unix/futex.h>
#include <mm/vmm.h>
#include <mm/pmm.h>
#include <lib/screen.h>
#include <lib/string.h>
#include <lib/spinlock.h>
#include <drivers/clock.h>
#include <kernel/panic.h>
#if ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
#include <arch/aarch64/context.h>
#endif

static spinlock_t scheduler_lock;
static wait_queue_t sleep_wq = WAIT_QUEUE_INIT;
static uint64_t next_sleep_deadline_ns = ~0ULL;

static thread_t* current_threads[CPU_ARCH_MAX_CPUS];
static thread_t* idle_threads[CPU_ARCH_MAX_CPUS];
static uintptr_t boot_cr3[CPU_ARCH_MAX_CPUS];
static uintptr_t active_cr3[CPU_ARCH_MAX_CPUS];

static thread_t* ready_queue_head = NULL;
static thread_t* ready_queue_tail = NULL;
static thread_t* zombie_list = NULL;
static thread_t* pending_zombie[CPU_ARCH_MAX_CPUS];
static thread_t* pending_park[CPU_ARCH_MAX_CPUS];
static uint32_t  next_thread_id = 0;

bool context_switch_lock = false;

static inline unsigned long sched_lock(void) {
    unsigned long flags = arch_save_interrupts();
    spinlock_acquire(&scheduler_lock);
    return flags;
}

static inline uintptr_t read_page_table_root(void) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    uintptr_t v;
    __asm__ volatile("mov %%cr3, %0" : "=r"(v));
    return v;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    uint64_t satp;
    __asm__ volatile("csrr %0, satp" : "=r"(satp));
    return (uintptr_t)((satp & ((1ULL << 44) - 1)) << 12);
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    uint64_t ttbr1;
    __asm__ volatile("mrs %0, ttbr1_el1" : "=r"(ttbr1));
    return (uintptr_t)(ttbr1 & 0x0000FFFFFFFFF000ULL);
#endif
}

static inline void sched_unlock(unsigned long flags) {
    spinlock_release(&scheduler_lock);
    arch_restore_interrupts(flags);
}

static void enqueue_locked(thread_t* t) {
    t->state = THREAD_STATE_READY;
    t->next = NULL;
    if (ready_queue_tail == NULL) {
        ready_queue_head = t;
        ready_queue_tail = t;
    } else {
        ready_queue_tail->next = t;
        ready_queue_tail = t;
    }
}

static thread_t* dequeue_locked(void) {
    thread_t* t = ready_queue_head;
    if (t != NULL) {
        ready_queue_head = t->next;
        if (ready_queue_head == NULL)
            ready_queue_tail = NULL;
        t->next = NULL;
    }
    return t;
}

static inline uintptr_t kernel_stack_top(thread_t* t) {
    if (!t || !t->stacks.kernel)
        return 0; // 0 = use the per-CPU default stack
    return ((uintptr_t)t->stacks.kernel->base + t->stacks.kernel->size) & ~(uintptr_t)0xF;
}

static thread_stack_t* kernel_stack_alloc(void) {
    thread_stack_t* ks = (thread_stack_t*)malloc(sizeof(thread_stack_t));
    if (!ks) return NULL;

    ks->size = THREAD_KERNEL_STACK_SIZE;
    ks->base = malloc(ks->size);
    if (!ks->base) {
        free(ks);
        return NULL;
    }
    memset(ks->base, 0, ks->size);
    ks->ptr = (void*)((uintptr_t)ks->base + ks->size);
    return ks;
}

static void thread_set_name(thread_t* t, const char* name) {
    size_t i = 0;
    if (name) {
        for (; i < sizeof(t->name) - 1 && name[i]; i++)
            t->name[i] = name[i];
    }
    t->name[i] = '\0';
}

static thread_t* tcb_alloc(const char* name) {
    thread_t* t = (thread_t*)malloc(sizeof(thread_t));
    if (!t) return NULL;
    memset(t, 0, sizeof(thread_t));

    t->regs = (registers_t*)malloc(sizeof(registers_t));
    if (!t->regs) {
        free(t);
        return NULL;
    }
    memset(t->regs, 0, sizeof(registers_t));

    size_t fpu_size = arch_fpu_state_size();
    if (fpu_size) {
        t->fpu_alloc = malloc(fpu_size + ARCH_FPU_STATE_ALIGN);
        if (!t->fpu_alloc) {
            free(t->regs);
            free(t);
            return NULL;
        }
        uintptr_t aligned = ((uintptr_t)t->fpu_alloc + ARCH_FPU_STATE_ALIGN - 1) & ~(uintptr_t)(ARCH_FPU_STATE_ALIGN - 1);
        t->fpu_state = (void*)aligned;
        arch_fpu_init_state(t->fpu_state);
    }

    t->id = __atomic_fetch_add(&next_thread_id, 1, __ATOMIC_RELAXED);
    thread_set_name(t, name);
    t->state = THREAD_STATE_UNINITIALISED;
    t->next = NULL;
    t->process = NULL;
    return t;
}

void scheduler_reap(void) {
    if (!__atomic_load_n(&zombie_list, __ATOMIC_ACQUIRE))
        return;

    unsigned long flags = sched_lock();
    thread_t* list = zombie_list;
    zombie_list = NULL;
    sched_unlock(flags);

    while (list) {
        thread_t* next = list->next;
        if (list->stacks.kernel) {
            free(list->stacks.kernel->base);
            free(list->stacks.kernel);
        }
        if (list->stacks.main) {
            free(list->stacks.main->base);
            free(list->stacks.main);
        }
        if (list->regs)          free(list->regs);
        if (list->fpu_alloc)     free(list->fpu_alloc);
        free(list);
        list = next;
    }
}

static void register_idle_for_this_cpu(thread_t* t) {
    uint32_t cpu_id = current_processor_id();

    t->state = THREAD_STATE_RUNNING;
    boot_cr3[cpu_id]   = read_page_table_root();
    active_cr3[cpu_id] = boot_cr3[cpu_id];

    current_threads[cpu_id] = t;
    idle_threads[cpu_id]    = t;
}

void scheduler_init(void) {
    spinlock_init(&scheduler_lock);

    thread_t* main_thread = tcb_alloc("main");
    if (!main_thread) {
        printk(KMT_LOG, "Scheduler", "Failed to allocate main thread TCB!");
        return;
    }
    register_idle_for_this_cpu(main_thread);
}

void scheduler_ap_init(void) {
    uint32_t cpu_id = current_processor_id();

    char name[5] = { 'a', 'p', '_', (char)('0' + (cpu_id % 10)), '\0' };
    thread_t* ap_thread = tcb_alloc(name);
    if (!ap_thread) {
        printk(KMT_LOG, "Scheduler", "Failed to allocate AP thread TCB for CPU %d!", cpu_id);
        return;
    }
    register_idle_for_this_cpu(ap_thread);
}

void scheduler_enqueue(thread_t* t) {
    unsigned long flags = sched_lock();
    enqueue_locked(t);
    sched_unlock(flags);
}

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
static void thread_build_ring0_iret_tail(registers_t* regs, thread_stack_t* stack) {
    uintptr_t top = (uintptr_t)stack->ptr & ~(uintptr_t)0xF;
    uint64_t* iret_tail = (uint64_t*)(top - 16);
    uint64_t* return_slot = (uint64_t*)(top - 56);

    *return_slot = (uint64_t)thread_exit;
    iret_tail[0] = (uint64_t)return_slot;
    iret_tail[1] = 0x10;
    regs->rsp = (uint64_t)iret_tail;
}

static void thread_set_initial_stack(registers_t* regs, thread_stack_t* stack, int ring) {
    if (ring == 0)
        thread_build_ring0_iret_tail(regs, stack);
    else
        regs->rsp = (uintptr_t)stack->ptr;
}
#endif

thread_t* thread_create(const char* name, void (*entry_point)(void*), uint64_t arg, int ring, thread_stack_t* stack) {
    (void)entry_point; (void)arg;

    scheduler_reap();

    thread_t* t = tcb_alloc(name);
    if (!t) {
        printk(KMT_LOG, "Scheduler", "Failed to allocate TCB for new thread '%s'!", name);
        return NULL;
    }

    if (ring == 3) {
        t->stacks.kernel = kernel_stack_alloc();
        if (!t->stacks.kernel) {
            printk(KMT_LOG, "Scheduler", "Failed to allocate kernel stack for thread '%s'!", name);
            free(t->fpu_alloc);
            free(t->regs);
            free(t);
            return NULL;
        }
    }

    if (ring == 3 && !stack->user_mapped) {
        uintptr_t start = (uintptr_t)stack->base & ~(uintptr_t)0xFFF;
        uintptr_t end   = ((uintptr_t)stack->base + stack->size + 0xFFF) & ~(uintptr_t)0xFFF;
        for (uintptr_t a = start; a < end; a += 4096) {
            set_page_permissions(a, VMF_USER | VMF_WRITE);
        }
    }

    t->stacks.main = stack;

    registers_t* regs = t->regs;
    (void)regs;

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    regs->rip    = (uintptr_t)entry_point;
    regs->cs     = ring == 0 ? 0x08 : (0x28 | 3);
    regs->ss     = ring == 0 ? 0x10 : (0x20 | 3);
    regs->rflags = 0x202;
    thread_set_initial_stack(regs, stack, ring);
    regs->rdi    = arg;
    regs->rax    = arg;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    regs->x[1]  = (uintptr_t)thread_exit; /* ra */
    regs->x[2]  = (uintptr_t)stack->ptr;
    regs->x[10] = arg;
    regs->sepc  = (uintptr_t)entry_point;
    regs->sstatus &= ~(3ULL << 13);
    regs->sstatus |=  (1ULL << 13); // FS=Initial
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    regs->x[0]     = arg;
    regs->x[30]    = (uintptr_t)thread_exit;
    regs->sp       = (uintptr_t)stack->ptr & ~(uintptr_t)0xF;
    regs->elr_el1  = (uintptr_t)entry_point;
    regs->spsr_el1 = ring == 0 ? AARCH64_SPSR_EL1H : AARCH64_SPSR_EL0T;
#endif

    return t;
}

thread_t* thread_clone_user(const thread_t* parent, const registers_t* frame, thread_stack_t* user_stack, uint64_t fs_base) {
    scheduler_reap();

    thread_t* t = tcb_alloc(parent->name);
    if (!t) return NULL;

    t->stacks.kernel = kernel_stack_alloc();
    if (!t->stacks.kernel) {
        free(t->fpu_alloc);
        free(t->regs);
        free(t);
        return NULL;
    }

    t->stacks.main = user_stack;
    t->ring = 3;
    t->fs_base = fs_base;
    if (t->fpu_state) arch_fpu_save(t->fpu_state);

    registers_t* regs = t->regs;
    memcpy(regs, frame, sizeof(registers_t));

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    regs->rax      = 0;
    regs->int_no   = 0;
    regs->err_code = 0;
    regs->cs       = 0x28 | 3;
    regs->ss       = 0x20 | 3;
    regs->rflags  |= 0x202;
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    regs->x[10]    = 0;
    regs->sepc    += 4;
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    regs->x[0]     = 0;
#endif

    return t;
}

static void sleep_deadline_arm(uint64_t deadline_ns) {
    uint64_t current = __atomic_load_n(&next_sleep_deadline_ns, __ATOMIC_ACQUIRE);

    while (deadline_ns < current) {
        if (__atomic_compare_exchange_n(&next_sleep_deadline_ns, &current, deadline_ns,
                                        false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE))
            return;
    }
}

static void wake_expired_sleepers(void) {
    if (clock_get_ns_time() < __atomic_load_n(&next_sleep_deadline_ns, __ATOMIC_ACQUIRE))
        return;

    __atomic_store_n(&next_sleep_deadline_ns, ~0ULL, __ATOMIC_SEQ_CST);
    scheduler_wake_all(&sleep_wq);
}

registers_t* scheduler_schedule(registers_t* regs) {
    if (context_switch_lock)
        return regs;

    uint32_t cpu_id = current_processor_id();
    thread_t* curr = current_threads[cpu_id];
    if (!curr || !regs)
        return regs;

    wake_expired_sleepers();

    unix_itimer_tick();
    unix_futex_tick();

    #if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    bool interrupted_kernel = (regs->cs & 3) == 0;
    #elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    bool interrupted_kernel = (regs->sstatus & (1UL << 8)) != 0; /* SPP */
    #elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    bool interrupted_kernel = ((regs->spsr_el1 >> 2) & 0x3U) != 0U; /* EL > 0 (EL1) */
    #endif

    if (interrupted_kernel && curr->process != NULL && curr->state != THREAD_STATE_BLOCKED)
        return regs;

    if (!interrupted_kernel && curr->process)
        unix_signal_deliver_interrupt(regs);

    if (curr->regs) {
        memcpy(curr->regs, regs, sizeof(registers_t));
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
        if (interrupted_kernel) {
            curr->regs->rsp = (uint64_t)&regs->rsp;
            curr->regs->ss  = 0x10;
        }
#endif
    }

    if (curr->process && curr->fpu_state)
        arch_fpu_save(curr->fpu_state);

    unsigned long flags = sched_lock();

    if (pending_park[cpu_id]) {
        thread_t* t = pending_park[cpu_id];
        pending_park[cpu_id] = NULL;
        wait_queue_t* wq = t->waiting_on;
        if (!wq || wq->seq != t->wait_seq) {
            t->waiting_on = NULL;
            enqueue_locked(t);
        } else {
            t->next  = wq->head;
            wq->head = t;
        }
    }

    if (pending_zombie[cpu_id]) {
        pending_zombie[cpu_id]->next = zombie_list;
        zombie_list = pending_zombie[cpu_id];
        pending_zombie[cpu_id] = NULL;
    }

    thread_t* idle = idle_threads[cpu_id];

    if (curr->state == THREAD_STATE_RUNNING && curr != idle)
        enqueue_locked(curr);

    thread_t* next = dequeue_locked();
    if (!next)
        next = idle ? idle : curr;

    if (next == curr) {
        curr->waiting_on = NULL;
        curr->state = THREAD_STATE_RUNNING;
        sched_unlock(flags);
        return regs;
    }

    if (curr->state == THREAD_STATE_BLOCKED)
        pending_park[cpu_id] = curr;

    if (curr->state == THREAD_STATE_TERMINATED && curr != idle) {
        pending_zombie[cpu_id] = curr;
    }

    next->state = THREAD_STATE_RUNNING;
    current_threads[cpu_id] = next;

    if (curr->process) curr->fs_base = arch_read_thread_pointer();
    if (next->process) arch_write_thread_pointer(next->fs_base);

    arch_set_kernel_stack(cpu_id, kernel_stack_top(next));

    uintptr_t cr3 = 0;
    bool force = false;
    if (next->process && next->process->page_table) {
        cr3   = hhdm_virt_to_phys(next->process->page_table);
        force = true;
    } else {
        cr3 = boot_cr3[cpu_id];
    }

    sched_unlock(flags);

    if (cr3 && (force || cr3 != active_cr3[cpu_id])) {
        arch_set_page_table_root(cr3);
        active_cr3[cpu_id] = cr3;
    }

    if (next->process && next->fpu_state)
        arch_fpu_restore(next->fpu_state);

    return next->regs;
}

void thread_exit(void) {
    thread_exit_status(0);
}

void thread_exit_status(int status) {
    unsigned long flags = arch_save_interrupts();
    (void)flags;

    uint32_t cpu_id = current_processor_id();
    thread_t* curr = current_threads[cpu_id];

    if (!curr || curr == idle_threads[cpu_id]) {
        arch_restore_interrupts(flags);
        return;
    }

    if (curr->process != NULL) {
        thread_clear_child_tid(curr);

        if (boot_cr3[cpu_id]) {
            arch_set_page_table_root(boot_cr3[cpu_id]);
            active_cr3[cpu_id] = boot_cr3[cpu_id];
        }

        process_t* proc = curr->process;
        if (process_detach_thread(proc, curr)) {
            if (proc->pid == 1)
                panic("Init process has exited or has been killed", NULL);
            if (!proc->exiting) proc->exit_status = status;
            process_terminate(proc);
        }
        curr->process = NULL;
    }

    curr->state = THREAD_STATE_TERMINATED;

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64 || ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    arch_invi(0x41);
#elif ARCHITECTURE == ARCHITECTURE_CODE_RISCV64
    __asm__ volatile("csrsi sstatus, %0" :: "i"(RISCV64_SSTATUS_SIE) : "memory");
#endif

    arch_restore_interrupts(flags);
    for (;;)
        arch_wfi();
}

uint64_t wait_queue_snapshot(wait_queue_t* wq) {
    return __atomic_load_n(&wq->seq, __ATOMIC_ACQUIRE);
}

#if ARCHITECTURE != ARCHITECTURE_CODE_RISCV64
static inline void wait_for_one_interrupt(void) {
#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64
    __asm__ volatile("sti; hlt; cli" ::: "memory");
#elif ARCHITECTURE == ARCHITECTURE_CODE_AARCH64
    __asm__ volatile("msr daifclr, #2; wfi; msr daifset, #2" ::: "memory");
#endif
}
#endif

void scheduler_wait(wait_queue_t* wq, uint64_t seq) {
#if ARCHITECTURE != ARCHITECTURE_CODE_RISCV64
    unsigned long flags = arch_save_interrupts();

    if (__atomic_load_n(&wq->seq, __ATOMIC_ACQUIRE) != seq) {
        arch_restore_interrupts(flags);
        return;
    }

    uint32_t cpu_id = current_processor_id();
    thread_t* curr = current_threads[cpu_id];

    if (!curr || curr == idle_threads[cpu_id]) {
        wait_for_one_interrupt();
        arch_restore_interrupts(flags);
        return;
    }

    curr->waiting_on = wq;
    curr->wait_seq   = seq;
    curr->state      = THREAD_STATE_BLOCKED;

    arch_invi(0x41);

    if (curr->state == THREAD_STATE_BLOCKED) {
        curr->waiting_on = NULL;
        curr->state = THREAD_STATE_RUNNING;
    }
    arch_restore_interrupts(flags);
#else
    (void)wq; (void)seq;
    __asm__ volatile("csrsi sstatus, 2" ::: "memory");
    arch_wfi();
    __asm__ volatile("csrci sstatus, 2" ::: "memory");
#endif
}

void scheduler_wake_all(wait_queue_t* wq) {
    unsigned long flags = sched_lock();

    wq->seq++;
    thread_t* t = wq->head;
    wq->head = NULL;
    while (t) {
        thread_t* next = t->next;
        t->waiting_on = NULL;
        enqueue_locked(t);
        t = next;
    }

    sched_unlock(flags);
}

bool scheduler_wait_interruptible(wait_queue_t* wq, uint64_t seq) {
    if (unix_signal_pending_current())
        return false;

    scheduler_wait(wq, seq);
    return !unix_signal_pending_current();
}

void scheduler_interrupt(thread_t* t) {
    if (!t)
        return;

    wait_queue_t* wq = __atomic_load_n(&t->waiting_on, __ATOMIC_ACQUIRE);
    if (wq)
        scheduler_wake_all(wq);
}

bool scheduler_sleep_until(uint64_t deadline_ns) {
    for (;;) {
        uint64_t seq = wait_queue_snapshot(&sleep_wq);
        if (clock_get_ns_time() >= deadline_ns)
            return true;
        sleep_deadline_arm(deadline_ns);
        if (!scheduler_wait_interruptible(&sleep_wq, seq))
            return false;
    }
}

thread_t* scheduler_get_current_thread(void) {
    return current_threads[current_processor_id()];
}
