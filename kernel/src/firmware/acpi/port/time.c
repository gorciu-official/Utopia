#include <drivers/clock.h>
#include <uacpi/kernel_api.h>

uacpi_u64 uacpi_kernel_get_nanoseconds_since_boot(void) {
    return clock_get_ns_time();
}

void uacpi_kernel_stall(uacpi_u8 microseconds) {
    clock_busy_wait_ns((uint64_t)microseconds * 1000);
}

void uacpi_kernel_sleep(uacpi_u64 milliseconds) {
    clock_busy_wait_ns(milliseconds * 1000000);
}
