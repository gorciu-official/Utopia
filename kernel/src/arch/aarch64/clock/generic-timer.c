#include <types.h>
#include <drivers/clock.h>
#include <arch/aarch64/clock.h>
#include <lib/screen.h>

#include "../cpu/gic.h"

#define NS_PER_SEC      1000000000ULL
#define TIMER_HZ        1000
#define CNTV_CTL_ENABLE 1ULL

static uint64_t timer_frequency = 0;
static uint64_t timer_boot_value = 0;

static inline uint64_t read_frequency(void) {
    uint64_t hz;

    asm volatile("mrs %0, cntfrq_el0" : "=r"(hz));

    return hz;
}

static inline uint64_t read_counter(void) {
    uint64_t ticks;

    asm volatile(
        "isb\n"
        "mrs %0, cntvct_el0"
        : "=r"(ticks) :: "memory"
    );

    return ticks;
}

static uint64_t ticks_to_ns(uint64_t ticks, uint64_t hz) {
    uint64_t sec = ticks / hz;
    uint64_t rem = ticks % hz;

    // my peak take on this anti-overflow thing is in src/arch/x86_64/clock/invariant-tsc.c
    return sec * NS_PER_SEC + rem * NS_PER_SEC / hz;
}

static bool generic_timer_is_supported(void) {
    return read_frequency() != 0;
}

static bool generic_timer_initialize(void) {
    timer_frequency = read_frequency();

    if (!timer_frequency)
        return false;

    timer_boot_value = read_counter();

    printk(KMT_DEBUG, "Clock", "AArch64 generic timer: counter runs at %p Hz", timer_frequency);

    return true;
}

void generic_timer_rearm(void) {
    asm volatile("msr cntv_tval_el0, %0" :: "r"(timer_frequency / TIMER_HZ));
}

static void generic_timer_initialize_cpu(void) {
    gic_enable_irq(GIC_VIRTUAL_TIMER_IRQ);
    generic_timer_rearm();
    asm volatile("msr cntv_ctl_el0, %0\nisb" :: "r"(CNTV_CTL_ENABLE));
}

static uint64_t generic_timer_get_ns_time(void) {
    return ticks_to_ns(read_counter() - timer_boot_value, timer_frequency);
}

clock_device_t generic_timer_clock_device = {
    .name = "AArch64 generic timer",
    .type = CLOCK_SOURCE_EVENT,
    .initialize = generic_timer_initialize,
    .initialize_cpu = generic_timer_initialize_cpu,
    .is_supported = generic_timer_is_supported,
    .get_ns_time = generic_timer_get_ns_time,
};
