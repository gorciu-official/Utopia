#include <lib/spinlock.h>
#include <arch/common.h>
#include <mm/pmm.h>
#include <mm/vmm.h>
#include <uacpi/kernel_api.h>

#define PAGE_SIZE 4096ULL

extern void* boot_rsdp;

static spinlock_t map_lock = {0};

uacpi_status uacpi_kernel_get_rsdp(uacpi_phys_addr* out_rsdp_address) {
    if (!boot_rsdp)
        return UACPI_STATUS_NOT_FOUND;

    *out_rsdp_address = hhdm_virt_to_phys(boot_rsdp);
    return UACPI_STATUS_OK;
}

static bool map_missing_page(uint64_t phys) {
    uint64_t virt = (uint64_t)phys_to_virt(phys);

    if (vm_user_to_kernel(page_table_l4, virt))
        return true;

    return map_page_4k(NULL, virt, phys, VMF_WRITE | VMF_DEVICE | VMF_MMIO) == 0;
}

void* uacpi_kernel_map(uacpi_phys_addr address, uacpi_size length) {
    bool mapped = true;
    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&map_lock);

    for (uint64_t page = address & ~(PAGE_SIZE - 1); mapped && page < address + length; page += PAGE_SIZE)
        mapped = map_missing_page(page);

    spinlock_release(&map_lock);
    arch_restore_interrupts(flags);

    return mapped ? phys_to_virt(address) : UACPI_MAP_FAILED;
}

void uacpi_kernel_unmap(void* address, uacpi_size length) {
    (void)address;
    (void)length;
}

void* uacpi_kernel_alloc(uacpi_size size) {
    return malloc(size);
}

void uacpi_kernel_free(void* memory) {
    free(memory);
}
