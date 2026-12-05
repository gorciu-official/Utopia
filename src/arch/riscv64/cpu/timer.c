#include <types.h>
#include <arch/common.h>
#include <drivers/clock.h>
#include <lib/extensions.h>
#include <lib/screen.h>
#include <exec/scheduler.h>
#include <arch/common.h>

#include "sbi.h"

#define NS_PER_SEC        1000000000ULL
#define TIMER_INTERVAL_NS 10000000ULL

static uint64_t timer_hz          = 10000000ULL;
static uint64_t timer_boot_val    = 0;

static inline uint64_t rdtime(void) {
    uint64_t t;
    asm volatile ("rdtime %0" : "=r"(t));
    return t;
}

static inline void enable_timer_source(void) {
    asm volatile ("csrs sie, %0" :: "r"(1ULL << 5));
}

static inline void enable_global_interrupts(void) {
    asm volatile ("csrs sstatus, %0" :: "r"(1ULL << 1));
}

static inline uint64_t ns_to_timer_ticks(uint64_t ns) {
    return ns * timer_hz / NS_PER_SEC;
}

static uint64_t timer_get_ns_time(void) {
    uint64_t ticks = rdtime() - timer_boot_val;
    return (ticks / timer_hz) * NS_PER_SEC + (ticks % timer_hz) * NS_PER_SEC / timer_hz;
}

void timer_schedule_next(registers_t** regs) {
    sbicall(
        SBI_EID_SET_TIMER, 0,
        rdtime() + ns_to_timer_ticks(TIMER_INTERVAL_NS)
    );
    if (regs != NULL)
        *regs = scheduler_schedule(*regs);
}

static bool timer_is_supported(void) {
    return true;
}

static bool timer_initialize(void) {
    timer_boot_val = rdtime();

    return true;
}

static void timer_initialize_cpu(void) {
    enable_timer_source();
    timer_schedule_next(NULL);
    enable_global_interrupts();
}

static clock_device_t sbi_timer_clock_device = {
    .name = "SBI timer",
    .type = CLOCK_SOURCE_EVENT,
    .initialize = timer_initialize,
    .initialize_cpu = timer_initialize_cpu,
    .is_supported = timer_is_supported,
    .get_ns_time = timer_get_ns_time,
};

clock_device_t* arch_clock_devices_list[] = { &sbi_timer_clock_device };
size_t arch_clock_devices_count = countof(arch_clock_devices_list);
