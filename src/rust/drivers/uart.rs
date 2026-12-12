#![cfg(any(target_arch = "riscv64", target_arch = "aarch64"))]

// TODO: this is very much written for known configurations. we should
//       get the address through another way

#[cfg(target_arch = "riscv64")]
const UART_BASE: usize = 0x1000_0000;

#[cfg(target_arch = "aarch64")]
const UART_BASE: usize = 0x9000000;

const UART_RBR: usize = 0;
const UART_THR: usize = 0;
const UART_IER: usize = 1;
const UART_FCR: usize = 2;
const UART_LCR: usize = 3;
const UART_MCR: usize = 4;
const UART_LSR: usize = 5;
const UART_IER_RX: u8 = 1 << 0;
const UART_FCR_ENABLE_AND_CLEAR: u8 = 0b111;
const UART_LCR_8N1: u8 = 0b11;
const UART_MCR_DTR_RTS_OUT2: u8 = 0b1011;
const UART_READY: u8 = 1 << 5;
const UART_DATA_READY: u8 = 1 << 0;
const UART_MAX_BYTES_PER_IRQ: usize = 256;
const UART_MMIO_SIZE: u64 = 0x1000;

use core::ffi::c_char;
use core::ptr::null_mut;
use core::sync::atomic::{AtomicPtr, Ordering};

use crate::kernel::ffi::{
    KeyboardKeyPress, KeyboardKeyPressKind, keyboard_handle_keypress, map_device_range,
};

static UART_REGISTERS: AtomicPtr<u8> = AtomicPtr::new(null_mut());

fn uart_registers() -> *mut u8 {
    UART_REGISTERS.load(Ordering::Acquire)
}

unsafe fn map_uart_registers() -> bool {
    let registers = unsafe { map_device_range(UART_BASE as u64, UART_MMIO_SIZE) } as *mut u8;

    UART_REGISTERS.store(registers, Ordering::Release);

    !registers.is_null()
}

unsafe fn configure_uart() {
    unsafe {
        let uart = uart_registers();

        uart.add(UART_IER).write_volatile(0);
        uart.add(UART_LCR).write_volatile(UART_LCR_8N1);
        uart.add(UART_FCR).write_volatile(UART_FCR_ENABLE_AND_CLEAR);
        uart.add(UART_MCR).write_volatile(UART_MCR_DTR_RTS_OUT2);
        uart.add(UART_IER).write_volatile(UART_IER_RX);
    }
}

unsafe fn handle_received_byte(uart: *mut u8) {
    unsafe {
        let character = uart.add(UART_RBR).read_volatile();

        let keypress = KeyboardKeyPress {
            kind: KeyboardKeyPressKind::Char,
            char: character as c_char,
        };

        keyboard_handle_keypress(keypress);
    }
}

#[unsafe(no_mangle)]
extern "C" fn arch_serial_putchar(c: i8) {
    let uart = uart_registers();

    if uart.is_null() {
        return;
    }

    while (unsafe { uart.add(UART_LSR).read_volatile() } & UART_READY) == 0 {}

    unsafe { uart.add(UART_THR).write_volatile(c as u8) };
}

#[unsafe(no_mangle)]
pub extern "C" fn arch_uart_handler() {
    let uart = uart_registers();

    if uart.is_null() {
        return;
    }

    for _ in 0..UART_MAX_BYTES_PER_IRQ {
        let lsr = unsafe { uart.add(UART_LSR).read_volatile() };

        if lsr & UART_DATA_READY == 0 {
            break;
        }

        unsafe { handle_received_byte(uart) };
    }
}

#[unsafe(no_mangle)]
extern "C" fn arch_init_serial() -> isize {
    if !unsafe { map_uart_registers() } {
        return -1;
    }

    // limine has a habit of fucking up serial for some reason so let's
    // clear the script with ANSI magic ;)
    let clear_seq: &str = "\x1b[2J\x1b[3J\x1b[H";
    for c in clear_seq.bytes() {
        arch_serial_putchar(c as i8);
    }

    unsafe {
        configure_uart();
    }

    0 // idk why but it was returing 0 in the original code so i just kept it for compatibility
}
