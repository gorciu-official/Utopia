#include <types.h>
#include <arch/common.h>
#include <lib/screen.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <arch/memory.h>
#include <config.h>

#ifdef CONFIG_SMP

#include "sbi.h"

// the Limine bootloader's source code was very useful while adding SMP support for RISC-V 64:
//   https://github.com/Limine-Bootloader/Limine/blob/v12.x/common/sys/smp.c
//   https://github.com/Limine-Bootloader/Limine/blob/v12.x/common/sys/sbi.asm_riscv64
//   https://github.com/Limine-Bootloader/Limine/blob/v12.x/common/sys/sbi.h

uint8_t ap_alive_table[CPU_ARCH_MAX_CPUS];
uint8_t kernel_stacks[CPU_ARCH_MAX_CPUS][16384] __attribute__((aligned(16)));
cpu_t cpus[CPU_ARCH_MAX_CPUS];

typedef struct {
    uint64_t /* offset 0  */ stack_pointer;
    uint64_t /* offset 8  */ alive_table_entry_pointer;
    uint64_t /* offset 16 */ page_table;
    uint64_t /* offset 24 */ cpu_struct_pointer;
    uint64_t /* offset 32 */ entry_point;
} __attribute__((packed)) smp_passed_data_t;

extern void ap_main(void);

__attribute__((naked, used, aligned(4)))
void smp_startup(void) {
    asm volatile (
        "ld sp,  0(a1)\n"
        "ld t0,  8(a1)\n"
        "ld t1, 16(a1)\n"
        "ld tp, 24(a1)\n"
        "ld t2, 32(a1)\n"

        "csrw satp, t1\n"
        "sfence.vma\n"

        "csrw sscratch, zero\n"

        "li t1, 1\n"
        "sb t1, 0(t0)\n"

        "jr t2\n"
    );
}

uintptr_t smp_satp(void) {
    uint64_t satp;
    asm volatile("csrr %0, satp" : "=r"(satp));
    return satp;
}

static bool smp_map_trampoline(void) {
    static bool mapped = false;
    if (mapped) return true;

    uint64_t phys = kernel_virt_to_phys(smp_startup) & ~0xFFFULL;

    for (uint64_t off = 0; off < 0x2000; off += 0x1000)
        if (map_page_4k(NULL, phys + off, phys + off, VMF_EXEC) != 0)
            return false;

    __sync_synchronize();
    mapped = true;
    return true;
}

bool smp_boot_ap(long hart, uint32_t cpu_idx) {
    if (!smp_map_trampoline()) {
        printk(KMT_LOG, "SMP", "Could not identity map the AP trampoline");
        return false;
    }

    static smp_passed_data_t passed_data;

    cpu_t* cpu = &cpus[cpu_idx];
    cpu->id = cpu_idx;
    cpu->default_stack_top = (uintptr_t)&kernel_stacks[cpu_idx][sizeof(kernel_stacks[cpu_idx])];
    cpu->kernel_stack_top = cpu->default_stack_top;

    passed_data.stack_pointer = cpu->default_stack_top;
    passed_data.alive_table_entry_pointer = (uintptr_t)&ap_alive_table[cpu_idx];
    passed_data.page_table = smp_satp();
    passed_data.cpu_struct_pointer = (uintptr_t)cpu;
    passed_data.entry_point = (uintptr_t)ap_main;
    __sync_synchronize();

    sbicall_result_t call = sbicall(
        SBI_EID_HSM, SBI_HSM_HART_START, hart,
        kernel_virt_to_phys(smp_startup), kernel_virt_to_phys(&passed_data)
    );

    if (call.error == -6) {
        printk(KMT_LOG, "SMP", "Hart %d is already online, skipping", (int)hart);
        return false;
    } else if (call.error != 0) {
        printk(KMT_LOG, "SMP", "Could not start hart %d, error %d", (int)hart, (int)call.error);
        return false;
    }

    for (int i = 0; i < 1000000; i++) {
        if (__atomic_load_n(&ap_alive_table[cpu_idx], __ATOMIC_ACQUIRE) == 1) {
            printk(KMT_LOG, "SMP", "Hart %d is up (cpu %d).", (int)hart, (int)cpu_idx);
            return true;
        }
    }

    printk(KMT_LOG, "SMP", "Hart %d failed to register in time, considered offline.", (int)hart);

    return false;
}

void arch_boot_aps() {
    printk(KMT_LOG, "SMP", "Starting non-BSP hardware threads...");

    int online = 0;
    uint32_t next_cpu = 1;

    for (long hart = 0; hart < CPU_ARCH_MAX_CPUS && next_cpu < CPU_ARCH_MAX_CPUS; hart++) {
        sbicall_result_t status = sbicall(SBI_EID_HSM, SBI_HSM_HART_GET_STATUS, hart);

        if (status.error != 0 || status.value != SBI_HSM_STATE_STOPPED)
            continue;

        online += smp_boot_ap(hart, next_cpu);
        next_cpu++;
    }

    printk(KMT_LOG, "SMP", "Finished, %d harts are online.", online);
}

#endif
