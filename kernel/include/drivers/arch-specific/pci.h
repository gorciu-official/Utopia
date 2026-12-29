#pragma once

#include <constants.h>
#include <types.h>

#if ARCHITECTURE == ARCHITECTURE_CODE_x86_64

typedef struct {
    uint8_t bus;
    uint8_t device;
    uint8_t function;
} pci_address_t;

// Written in Rust btw, check /src/rust/drivers/pci.rs for implementation
uint8_t pci_config_read8(pci_address_t address, uint8_t offset);
uint16_t pci_config_read16(pci_address_t address, uint8_t offset);
uint32_t pci_config_read32(pci_address_t address, uint8_t offset);
void pci_config_write8(pci_address_t address, uint8_t offset, uint8_t value);
void pci_config_write16(pci_address_t address, uint8_t offset, uint16_t value);
void pci_config_write32(pci_address_t address, uint8_t offset, uint32_t value);

void pci_log();

#endif
