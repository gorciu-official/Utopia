#include <firmware/acpi.h>
#include <arch/common.h>
#include <exec/scheduler.h>
#include <lib/screen.h>
#include <uacpi/kernel_api.h>
#include <uacpi/sleep.h>
#include <uacpi/uacpi.h>

static uacpi_handle power_off_work = NULL;
static wait_queue_t power_off_failed = WAIT_QUEUE_INIT;
static bool power_off_pending = false;

static uacpi_status enter_soft_off(void) {
    uacpi_status status = uacpi_prepare_for_sleep_state(UACPI_SLEEP_STATE_S5);

    if (status != UACPI_STATUS_OK)
        return status;

    uint64_t flags = arch_save_interrupts();
    status = uacpi_enter_sleep_state(UACPI_SLEEP_STATE_S5);
    arch_restore_interrupts(flags);
    return status;
}

static void run_power_off(uacpi_handle context) {
    (void)context;

    uacpi_status status = enter_soft_off();
    printk(KMT_ERROR, "ACPI", "Power off failed: %s", uacpi_status_to_string(status));

    __atomic_store_n(&power_off_pending, false, __ATOMIC_RELEASE);
    scheduler_wake_all(&power_off_failed);
}

void acpi_init_power_off(void) {
    power_off_work = uacpi_kernel_create_work_item();
}

int acpi_power_off(void) {
    if (!power_off_work)
        return -1;

    uint64_t seen = wait_queue_snapshot(&power_off_failed);

    if (!__atomic_exchange_n(&power_off_pending, true, __ATOMIC_ACQ_REL))
        uacpi_kernel_schedule_work(UACPI_WORK_NOTIFICATION, power_off_work, run_power_off, NULL);

    while (wait_queue_snapshot(&power_off_failed) == seen)
        scheduler_wait(&power_off_failed, seen);

    return -1;
}

void acpi_reboot(void) {
    uacpi_status status = uacpi_reboot();
    printk(KMT_WARNING, "ACPI", "Reboot failed: %s", uacpi_status_to_string(status));
}
