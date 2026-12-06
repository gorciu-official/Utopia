#include <types.h>
#include <drivers/clock.h>
#include <lib/bug.h>
#include <lib/extensions.h>
#include <lib/screen.h>

static clock_device_t* volatile main_clock_source = NULL;

static bool is_source(const clock_device_t* device) {
    return device->type != CLOCK_EVENT;
}

static bool is_event(const clock_device_t* device) {
    return device->type != CLOCK_SOURCE;
}

uint64_t clock_get_ns_time(void) {
    clock_device_t* source = main_clock_source;

    return source ? source->get_ns_time() : 0;
}

bool clock_busy_wait_ns(uint64_t ns) {
    if (!main_clock_source)
        return false;

    uint64_t start = clock_get_ns_time();

    while (clock_get_ns_time() - start < ns)
        continue;

    return true;
}

static void validate_device(const clock_device_t* device) {
    if unlikely (!device)
        BUG("Shit! Clock device array references NULL! This is a bug in arch-specific clock device definitions");

    if unlikely (!device->name || !device->initialize || !device->is_supported)
        BUG("Clock device is missing a name, initialize or is_supported. This is a bug in arch-specific clock device definitions");

    if unlikely (is_source(device) && !device->get_ns_time)
        BUG("Clock device %s is a clock source but has no get_ns_time", device->name);
}

static bool initialize_device(clock_device_t* device);

static bool initialize_dependencies(const clock_device_t* device) {
    if (device->depends_on_either_len == 0)
        return true;

    for (size_t i = 0; i < device->depends_on_either_len; i++) {
        if (initialize_device(device->depends_on_either[i]))
            return true;
    }

    return false;
}

static bool initialize_device(clock_device_t* device) {
    if (device->initialized)
        return true;

    if (!device->is_supported() || !initialize_dependencies(device))
        return false;

    if (!device->initialize()) {
        printk(KMT_WARNING, "Clock", "Failed to initialize '%s'", device->name);
        return false;
    }

    device->initialized = true;
    printk(
        KMT_DEBUG, "Clock", "Initialized clock %s driver '%s'",
        device->type == CLOCK_SOURCE
        ? "source"
        : device->type == CLOCK_EVENT
        ? "event"
        : "source & clock event",
        device->name
    );

    if (is_source(device) && !main_clock_source) {
        device->main_clock_source = true;
        main_clock_source = device;
    }

    return true;
}

static bool has_initialized_event_device_before(size_t index) {
    for (size_t i = 0; i < index; i++) {
        clock_device_t* device = arch_clock_devices_list[i];

        if (device->initialized && is_event(device))
            return true;
    }

    return false;
}

static void deinitialize_superseded_devices(void) {
    for (size_t i = 0; i < arch_clock_devices_count; i++) {
        clock_device_t* device = arch_clock_devices_list[i];

        if (!device->initialized || !device->deinitialize || device->main_clock_source)
            continue;

        if (!has_initialized_event_device_before(i))
            continue;

        if (device->deinitialize()) {
            device->initialized = false;
            printk(KMT_DEBUG, "Clock", "'%s' is now useless, so we deinitialized it", device->name);
        }
    }
}

void clock_init_cpu(void) {
    for (size_t i = 0; i < arch_clock_devices_count; i++) {
        clock_device_t* device = arch_clock_devices_list[i];

        if (device->initialized && device->initialize_cpu)
            device->initialize_cpu();
    }
}

void clock_init(void) {
    for (size_t i = 0; i < arch_clock_devices_count; i++)
        validate_device(arch_clock_devices_list[i]);

    for (size_t i = 0; i < arch_clock_devices_count; i++)
        initialize_device(arch_clock_devices_list[i]);

    deinitialize_superseded_devices();

    if (main_clock_source)
        printk(KMT_LOG, "Clock", "Main clock source is '%s'", main_clock_source->name);
    else
        printk(KMT_WARNING, "Clock", "No clock source available, time will not advance");

    clock_init_cpu();
}
