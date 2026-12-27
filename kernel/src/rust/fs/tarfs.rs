use alloc::boxed::Box;
use alloc::vec::Vec;
use core::slice;
use core::sync::atomic::{AtomicPtr, Ordering};
use zstd_rs::{Decompressor, FrameHeader};

use crate::kernel::ffi::KernelMessageType;
use crate::klog;

#[repr(C)]
pub struct TarfsImage {
    pub data: *const u8,
    pub size: u64,
}

unsafe extern "C" {
    static tarfs_image: AtomicPtr<TarfsImage>;
}

fn set_tarfs_image(data: *const u8, size: u64) {
    let boxed_img = Box::new(TarfsImage { data, size });
    unsafe {
        tarfs_image.store(Box::into_raw(boxed_img), Ordering::Release);
    }
}

#[unsafe(no_mangle)]
extern "C" fn tarfs_set_image(data: *const u8, size: u64) {
    if data.is_null() || size == 0 {
        klog!(
            KernelMessageType::Error,
            c"TarFS",
            c"Given tarfs is corrupted"
        );
        return;
    }

    let raw = unsafe { slice::from_raw_parts(data, size as usize) };

    if FrameHeader::parse(raw).is_err() {
        set_tarfs_image(data, size);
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

    set_tarfs_image(ptr, len);
}
