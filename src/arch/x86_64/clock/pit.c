#include <types.h>
#include <drivers/clock.h>
#include <arch/x86_64/clock.h>
#include <arch/x86_64/pmio.h>
#include <lib/screen.h>

#define PIT_BASE_HZ       1193182
#define PIT_TICK_HZ       100
#define PIT_MAX_COUNTDOWN_MS 50

#define PIT_CHANNEL0      0x40
#define PIT_CHANNEL2      0x42
#define PIT_COMMAND       0x43
#define PIT_GATE_PORT     0x61
#define PIT_GATE_ENABLE   0x01
#define PIT_GATE_OUT2     0x20

#define PIC1_DATA         0x21

static volatile uint64_t pit_ticks = 0;

void pit_start_countdown_ms(uint32_t ms) {
    if (ms > PIT_MAX_COUNTDOWN_MS)
        ms = PIT_MAX_COUNTDOWN_MS;

    uint32_t count = (uint32_t)((uint64_t)PIT_BASE_HZ * ms / 1000);

    arch_outb(PIT_GATE_PORT, (arch_inb(PIT_GATE_PORT) & 0xFC) | PIT_GATE_ENABLE);
    arch_outb(PIT_COMMAND, 0xB0);
    arch_outb(PIT_CHANNEL2, (uint8_t)(count & 0xFF));
    arch_outb(PIT_CHANNEL2, (uint8_t)((count >> 8) & 0xFF));
}

bool pit_countdown_finished(void) {
    return arch_inb(PIT_GATE_PORT) & PIT_GATE_OUT2;
}

void pit_busy_wait_ms(uint32_t ms) {
    pit_start_countdown_ms(ms);

    while (!pit_countdown_finished())
        asm volatile("pause");
}

static bool pit_is_supported(void) {
    return true;
}

static bool pit_initialize(void) {
    uint32_t divisor = PIT_BASE_HZ / PIT_TICK_HZ;

    arch_outb(PIT_COMMAND, 0x36);
    arch_outb(PIT_CHANNEL0, (uint8_t)(divisor & 0xFF));
    arch_outb(PIT_CHANNEL0, (uint8_t)((divisor >> 8) & 0xFF));

    return true;
}

static bool pit_deinitialize(void) {
    arch_outb(PIC1_DATA, arch_inb(PIC1_DATA) | 1);
    arch_outb(PIT_COMMAND, 0x30);

    return true;
}

void pit_increase_ticks(void) {
    pit_ticks++;
}

uint64_t pit_get_ns_time(void) {
    uint64_t ticks = pit_ticks;

    return (ticks * 1000000000ULL) / PIT_TICK_HZ;
}

clock_device_t pit_clock_device = {
    .name = "PIT",
    .type = CLOCK_SOURCE_EVENT,
    .initialize = pit_initialize,
    .deinitialize = pit_deinitialize,
    .is_supported = pit_is_supported,
    .get_ns_time = pit_get_ns_time
};
