#include <types.h>
#include <lib/screen.h>
#include <arch/common.h>
#include <drivers/clock.h>
#include <kernel/panic.h>

extern void arch_init_interrupts(void);
extern void arch_init_interrupts_cpu(void);
extern void arch_enable_interrupts(void);

uint8_t ap_alive_table[1];

#define READ_SYSREG(reg) ({ uint64_t v; asm volatile("mrs %0, " #reg : "=r"(v)); v; })
#define WRITE_SYSREG(reg, value) asm volatile("msr " #reg ", %0" :: "r"((uint64_t)(value)))

#define CPACR_FP_SIMD_ENABLE    (3ULL << 20)

#define MAIR_MMIO_SHIFT         16
#define MAIR_DEVICE_NGNRE       0x04ULL

#define TCR_T0_MASK             0xFFFFULL
#define TCR_T0SZ_48BIT          16ULL
#define TCR_IRGN0_WRITE_BACK    (1ULL << 8)
#define TCR_ORGN0_WRITE_BACK    (1ULL << 10)
#define TCR_SH0_INNER           (3ULL << 12)

#define SCTLR_DZE               (1ULL << 14)
#define SCTLR_UCT               (1ULL << 15)
#define SCTLR_NTWI              (1ULL << 16)
#define SCTLR_NTWE              (1ULL << 18)
#define SCTLR_UCI               (1ULL << 26)

#define CNTKCTL_EL0VCTEN        (1ULL << 1)

static void enable_fp_simd(void) {
    WRITE_SYSREG(cpacr_el1, READ_SYSREG(cpacr_el1) | CPACR_FP_SIMD_ENABLE);
}

static void configure_device_memory_attribute(void) {
    uint64_t mair = READ_SYSREG(mair_el1);
    mair &= ~(0xFFULL << MAIR_MMIO_SHIFT);
    mair |= MAIR_DEVICE_NGNRE << MAIR_MMIO_SHIFT;
    WRITE_SYSREG(mair_el1, mair);
    asm volatile("isb");
}

static inline __attribute__((always_inline, naked))
void switch_to_sp_el1(void) {
    asm volatile(
        "mrs x9, spsel\n"
        "cbnz x9, 1f\n"
        "mov x9, sp\n"
        "msr spsel, #1\n"
        "mov sp, x9\n"
        "1:"
        ::: "x9", "memory"
    );
}

static void configure_user_translation(void) {
    uint64_t tcr = READ_SYSREG(tcr_el1);
    tcr &= ~TCR_T0_MASK;
    tcr |= TCR_T0SZ_48BIT | TCR_IRGN0_WRITE_BACK | TCR_ORGN0_WRITE_BACK | TCR_SH0_INNER;
    WRITE_SYSREG(tcr_el1, tcr);
    asm volatile("isb");
}

static void configure_user_access(void) {
    uint64_t sctlr = READ_SYSREG(sctlr_el1);
    sctlr |= SCTLR_DZE | SCTLR_UCT | SCTLR_NTWI | SCTLR_NTWE | SCTLR_UCI;
    WRITE_SYSREG(sctlr_el1, sctlr);
    WRITE_SYSREG(cntkctl_el1, READ_SYSREG(cntkctl_el1) | CNTKCTL_EL0VCTEN);
    asm volatile("isb");
}

// a hacky way to do setup lol
void arch_incredibly_early_setup(void) {
    switch_to_sp_el1();
    enable_fp_simd();
    configure_device_memory_attribute();
    configure_user_translation();
    configure_user_access();
}

void arch_early_init() {
    arch_init_interrupts();
    arch_enable_interrupts();
}

void arch_general_init() {
}

void arch_late_init() {
}

void arch_boot_aps() {

}

void arch_ap_init() {
    arch_init_interrupts_cpu();
    clock_init_cpu();
    arch_enable_interrupts();
}
