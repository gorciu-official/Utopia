#pragma once

#include <types.h>
#include <constants.h>

extern void acpi_init(void);
extern void acpi_init_namespace(void);
extern int acpi_get_cpus(uint8_t* apic_ids, int max_cpus);
extern void acpi_irq_dispatch(uint32_t irq);
extern bool acpi_start_worker(void);
extern void acpi_init_power_off(void);
extern int acpi_power_off(void);
