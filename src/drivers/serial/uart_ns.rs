#![cfg(target_arch = "riscv64")]

// this is an RISC-V UART driver, specifically NS16550A UART UART driver that is
// emulated by QEMU. appareantly there are multiple UART implementations and they
// behave differently it's a big what the fuck, i have decided to separate those
// drivers. a similar warning can be found on the arm uart driver.

// TODO: this is written for a known configuration. the base address should
//       come from the device tree instead.

const UART_BASE: u64 = 0x1000_0000;
const UART_MMIO_SIZE: u64 = 0x1000;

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
const UART_LSR_DATA_READY: u8 = 1 << 0;
const UART_LSR_THR_EMPTY: u8 = 1 << 5;

const UART_MAX_BYTES_PER_IRQ: usize = 256;
const UART_TX_SPIN_LIMIT: usize = 1_000_000;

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

unsafe fn read(uart: *mut u8, reg: usize) -> u8 {
    unsafe { uart.add(reg).read_volatile() }
}

unsafe fn write(uart: *mut u8, reg: usize, value: u8) {
    unsafe { uart.add(reg).write_volatile(value) }
}

unsafe fn configure(uart: *mut u8) {
    unsafe {
        write(uart, UART_IER, 0);
        write(uart, UART_LCR, UART_LCR_8N1);
        write(uart, UART_FCR, UART_FCR_ENABLE_AND_CLEAR);
        write(uart, UART_MCR, UART_MCR_DTR_RTS_OUT2);
        write(uart, UART_IER, UART_IER_RX);
    }
}

#[unsafe(no_mangle)]
extern "C" fn arch_serial_putchar(c: i8) {
    let uart = registers();

    if uart.is_null() {
        return;
    }

    for _ in 0..UART_TX_SPIN_LIMIT {
        if unsafe { read(uart, UART_LSR) } & UART_LSR_THR_EMPTY != 0 {
            unsafe { write(uart, UART_THR, c as u8) };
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
        if unsafe { read(uart, UART_LSR) } & UART_LSR_DATA_READY == 0 {
            break;
        }

        let character = unsafe { read(uart, UART_RBR) };

        unsafe {
            keyboard_handle_keypress(KeyboardKeyPress {
                kind: KeyboardKeyPressKind::Char,
                char: character as c_char,
            });
        }
    }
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
