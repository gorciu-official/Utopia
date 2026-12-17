#include <types.h>
#include <drivers/clock.h>
#include <arch/aarch64/clock.h>
#include <lib/extensions.h>

clock_device_t* arch_clock_devices_list[] = {
    &generic_timer_clock_device
};

size_t arch_clock_devices_count = countof(arch_clock_devices_list);
