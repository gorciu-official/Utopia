#include <firmware/acpi.h>
#include <lib/screen.h>
#include <uacpi/tables.h>
#include <uacpi/uacpi.h>

#define EARLY_TABLE_BUFFER_SIZE 4096

static uint8_t early_table_buffer[EARLY_TABLE_BUFFER_SIZE] __attribute__((aligned(16)));

void acpi_init(void) {
    printk(KMT_LOG, "ACPI", "Initializing ACPI");

    uacpi_status status = uacpi_setup_early_table_access(early_table_buffer, sizeof(early_table_buffer));

    if (status != UACPI_STATUS_OK)
        printk(KMT_ERROR, "ACPI", "Table access failed: %s", uacpi_status_to_string(status));
}
