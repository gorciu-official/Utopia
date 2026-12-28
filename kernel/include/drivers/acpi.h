#pragma once

#include <types.h>

extern void acpi_init(void);
extern void acpi_init_namespace(void);
extern bool acpi_start_worker(void);
extern void acpi_wait_for_irqs(void);
extern void acpi_init_power_off(void);
extern int acpi_power_off(void);
extern void acpi_reboot(void);
