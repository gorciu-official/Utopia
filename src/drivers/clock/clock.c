#include <types.h>
#include <drivers/clock.h>
#include <constants.h>
#include <lib/bug.h>
#include <lib/extensions.h>

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64

clock_device_t* arch_clock_devices_list[] = { NULL };
size_t arch_clock_devices_count = countof(arch_clock_devices_list);

#endif

uint64_t clock_get_ns_time() {
    return 1000000000;
}

static clock_device_t* find_available(
    clock_device_t* devices[], size_t devices_len, clock_device_type_t type
) {
    if unlikely (type == CLOCK_SOURCE_EVENT)
        BUG("Clock: CLOCK_SOURCE_EVENT should not be passed as type to find_available");

    for (size_t i = 0; i < devices_len; i++) {
        clock_device_t* device = devices[i];

        if unlikely (!device)
            BUG("Shit! Clock device array references NULL! This is a bug in arch-specific clock device definitions");

        bool right_type = device->type == CLOCK_SOURCE_EVENT || device->type == type;

        if (right_type && device->is_supported())
            return device;
    }

    return NULL;
}

void clock_init() {
    find_available(arch_clock_devices_list, arch_clock_devices_count, CLOCK_SOURCE);
}
