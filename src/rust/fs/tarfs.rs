use alloc::boxed::Box;
use alloc::vec;
use core::ffi::c_void;
use core::slice;
use structured_zstd::decoding::{FrameContentSize, StreamingDecoder, read_frame_content_size};
use structured_zstd::io::Read;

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

const ZSTD_MAGIC: u32 = 0xFD_2F_B5_28;

#[unsafe(no_mangle)]
extern "C" fn tarfs_set_image(data: *const c_void, size: u64) {
    if data.is_null() || size == 0 {
        klog!(
            KernelMessageType::Error,
            c"TarFS",
            c"given tarfs is corrupted"
        );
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

    match read_frame_content_size(&raw) {
        Ok(FrameContentSize::Known(uncompressed_size)) => {
            let len = uncompressed_size as usize;
            let mut buf = vec![0u8; len].into_boxed_slice();
            let mut decoder = StreamingDecoder::new(&mut raw);

            if decoder.read_exact(&mut buf).is_err() {
                klog!(
                    KernelMessageType::Error,
                    c"TarFS",
                    c"Error when decompressing initramfs"
                );
                return;
            }

            let ptr = Box::into_raw(buf);
            without_interrupts(|| unsafe {
                tarfs_image = TarfsImage {
                    data: ptr.cast::<u8>(),
                    size: ptr.len() as u64,
                };
            });
        }
        Ok(FrameContentSize::Unknown) => {
            #[cfg(not(CONFIG_ALLOW_UNKNOWN_SIZE))]
            panic!(
                "Error when reading initramfs content size (content size unknown, unknown size not supported)"
            );

            #[cfg(CONFIG_ALLOW_UNKNOWN_SIZE)]
            {
                klog!(
                    KernelMessageType::Log,
                    c"TarFS",
                    c"Error when reading initramfs content size (not critical)"
                );
                let mut decoder = StreamingDecoder::new(&mut raw);
                let mut decompressed = vec::Vec::with_capacity((size as usize).saturating_mul(3));

                if decoder.read_to_end(&mut decompressed).is_err() {
                    klog!(
                        KernelMessageType::Error,
                        c"TarFS",
                        c"Error when decompressing initramfs"
                    );
                    return;
                }

                let ptr = Box::into_raw(decompressed.into_boxed_slice());
                without_interrupts(|| unsafe {
                    tarfs_image = TarfsImage {
                        data: ptr.cast::<u8>(),
                        size: ptr.len() as u64,
                    };
                });
            }
        }
        Err(_) => panic!("error when reading initramfs content size"),
    };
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
