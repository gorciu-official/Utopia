#![cfg(target_arch = "x86_64")]

use core::hint::spin_loop;
use core::sync::atomic::{AtomicBool, Ordering};

use crate::arch::interrupts::{arch_restore_interrupts, arch_save_interrupts};

pub struct IrqSpinlock {
    locked: AtomicBool,
}

impl IrqSpinlock {
    pub const fn new() -> Self {
        Self {
            locked: AtomicBool::new(false),
        }
    }

    pub fn with<T>(&self, critical_section: impl FnOnce() -> T) -> T {
        let flags = arch_save_interrupts();
        self.acquire();

        let result = critical_section();

        self.release();
        arch_restore_interrupts(flags);
        result
    }

    fn acquire(&self) {
        while self.locked.swap(true, Ordering::Acquire) {
            while self.locked.load(Ordering::Relaxed) {
                spin_loop();
            }
        }
    }

    fn release(&self) {
        self.locked.store(false, Ordering::Release);
    }
}
