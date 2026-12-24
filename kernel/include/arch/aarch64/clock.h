#pragma once

#include <drivers/clock.h>

extern clock_device_t generic_timer_clock_device;

void generic_timer_rearm(void);
