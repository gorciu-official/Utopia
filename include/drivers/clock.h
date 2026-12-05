#pragma once

#include <types.h>

typedef enum {
    CLOCK_SOURCE, CLOCK_EVENT, CLOCK_SOURCE_EVENT
} clock_device_type_t;

typedef struct clock_device {
    const char* name;
    clock_device_type_t type;

    // whether initialized. useful in common clock init routines
    bool initialized;

    // used mostly by clock_get_ns_time
    bool main_clock_source;

    // a pointer to a list of pointers to other clock devices. at least one
    // of them must work before this one, as its needed for calibration
    struct clock_device** depends_on_either;
    size_t depends_on_either_len;

    // initializes a clock device (BSP)
    bool (*initialize)(void);

    // some clock sources (like PIT) are no longer needed when a better clock
    // source exists and it got initialized
    bool (*deinitialize)(void);

    // initializes a clock device (AP)
    void (*initialize_cpu)(void);

    // this function returns true if available on a system
    bool (*is_supported)(void);

    // time since the clock started. required for CLOCK_SOURCE and
    // CLOCK_SOURCE_EVENT devices
    uint64_t (*get_ns_time)(void);
} clock_device_t;

extern uint64_t clock_get_ns_time(void);
extern bool clock_busy_wait_ns(uint64_t ns);
extern void clock_init(void);
extern void clock_init_cpu(void);

extern clock_device_t* arch_clock_devices_list[];
extern size_t arch_clock_devices_count;
