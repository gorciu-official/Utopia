use alloc::boxed::Box;
use alloc::vec::Vec;
use core::ffi::c_void;
use core::slice;
use zstd_rs::{Decompressor, FrameHeader};

use crate::kernel::ffi::KernelMessageType;
use crate::klog;

#[repr(C)]
#[derive(Copy, Clone)]
pub struct TarfsImage {
    pub data: *const u8,
    pub size: u64,
}

unsafe extern "C" {
    static mut tarfs_image: TarfsImage;
}

#[unsafe(no_mangle)]
extern "C" fn tarfs_set_image(data: *const c_void, size: u64) {
    if data.is_null() || size == 0 {
        klog!(
            KernelMessageType::Error,
            c"TarFS",
            c"Given tarfs is corrupted"
        );
        return;
    }

    let raw = unsafe { slice::from_raw_parts(data.cast::<u8>(), size as usize) };

    if FrameHeader::parse(raw).is_err() {
        without_interrupts(|| unsafe {
            tarfs_image = TarfsImage {
                data: data.cast::<u8>(),
                size,
            };
        });
        return;
    };

    let mut decompressed = Vec::new();

    // NOTE: should we limit size?
    if Decompressor::new()
        .decompress(raw, None, usize::MAX, &mut decompressed)
        .is_err()
    {
        klog!(
            KernelMessageType::Error,
            c"TarFS",
            c"Error when decompressing initramfs"
        );
        return;
    }

    let boxed = decompressed.into_boxed_slice();
    let len = boxed.len() as u64;
    let ptr = Box::into_raw(boxed).cast::<u8>();

    without_interrupts(|| unsafe {
        tarfs_image = TarfsImage {
            data: ptr,
            size: len,
        };
    });
}

#[inline]
pub fn without_interrupts<F>(f: F)
where
    F: FnOnce(),
{
    #[cfg(target_arch = "x86_64")]
    {
        x86_64::instructions::interrupts::without_interrupts(f)
    }

    #[cfg(target_arch = "riscv64")]
    {
        riscv::interrupt::supervisor::free(f)
    }

    #[cfg(target_arch = "aarch64")]
    {
        const DAIF_IRQ_MASKED: u64 = 1 << 7;

        let daif: u64;
        unsafe {
            core::arch::asm!(
                "mrs {daif}, daif",
                "msr daifset, #2",
                daif = out(reg) daif,
                options(nostack, preserves_flags),
            );
        }

        f();

        if daif & DAIF_IRQ_MASKED == 0 {
            unsafe {
                core::arch::asm!("msr daifclr, #2", options(nostack, preserves_flags));
            }
        }
    }
}
