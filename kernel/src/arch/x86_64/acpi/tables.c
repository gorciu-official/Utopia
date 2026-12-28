#include <drivers/arch-specific/acpi.h>
#include <lib/screen.h>
#include <uacpi/acpi.h>
#include <uacpi/tables.h>
#include <uacpi/uacpi.h>

#define EARLY_TABLE_BUFFER_SIZE 4096

static uint8_t early_table_buffer[EARLY_TABLE_BUFFER_SIZE] __attribute__((aligned(16)));

typedef struct {
    uint8_t* apic_ids;
    int max_cpus;
    int count;
} cpu_list_t;

static uacpi_iteration_decision collect_cpu(uacpi_handle user, struct acpi_entry_hdr* entry) {
    cpu_list_t* cpus = user;

    if (entry->type != ACPI_MADT_ENTRY_TYPE_LAPIC)
        return UACPI_ITERATION_DECISION_CONTINUE;

    struct acpi_madt_lapic* lapic = (struct acpi_madt_lapic*)entry;

    if ((lapic->flags & ACPI_PIC_ENABLED) && cpus->count < cpus->max_cpus)
        cpus->apic_ids[cpus->count++] = lapic->id;

    return UACPI_ITERATION_DECISION_CONTINUE;
}

int acpi_get_cpus(uint8_t* apic_ids, int max_cpus) {
    uacpi_table madt;

    if (uacpi_table_find_by_signature(ACPI_MADT_SIGNATURE, &madt) != UACPI_STATUS_OK)
        return -1;

    cpu_list_t cpus = { .apic_ids = apic_ids, .max_cpus = max_cpus, .count = 0 };
    uacpi_status status = uacpi_for_each_subtable(madt.hdr, sizeof(struct acpi_madt), collect_cpu, &cpus);
    uacpi_table_unref(&madt);

    if (status != UACPI_STATUS_OK)
        return -1;

    printk(KMT_LOG, "ACPI", "Found %d available CPUs.", cpus.count);
    return cpus.count;
}

void acpi_init(void) {
    printk(KMT_LOG, "ACPI", "Initializing ACPI");

    uacpi_status status = uacpi_setup_early_table_access(early_table_buffer, sizeof(early_table_buffer));

    if (status != UACPI_STATUS_OK)
        printk(KMT_ERROR, "ACPI", "Table access failed: %s", uacpi_status_to_string(status));
}
