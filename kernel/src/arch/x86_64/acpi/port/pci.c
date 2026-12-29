#include <drivers/arch-specific/pci.h>
#include <mm/pmm.h>
#include <uacpi/kernel_api.h>

#define PCI_CONFIG_SIZE 256

uacpi_status uacpi_kernel_pci_device_open(uacpi_pci_address address, uacpi_handle* out_handle) {
    if (address.segment != 0)
        return UACPI_STATUS_UNIMPLEMENTED;

    pci_address_t* device = malloc(sizeof(*device));

    if (!device)
        return UACPI_STATUS_OUT_OF_MEMORY;

    *device = (pci_address_t){
        .bus = address.bus,
        .device = address.device,
        .function = address.function,
    };
    *out_handle = device;
    return UACPI_STATUS_OK;
}

void uacpi_kernel_pci_device_close(uacpi_handle handle) {
    free(handle);
}

uacpi_status uacpi_kernel_pci_read8(uacpi_handle handle, uacpi_size offset, uacpi_u8* value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    *value = pci_config_read8(*(pci_address_t*)handle, offset);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write8(uacpi_handle handle, uacpi_size offset, uacpi_u8 value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    pci_config_write8(*(pci_address_t*)handle, offset, value);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_read16(uacpi_handle handle, uacpi_size offset, uacpi_u16* value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    *value = pci_config_read16(*(pci_address_t*)handle, offset);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write16(uacpi_handle handle, uacpi_size offset, uacpi_u16 value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    pci_config_write16(*(pci_address_t*)handle, offset, value);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_read32(uacpi_handle handle, uacpi_size offset, uacpi_u32* value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    *value = pci_config_read32(*(pci_address_t*)handle, offset);
    return UACPI_STATUS_OK;
}

uacpi_status uacpi_kernel_pci_write32(uacpi_handle handle, uacpi_size offset, uacpi_u32 value) {
    if (offset >= PCI_CONFIG_SIZE)
        return UACPI_STATUS_UNIMPLEMENTED;

    pci_config_write32(*(pci_address_t*)handle, offset, value);
    return UACPI_STATUS_OK;
}
