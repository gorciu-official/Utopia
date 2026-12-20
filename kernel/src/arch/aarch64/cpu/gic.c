#include <types.h>
#include <mm/vmm.h>

#include "gic.h"

#define GICD_PHYS       0x08000000ULL
#define GICD_SIZE       0x10000ULL
#define GICC_PHYS       0x08010000ULL
#define GICC_SIZE       0x10000ULL

#define GICD_CTLR       0x000
#define GICD_ISENABLER  0x100
#define GICD_IPRIORITYR 0x400
#define GICD_ITARGETSR  0x800
#define GICD_ICFGR      0xC00

#define GICC_CTLR       0x000
#define GICC_PMR        0x004
#define GICC_IAR        0x00C
#define GICC_EOIR       0x010

#define GIC_ENABLE      1U
#define GIC_PRIORITY    0xA0U
#define GIC_PRIORITY_MASK_ALL_OPEN 0xFFU
#define GIC_TARGET_CPU0 0x01U
#define GIC_FIRST_SPI   32U

static volatile uint8_t* gicd;
static volatile uint8_t* gicc;

static inline void gicd_write(uint32_t reg, uint32_t value) {
    *(volatile uint32_t*)(gicd + reg) = value;
}

static inline uint32_t gicd_read(uint32_t reg) {
    return *(volatile uint32_t*)(gicd + reg);
}

static inline void gicc_write(uint32_t reg, uint32_t value) {
    *(volatile uint32_t*)(gicc + reg) = value;
}

static inline uint32_t gicc_read(uint32_t reg) {
    return *(volatile uint32_t*)(gicc + reg);
}

static void gic_configure_level_triggered(uint32_t irq) {
    uint32_t reg = GICD_ICFGR + (irq / 16) * 4;
    uint32_t shift = (irq % 16) * 2 + 1;

    gicd_write(reg, gicd_read(reg) & ~(1U << shift));
}

void gic_init(void) {
    gicd = map_device_range(GICD_PHYS, GICD_SIZE);
    gicc = map_device_range(GICC_PHYS, GICC_SIZE);
    if (!gicd || !gicc) return;

    gicd_write(GICD_CTLR, 0);
    gicd_write(GICD_CTLR, GIC_ENABLE);

    gic_init_cpu();
}

void gic_init_cpu(void) {
    if (!gicc) return;

    gicc_write(GICC_PMR, GIC_PRIORITY_MASK_ALL_OPEN);
    gicc_write(GICC_CTLR, GIC_ENABLE);
}

void gic_enable_irq(uint32_t irq) {
    if (!gicd || irq >= GIC_MAX_IRQS) return;

    *(volatile uint8_t*)(gicd + GICD_IPRIORITYR + irq) = GIC_PRIORITY;

    if (irq >= GIC_FIRST_SPI) {
        *(volatile uint8_t*)(gicd + GICD_ITARGETSR + irq) = GIC_TARGET_CPU0;
        gic_configure_level_triggered(irq);
    }

    gicd_write(GICD_ISENABLER + (irq / 32) * 4, 1U << (irq % 32));
}

uint32_t gic_acknowledge(void) {
    return gicc ? gicc_read(GICC_IAR) : GIC_SPURIOUS_MIN;
}

void gic_end_of_interrupt(uint32_t iar) {
    if (gicc) gicc_write(GICC_EOIR, iar);
}
