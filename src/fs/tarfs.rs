use alloc::vec::Vec;
use core::ffi::c_void;
use core::slice;
use structured_zstd::decoding::{FrameContentSize, StreamingDecoder, read_frame_content_size};
use structured_zstd::io::Read;

use crate::kernel::ffi::{KernelMessageType, printk};

#[repr(C)]
#[derive(Copy, Clone)]
pub struct TarfsImage {
    pub data: *const u8,
    pub size: u64,
}

unsafe extern "C" {
    static mut tarfs_image: TarfsImage;
}

const ZSTD_MAGIC: u32 = 0xFD_2F_B5_28;

#[unsafe(no_mangle)]
extern "C" fn tarfs_set_image(data: *const c_void, size: u64) {
    if data.is_null() || size == 0 {
        unsafe {
            printk(
                KernelMessageType::Error,
                c"TarFS".as_ptr(),
                c"TarFS given is corrupted".as_ptr(),
            );
        }
        return;
    }

    let mut raw = unsafe { slice::from_raw_parts(data.cast::<u8>(), size as usize) };

    if !raw.starts_with(&ZSTD_MAGIC.to_le_bytes()) {
        without_interrupts(|| unsafe {
            tarfs_image = TarfsImage {
                data: data.cast::<u8>(),
                size,
            };
        });
        return;
    }

    let content_size = match read_frame_content_size(&raw) {
        Ok(FrameContentSize::Known(uncompressed_size)) => uncompressed_size as usize,
        _ => {
            unsafe {
                printk(
                    KernelMessageType::Log,
                    c"TarFS".as_ptr(),
                    c"Error when reading content size (not critical)".as_ptr(),
                );
            }
            (size * 3) as usize
        }
    };

    let mut decoder = StreamingDecoder::new(&mut raw);

    let mut decompressed = Vec::with_capacity(content_size);
    match decoder.read_to_end(&mut decompressed) {
        Ok(_) => {}
        Err(_e) => unsafe {
            printk(
                KernelMessageType::Error,
                c"TarFS".as_ptr(),
                c"Error when decompressing filesystem!".as_ptr(),
            );
            return;
        },
    }

    decompressed.shrink_to_fit();

    let ptr = decompressed.as_ptr();
    let len = decompressed.len() as u64;

    core::mem::forget(decompressed);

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
}
