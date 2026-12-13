#include <types.h>
#include <lib/screen.h>
#include <arch/common.h>
#include <drivers/clock.h>
#include <lib/extensions.h>
#include <kernel/panic.h>

extern void arch_init_interrupts(void);
extern void arch_init_interrupts_cpu(void);
extern void arch_enable_interrupts(void);

uint8_t ap_alive_table[1];

clock_device_t* arch_clock_devices_list[] = {};

size_t arch_clock_devices_count = countof(arch_clock_devices_list);

// a hacky way to do setup lol
void arch_incredibly_early_setup(void) {
    uint64_t cpacr;
    asm volatile("mrs %0, cpacr_el1" : "=r"(cpacr));
    cpacr |= (3ULL << 20);
    asm volatile("msr cpacr_el1, %0" :: "r"(cpacr));

    uint64_t mair;
    asm volatile("mrs %0, mair_el1" : "=r"(mair));
    mair &= ~(0xFFULL << 16);
    mair |=  (0x04ULL << 16);
    asm volatile("msr mair_el1, %0" :: "r"(mair));
    asm volatile("isb");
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

void arch_set_kernel_stack(uint32_t cpu_id, uintptr_t stack_top) {
    (void)cpu_id; (void)stack_top;
}

void arch_ap_init() {
    arch_init_interrupts_cpu();
    clock_init_cpu();
    arch_enable_interrupts();
}
