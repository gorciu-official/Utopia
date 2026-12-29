#pragma once

#include <types.h>
#include <constants.h>
#include <firmware/acpi.h>

extern int acpi_get_cpus(uint8_t* apic_ids, int max_cpus);
extern void acpi_irq_dispatch(uint32_t irq);
