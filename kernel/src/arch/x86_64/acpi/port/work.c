#include <arch/common.h>
#include <drivers/arch-specific/acpi.h>
#include <exec/scheduler.h>
#include <lib/spinlock.h>
#include <mm/pmm.h>
#include <uacpi/kernel_api.h>

#include "work.h"

typedef struct work_item {
    uacpi_work_handler handler;
    uacpi_handle context;
    struct work_item* next;
} work_item_t;

static work_item_t* queue_head = NULL;
static work_item_t* queue_tail = NULL;
static spinlock_t queue_lock = {0};
static uint32_t pending_work = 0;
static wait_queue_t work_available = WAIT_QUEUE_INIT;

uacpi_handle uacpi_kernel_create_work_item(void) {
    return calloc(1, sizeof(work_item_t));
}

void uacpi_kernel_free_work_item(uacpi_handle handle) {
    free(handle);
}

void uacpi_kernel_schedule_work(
    uacpi_work_type type, uacpi_handle work_item, uacpi_work_handler handler, uacpi_handle context
) {
    (void)type;

    work_item_t* item = work_item;
    item->handler = handler;
    item->context = context;
    item->next = NULL;

    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&queue_lock);

    if (queue_tail)
        queue_tail->next = item;
    else
        queue_head = item;

    queue_tail = item;
    __atomic_fetch_add(&pending_work, 1, __ATOMIC_RELEASE);

    spinlock_release(&queue_lock);
    arch_restore_interrupts(flags);

    scheduler_wake_all(&work_available);
}

static work_item_t* dequeue_work(void) {
    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&queue_lock);

    work_item_t* item = queue_head;

    if (item) {
        queue_head = item->next;

        if (!queue_head)
            queue_tail = NULL;
    }

    spinlock_release(&queue_lock);
    arch_restore_interrupts(flags);
    return item;
}

static void run_queued_work(void) {
    work_item_t* item;

    while ((item = dequeue_work())) {
        uacpi_work_handler handler = item->handler;
        uacpi_handle context = item->context;

        handler(context);
        __atomic_fetch_sub(&pending_work, 1, __ATOMIC_RELEASE);
    }
}

static void worker_main(void* argument) {
    (void)argument;

    for (;;) {
        uint64_t seen = wait_queue_snapshot(&work_available);
        run_queued_work();
        scheduler_wait(&work_available, seen);
    }
}

static thread_stack_t* worker_stack_alloc(void) {
    thread_stack_t* stack = calloc(1, sizeof(*stack));

    if (!stack)
        return NULL;

    stack->size = THREAD_KERNEL_STACK_SIZE;
    stack->base = calloc(1, stack->size);

    if (!stack->base) {
        free(stack);
        return NULL;
    }

    stack->ptr = (uint8_t*)stack->base + stack->size;
    return stack;
}

bool acpi_start_worker(void) {
    thread_stack_t* stack = worker_stack_alloc();

    if (!stack)
        return false;

    thread_t* worker = thread_create("acpi_work", worker_main, 0, 0, stack);

    if (!worker) {
        free(stack->base);
        free(stack);
        return false;
    }

    scheduler_enqueue(worker);
    return true;
}

uacpi_status uacpi_kernel_wait_for_work_completion(void) {
    acpi_wait_for_irqs();

    while (__atomic_load_n(&pending_work, __ATOMIC_ACQUIRE))
        __builtin_ia32_pause();

    return UACPI_STATUS_OK;
}
