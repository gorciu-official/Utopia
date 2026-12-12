#![cfg(target_arch = "aarch64")]

// this is an ARM UART driver, specifically PrimeCell PL011 UART driver that is
// emulated by QEMU. appareantly there are multiple UART implementations and they
// behave differently it's a big what the fuck, i have decided to separate those
// drivers. a similar warning can be found on the riscv uart driver.

const UART_BASE: u64 = 0x0900_0000;
const UART_MMIO_SIZE: u64 = 0x1000;

const UART_CLOCK_HZ: u32 = 24_000_000;
const UART_BAUD: u32 = 115_200;

const UARTDR: usize = 0x000;
const UARTFR: usize = 0x018;
const UARTIBRD: usize = 0x024;
const UARTFBRD: usize = 0x028;
const UARTLCR_H: usize = 0x02C;
const UARTCR: usize = 0x030;
const UARTIMSC: usize = 0x038;
const UARTICR: usize = 0x044;

const FR_BUSY: u32 = 1 << 3;
const FR_RXFE: u32 = 1 << 4;
const FR_TXFF: u32 = 1 << 5;

const DR_ERROR_MASK: u32 = 0xF << 8;

const LCR_H_FEN: u32 = 1 << 4;
const LCR_H_WLEN_8: u32 = 0b11 << 5;

const CR_UARTEN: u32 = 1 << 0;
const CR_TXE: u32 = 1 << 8;
const CR_RXE: u32 = 1 << 9;

const IMSC_RXIM: u32 = 1 << 4;
const IMSC_RTIM: u32 = 1 << 6;

const ICR_ALL: u32 = 0x7FF;
const ICR_RX_AND_TIMEOUT: u32 = (1 << 4) | (1 << 6);

const UART_MAX_BYTES_PER_IRQ: usize = 256;
const UART_SPIN_LIMIT: usize = 1_000_000;

use core::ffi::c_char;
use core::ptr::null_mut;
use core::sync::atomic::{AtomicPtr, Ordering};

use crate::kernel::ffi::{
    KeyboardKeyPress, KeyboardKeyPressKind, keyboard_handle_keypress, map_device_range,
};

static UART_REGISTERS: AtomicPtr<u8> = AtomicPtr::new(null_mut());

fn registers() -> *mut u8 {
    UART_REGISTERS.load(Ordering::Acquire)
}

unsafe fn map_registers() -> bool {
    let regs = unsafe { map_device_range(UART_BASE, UART_MMIO_SIZE) } as *mut u8;

    UART_REGISTERS.store(regs, Ordering::Release);

    !regs.is_null()
}

unsafe fn read(uart: *mut u8, reg: usize) -> u32 {
    unsafe { (uart.add(reg) as *mut u32).read_volatile() }
}

unsafe fn write(uart: *mut u8, reg: usize, value: u32) {
    unsafe { (uart.add(reg) as *mut u32).write_volatile(value) }
}

unsafe fn configure(uart: *mut u8) {
    let div_x64 = (UART_CLOCK_HZ * 4) / UART_BAUD;
    let ibrd = div_x64 >> 6;
    let fbrd = div_x64 & 0x3F;

    unsafe {
        for _ in 0..UART_SPIN_LIMIT {
            if read(uart, UARTFR) & FR_BUSY == 0 {
                break;
            }
        }
        write(uart, UARTCR, 0);

        write(uart, UARTICR, ICR_ALL);
        write(uart, UARTIBRD, ibrd);
        write(uart, UARTFBRD, fbrd);

        write(uart, UARTLCR_H, LCR_H_WLEN_8 | LCR_H_FEN);

        write(uart, UARTIMSC, IMSC_RXIM | IMSC_RTIM);
        write(uart, UARTCR, CR_UARTEN | CR_TXE | CR_RXE);
    }
}

#[unsafe(no_mangle)]
extern "C" fn arch_serial_putchar(c: i8) {
    let uart = registers();

    if uart.is_null() {
        return;
    }

    for _ in 0..UART_SPIN_LIMIT {
        if unsafe { read(uart, UARTFR) } & FR_TXFF == 0 {
            unsafe { write(uart, UARTDR, c as u8 as u32) };
            return;
        }
    }
}

#[unsafe(no_mangle)]
pub extern "C" fn arch_uart_handler() {
    let uart = registers();

    if uart.is_null() {
        return;
    }

    for _ in 0..UART_MAX_BYTES_PER_IRQ {
        if unsafe { read(uart, UARTFR) } & FR_RXFE != 0 {
            break;
        }

        let dr = unsafe { read(uart, UARTDR) };

        if dr & DR_ERROR_MASK != 0 {
            continue;
        }

        unsafe {
            keyboard_handle_keypress(KeyboardKeyPress {
                kind: KeyboardKeyPressKind::Char,
                char: (dr & 0xFF) as u8 as c_char,
            });
        }
    }

    unsafe { write(uart, UARTICR, ICR_RX_AND_TIMEOUT) };
}

#[unsafe(no_mangle)]
extern "C" fn arch_init_serial() -> i32 {
    if !unsafe { map_registers() } {
        return -1;
    }

    unsafe { configure(registers()) };

    // limine has a habit of messing up serial for some reason so let's
    // clear the screen with ANSI magic ;)
    for c in "\x1b[2J\x1b[3J\x1b[H".bytes() {
        arch_serial_putchar(c as i8);
    }

    0
}
