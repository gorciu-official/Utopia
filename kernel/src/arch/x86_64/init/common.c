#include <config.h>
#include <drivers/arch-specific/acpi.h>
#include <drivers/arch-specific/pci.h>
#include <drivers/clock.h>
#include <lib/screen.h>
#include <lib/string.h>
#include <arch/common.h>
#include <mm/pmm.h>
#include <arch/x86_64/common.h>
#include <arch/x86_64/clock.h>

void arch_incredibly_early_setup(void) {
}

static const char* hypervisor_name() {
    uint32_t a, b, c, d;
    __cpuid(0x40000000, a, b, c, d);

    char vendor[13] = {};

    memcpy(vendor, &b, 4);
    memcpy(vendor + 4, &c, 4);
    memcpy(vendor + 8, &d, 4);

    if (!strcmp(vendor, "VMwareVMware"))
        return "VMware";

    if (!strcmp(vendor, "Microsoft Hv"))
        return "Hyper-V";

    if (!strcmp(vendor, "KVMKVMKVM"))
        return "KVM";

    if (!strcmp(vendor, "VBoxVBoxVBox"))
        return "VirtualBox";

    if (!strcmp(vendor, "XenVMMXenVMM"))
        return "Xen";

    return "VM";
}

static void hypervisor_detect() {
    uint32_t a, b, c, d;
    __cpuid(1, a, b, c, d);
    bool hypervisor_enabled = (c & (1u << 31)) != 0;
    if (hypervisor_enabled) {
        // very special feature
        printk(KMT_LOG, "CPU", "Hey brother what is this? A virtual machine? You don't trust my coding");
        printk(KMT_LOG, "CPU", "skills to run the damn kernel on your damn real hardware??? Get out with");
        printk(KMT_LOG, "CPU", "that stupid little %s right now!", hypervisor_name());
    }
}

void arch_early_init() {
    arch_x86_64_enable_simd_extensions();
    arch_x86_64_gdt_init();
    arch_x86_64_pic_remap(0x20, 0x28);
    arch_x86_64_idt_init();
    arch_x86_64_enable_protections();
    arch_x86_64_setup_pat();
    arch_x86_64_init_syscall();
    lapic_mark_cpu_online();
}

#ifdef CONFIG_SMP
void arch_boot_aps() {
    uint8_t ids[CPU_ARCH_MAX_CPUS];
    int32_t count = acpi_get_cpus(ids, CPU_ARCH_MAX_CPUS);

    if (count == -1) {
        printk(KMT_WARNING, "SMP", "Auch!!! Due to an ACPI issue, the kernel could not bring up APs on your system! Either your");
        printk(KMT_WARNING, "SMP", "machine is extremely old and does not support ACPI or this is a bug in Utopia. Please check");
        printk(KMT_WARNING, "SMP", "whether your machine supports it; if not - file a bug report at:");
        printk(KMT_WARNING, "SMP", "  - https://github.com/gorciu-official/Utopia/issues/new");
        clock_busy_wait_ns(2000000000);
        return;
    } else if (count == 0)
        // signlethreaded system, continue without doing anything
        return;

    return arch_x86_64_boot_all_aps(ids, count);
}
#endif

void arch_ap_init() {
    arch_x86_64_enable_simd_extensions();
    arch_x86_64_gdt_init();
    arch_x86_64_idt_init();
    arch_x86_64_enable_protections();
    arch_x86_64_setup_pat();
    arch_x86_64_init_syscall();
    lapic_mark_cpu_online();
    clock_init_cpu();
}

void arch_late_init() {
    acpi_init_namespace();
}

void arch_general_init() {
    acpi_init();
    pci_log();
    hypervisor_detect();
}
