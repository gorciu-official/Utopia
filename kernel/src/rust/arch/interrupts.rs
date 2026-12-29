#![cfg(target_arch = "x86_64")]

use core::arch::asm;

const INTERRUPT_FLAG: u64 = 1 << 9;

pub fn arch_save_interrupts() -> u64 {
    let flags: u64;

    unsafe {
        asm!("pushfq", "pop {}", "cli", out(reg) flags);
    }

    flags
}

pub fn arch_restore_interrupts(flags: u64) {
    if flags & INTERRUPT_FLAG != 0 {
        unsafe {
            asm!("sti");
        }
    }
}
