#include <arch/common.h>
#include <arch/x86_64/pmio.h>
#include <lib/spinlock.h>
#include <mm/pmm.h>
#include <uacpi/kernel_api.h>

#define PCI_CONFIG_ADDRESS 0xCF8
#define PCI_CONFIG_DATA    0xCFC
#define PCI_CONFIG_SIZE    256

static spinlock_t pci_lock = {0};

uacpi_status uacpi_kernel_pci_device_open(uacpi_pci_address address, uacpi_handle* out_handle) {
    if (address.segment != 0)
        return UACPI_STATUS_UNIMPLEMENTED;

    uacpi_pci_address* device = malloc(sizeof(*device));

    if (!device)
        return UACPI_STATUS_OUT_OF_MEMORY;

    *device = address;
    *out_handle = device;
    return UACPI_STATUS_OK;
}

void uacpi_kernel_pci_device_close(uacpi_handle handle) {
    free(handle);
}

static uint64_t select_register(const uacpi_pci_address* device, uacpi_size offset) {
    uint64_t flags = arch_save_interrupts();
    spinlock_acquire(&pci_lock);

    arch_outl(PCI_CONFIG_ADDRESS, 0x80000000u
        | ((uint32_t)device->bus << 16)
        | ((uint32_t)device->device << 11)
        | ((uint32_t)device->function << 8)
        | ((uint32_t)offset & 0xFC));

    return flags;
}

static void release_register(uint64_t flags) {
    spinlock_release(&pci_lock);
    arch_restore_interrupts(flags);
}

uacpi_status uacpi_kernel_pci_read8(uacpi_handle handle, uacpi_size offset, uacpi_u8* value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    uint64_t flags = select_register(handle, offset);
    *value = arch_inb(PCI_CONFIG_DATA + (offset & 3));
    release_register(flags);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write8(uacpi_handle handle, uacpi_size offset, uacpi_u8 value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    uint64_t flags = select_register(handle, offset);
    arch_outb(PCI_CONFIG_DATA + (offset & 3), value);
    release_register(flags);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_read16(uacpi_handle handle, uacpi_size offset, uacpi_u16* value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    uint64_t flags = select_register(handle, offset);
    *value = arch_inw(PCI_CONFIG_DATA + (offset & 2));
    release_register(flags);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write16(uacpi_handle handle, uacpi_size offset, uacpi_u16 value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    uint64_t flags = select_register(handle, offset);
    arch_outw(PCI_CONFIG_DATA + (offset & 2), value);
    release_register(flags);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_read32(uacpi_handle handle, uacpi_size offset, uacpi_u32* value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    uint64_t flags = select_register(handle, offset);
    *value = arch_inl(PCI_CONFIG_DATA);
    release_register(flags);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write32(uacpi_handle handle, uacpi_size offset, uacpi_u32 value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    uint64_t flags = select_register(handle, offset);
    arch_outl(PCI_CONFIG_DATA, value);
    release_register(flags);
    return UACPI_STATUS_OK;
}
