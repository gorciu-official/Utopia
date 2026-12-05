#include <config.h>
#include <drivers/arch-specific/acpi.h>
#include <drivers/arch-specific/pci.h>
#include <arch/common.h>
#include <arch/x86_64/common.h>
#include <arch/x86_64/timer.h>

extern void lapic_mark_cpu_online(void);

void arch_early_init() {
    enable_simd_extensions();
    gdt_init();
    pic_remap(0x20, 0x28);
    idt_init();
    enable_umip();
    init_syscall();
    lapic_mark_cpu_online();
}

#ifdef CONFIG_SMP
void arch_boot_aps() {
    uint8_t ids[CPU_ARCH_MAX_CPUS];
    uint32_t count = acpi_get_cpus(ids, CPU_ARCH_MAX_CPUS);
    return boot_all_aps(ids, count);
}
#endif

void arch_ap_init() {
    enable_simd_extensions();
    gdt_init();
    idt_init();
    enable_umip();
    init_syscall();
    lapic_mark_cpu_online();
}

void arch_late_init() {

}

void arch_general_init() {
    acpi_init();
#ifdef CONFIG_PCI
    pci_log();
#endif
}

uint64_t arch_get_ns_time() {
    uint64_t tsc_get_ns_time();
    return tsc_get_ns_time();
}
