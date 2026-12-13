#include <arch/x86_64/registers.h>
#include <types.h>
#include <exec/scheduler.h>
#include <lib/screen.h>
#include <mm/pmm.h>
#include <arch/common.h>
#include <arch/x86_64/common.h>
#include <arch/x86_64/clock.h>
#include <drivers/clock.h>
#include <lib/extensions.h>
#include <mm/vmm.h>

#define LAPIC_BASE       0xFEE00000
#define LAPIC_MMIO_SIZE  0x1000

#define LAPIC_ID         0x020
#define LAPIC_EOI        0x0B0
#define LAPIC_SVR        0x0F0

#define LAPIC_LVT_LINT0  0x350
#define LVT_EXTINT       (7u << 8)
#define LAPIC_LVT_TIMER  0x320
#define LAPIC_TICR       0x380
#define LAPIC_TCCR       0x390
#define LAPIC_DIVIDE     0x3E0

#define TIMER_VECTOR     0x40

#define TIMER_HZ         1000
#define TIMER_DIVIDE     16

#define CALIBRATION_NS   10000000ULL

static volatile uint8_t* lapic_registers;

static uint64_t lapic_ticks_per_second;
static volatile bool lapic_ready = false;

static inline volatile uint32_t* lapic_reg(uint32_t reg) {
    return (volatile uint32_t*)(lapic_registers + reg);
}

static inline void lapic_write(uint32_t reg, uint32_t value) {
    *lapic_reg(reg) = value;
}

static inline uint32_t lapic_read(uint32_t reg) {
    return *lapic_reg(reg);
}

static void lapic_enable(void) {
    uint32_t svr = lapic_read(LAPIC_SVR);
    lapic_write(LAPIC_SVR, (svr & ~0xFFu) | 0xFF | (1 << 8));
    lapic_write(LAPIC_LVT_LINT0, LVT_EXTINT);
}

static uint64_t lapic_calibrate(void) {
    lapic_write(LAPIC_DIVIDE, 0x3);
    lapic_write(LAPIC_LVT_TIMER, 0x10000 | TIMER_VECTOR);
    lapic_write(LAPIC_TICR, 0xFFFFFFFF);

    if (!clock_busy_wait_ns(CALIBRATION_NS))
        pit_busy_wait_ms(CALIBRATION_NS / 1000000);

    uint32_t current = lapic_read(LAPIC_TCCR);
    uint32_t elapsed = 0xFFFFFFFF - current;

    uint64_t ticks_per_second = (uint64_t)elapsed * (1000000000ULL / CALIBRATION_NS);
    ticks_per_second *= TIMER_DIVIDE;

    printk(KMT_DEBUG, "Clock", "LAPIC: Calibrated to %u", ticks_per_second);

    return ticks_per_second;
}

registers_t* lapic_timer_handler(registers_t* regs) {
    lapic_write(LAPIC_EOI, 0);

    return scheduler_schedule(regs);
}

static bool lapic_is_supported(void) {
    unsigned int eax, ebx, ecx, edx;

    __cpuid(1, eax, ebx, ecx, edx);

    return !!(edx & (1 << 9));
}

static bool lapic_map_registers(void) {
    lapic_registers = map_device_range(LAPIC_BASE, LAPIC_MMIO_SIZE);

    if (!lapic_registers)
        printk(KMT_ERROR, "Clock", "LAPIC: Could not map the register page");

    return lapic_registers != NULL;
}

static bool lapic_initialize(void) {
    if (!lapic_map_registers())
        return false;

    lapic_enable();

    lapic_ticks_per_second = lapic_calibrate();

    return lapic_ticks_per_second != 0;
}

static void lapic_initialize_cpu(void) {
    lapic_enable();

    lapic_write(LAPIC_DIVIDE, 0x3);

    lapic_write(
        LAPIC_LVT_TIMER,
        TIMER_VECTOR | (1 << 17)
    );

    // 1000 Hz = one interrupt every 1 ms.
    uint32_t initial_count = (uint32_t)(lapic_ticks_per_second / TIMER_HZ);

    lapic_write(LAPIC_TICR, initial_count);
    lapic_ready = true;
}

static clock_device_t* lapic_dependencies[] = {
    &tsc_clock_device,
    &pit_clock_device
};

clock_device_t lapic_clock_device = {
    .name = "LAPIC Timer",
    .type = CLOCK_EVENT,
    .depends_on_either = lapic_dependencies,
    .depends_on_either_len = countof(lapic_dependencies),
    .initialize = lapic_initialize,
    .initialize_cpu = lapic_initialize_cpu,
    .is_supported = lapic_is_supported,
};

#define LAPIC_ICR_LOW        0x300
#define LAPIC_ICR_HIGH       0x310
#define ICR_DELIVERY_NMI     (4u << 8)
#define ICR_LEVEL_ASSERT     (1u << 14)
#define ICR_SEND_PENDING     (1u << 12)

static volatile uint8_t lapic_cpu_online[CPU_ARCH_MAX_CPUS];

void lapic_mark_cpu_online(void) {
    lapic_cpu_online[current_processor_id()] = 1;
}

static void lapic_wait_icr_idle(void) {
    while (lapic_read(LAPIC_ICR_LOW) & ICR_SEND_PENDING)
        asm volatile("pause");
}

void lapic_send_ipi(uint32_t apic_id, uint32_t icr_low) {
    lapic_write(LAPIC_ICR_HIGH, apic_id << 24);
    lapic_write(LAPIC_ICR_LOW, icr_low);
}

void lapic_broadcast_nmi(void) {
    if (!lapic_ready) return;

    uint32_t self = current_processor_id();

    for (uint32_t id = 0; id < CPU_ARCH_MAX_CPUS; id++) {
        if (id == self || !lapic_cpu_online[id])
            continue;

        lapic_wait_icr_idle();
        lapic_send_ipi(id, ICR_LEVEL_ASSERT | ICR_DELIVERY_NMI);
    }
}
