#pragma once

#include <types.h>

typedef enum {
    CLOCK_SOURCE, CLOCK_EVENT, CLOCK_SOURCE_EVENT
} clock_device_type_t;

typedef struct clock_device {
    clock_device_type_t type;

    // whether initialized. useful in common clock init routines
    bool initialized;

    // used mostly by clock_get_ns_time
    bool main_clock_source;

    // a pointer to a list of pointers to other clock devices
    // of type CLOCK_SOURCE || CLOCK_SOURCE_EVENT that need to be initialized
    // before initializing this block device
    struct clock_device** depends_on_either;
    size_t depends_on_either_len;

    // initializes a clock device
    bool (*initialize)();

    // some clock sources (like PIT) are no longer needed when a better clock
    // source exists and it got initialized
    bool (*deinitialize)();

    // this function returns true if available on a system
    bool (*is_supported)();
} clock_device_t;

extern uint64_t clock_get_ns_time(void);
extern void clock_init(void);

extern clock_device_t* arch_clock_devices_list[];
extern size_t arch_clock_devices_count;
