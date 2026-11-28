#![cfg(target_arch = "riscv64")]

const UART_BASE:                 usize     = 0x1000_0000;
const UART_RBR:                  usize     = 0;
const UART_THR:                  usize     = 0;
const UART_IER:                  usize     = 1;
const UART_FCR:                  usize     = 2;
const UART_LCR:                  usize     = 3;
const UART_MCR:                  usize     = 4;
const UART_LSR:                  usize     = 5;
const UART_IER_RX:               u8        = 1 << 0;
const UART_FCR_ENABLE_AND_CLEAR: u8        = 0b111;
const UART_LCR_8N1:              u8        = 0b11;
const UART_MCR_DTR_RTS_OUT2:     u8        = 0b1011;
const UART_READY:                u8        = 1 << 5;
const UART_DATA_READY:           u8        = 1 << 0;
const UART_MAX_BYTES_PER_IRQ:    usize     = 256;

use core::ffi::c_char;

use crate::kernel::ffi::{KeyboardKeyPress, KeyboardKeyPressKind, keyboard_handle_keypress, phys_to_virt};

unsafe fn configure_uart() {
    unsafe {
        let uart = phys_to_virt(UART_BASE) as *mut u8;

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
    let virt_addr: usize = unsafe { phys_to_virt(UART_BASE) };
    let uart = virt_addr as *mut u8;

    while (unsafe { uart.add(UART_LSR).read_volatile() } & UART_READY) == 0 {}

    unsafe { uart.add(UART_THR).write_volatile(c as u8) };
}

#[unsafe(no_mangle)]
pub extern "C" fn arch_uart_handler() {
    let virt_addr = unsafe { phys_to_virt(UART_BASE) };
    let uart = virt_addr as *mut u8;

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
