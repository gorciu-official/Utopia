#![cfg(target_arch = "x86_64")]

// Based of https://osdev.wiki/wiki/PCI
// THIS IS NOT A COMPLETE PCI DRIVER IT ONLY ACCESSES THE CONFIGURATION SPACE, SCANS FOR PCI
// DEVICES AND PRINTS THEM OUT AS LOGS

use alloc::vec::Vec;

use crate::arch::pmio::{arch_inb, arch_inl, arch_inw, arch_outb, arch_outl, arch_outw};
use crate::kernel::ffi::{printk, KernelMessageType};
use crate::kernel::spinlock::IrqSpinlock;

const PCI_CONFIG_ADDRESS: u16 = 0xCF8;
const PCI_CONFIG_DATA: u16 = 0xCFC;

static PCI_CONFIG_LOCK: IrqSpinlock = IrqSpinlock::new();

#[repr(C)]
#[derive(Debug, Clone, Copy)]
pub struct PciAddress {
    pub bus: u8,
    pub device: u8,
    pub function: u8,
}

// :speaking_head: :fire: :fire:
impl PciAddress {
    fn register(self, offset: u8) -> u32 {
        0x80000000
            | ((self.bus as u32) << 16)
            | ((self.device as u32) << 11)
            | ((self.function as u32) << 8)
            | ((offset as u32) & 0xFC)
    }
}

fn with_register<T>(address: PciAddress, offset: u8, access: impl FnOnce() -> T) -> T {
    PCI_CONFIG_LOCK.with(|| {
        unsafe { arch_outl(PCI_CONFIG_ADDRESS, address.register(offset)) };
        access()
    })
}

fn byte_port(offset: u8) -> u16 {
    PCI_CONFIG_DATA + (offset & 3) as u16
}

fn word_port(offset: u8) -> u16 {
    PCI_CONFIG_DATA + (offset & 2) as u16
}

#[unsafe(no_mangle)]
pub extern "C" fn pci_config_read8(address: PciAddress, offset: u8) -> u8 {
    with_register(address, offset, || unsafe { arch_inb(byte_port(offset)) })
}

#[unsafe(no_mangle)]
pub extern "C" fn pci_config_read16(address: PciAddress, offset: u8) -> u16 {
    with_register(address, offset, || unsafe { arch_inw(word_port(offset)) })
}

#[unsafe(no_mangle)]
pub extern "C" fn pci_config_read32(address: PciAddress, offset: u8) -> u32 {
    with_register(address, offset, || unsafe { arch_inl(PCI_CONFIG_DATA) })
}

#[unsafe(no_mangle)]
pub extern "C" fn pci_config_write8(address: PciAddress, offset: u8, value: u8) {
    with_register(address, offset, || unsafe {
        arch_outb(byte_port(offset), value)
    });
}

#[unsafe(no_mangle)]
pub extern "C" fn pci_config_write16(address: PciAddress, offset: u8, value: u16) {
    with_register(address, offset, || unsafe {
        arch_outw(word_port(offset), value)
    });
}

#[unsafe(no_mangle)]
pub extern "C" fn pci_config_write32(address: PciAddress, offset: u8, value: u32) {
    with_register(address, offset, || unsafe {
        arch_outl(PCI_CONFIG_DATA, value)
    });
}

#[derive(Debug, Clone, Copy)]
pub struct PciDevice {
    pub address: PciAddress,

    pub vendor_id: u16,
    pub device_id: u16,

    pub header_type: u8,
}

fn pci_device(bus: u8, device: u8, function: u8) -> Option<PciDevice> {
    let address = PciAddress {
        bus,
        device,
        function,
    };
    let vendor_id = pci_config_read16(address, 0x00);

    if vendor_id == 0xFFFF {
        return None;
    }

    Some(PciDevice {
        address,

        vendor_id,
        device_id: pci_config_read16(address, 0x02),

        header_type: pci_config_read16(address, 0x0E) as u8,
    })
}

fn pci_scan() -> Vec<PciDevice> {
    let mut devices = Vec::new();

    for bus in 0..=255u8 {
        for device in 0..32u8 {
            let Some(pcidevice) = pci_device(bus, device, 0) else {
                continue;
            };

            devices.push(pcidevice);

            if (pcidevice.header_type & 0x80) != 0 {
                devices
                    .extend((1..8u8).filter_map(|function| pci_device(bus, device, function)));
            }
        }
    }

    devices
}

#[unsafe(no_mangle)]
pub extern "C" fn pci_log() {
    for dev in pci_scan().iter() {
        unsafe {
            printk(
                KernelMessageType::Debug, c"PCI".as_ptr(),
                c"Bus:%x Device:%x Function:%x Vendor: %x Device: %x".as_ptr(),
                dev.address.bus as u32, dev.address.device as u32, dev.address.function as u32,
                dev.vendor_id as u32, dev.device_id as u32,
            );
        }
    }
}
