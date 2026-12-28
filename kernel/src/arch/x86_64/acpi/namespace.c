#include <config.h>
#include <drivers/arch-specific/acpi.h>
#include <lib/screen.h>
#include <uacpi/event.h>
#include <uacpi/uacpi.h>

#ifdef CONFIG_ACPI_AML
static bool acpi_step(const char* name, uacpi_status status) {
    if (status == UACPI_STATUS_OK)
        return true;

    printk(KMT_ERROR, "ACPI", "%s failed: %s", name, uacpi_status_to_string(status));
    return false;
}
#endif

void acpi_init_namespace(void) {
#ifdef CONFIG_ACPI_AML
    if (!acpi_start_worker()) {
        printk(KMT_ERROR, "ACPI", "Could not start the worker thread");
        return;
    }

    if (!acpi_step("Initialization", uacpi_initialize(0))
        || !acpi_step("Namespace load", uacpi_namespace_load())
        || !acpi_step("Namespace initialization", uacpi_namespace_initialize())
        || !acpi_step("GPE initialization", uacpi_finalize_gpe_initialization()))
        return;

    acpi_init_power_off();
    printk(KMT_LOG, "ACPI", "ACPI has been initialized successfully.");
#else
    printk(KMT_LOG, "ACPI", "No kernel support for parsing AML, skipping.");
#endif
}
