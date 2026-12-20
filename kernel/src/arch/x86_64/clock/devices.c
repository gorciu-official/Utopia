#include <types.h>
#include <drivers/clock.h>
#include <arch/x86_64/clock.h>
#include <lib/extensions.h>

clock_device_t* arch_clock_devices_list[] = {
    &lapic_clock_device,
    &tsc_clock_device,
    &pit_clock_device
};

size_t arch_clock_devices_count = countof(arch_clock_devices_list);
