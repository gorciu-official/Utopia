use core::ffi::{c_char, c_void};

#[allow(dead_code)]
#[repr(C)]
#[derive(Clone, Copy)]
pub enum KernelMessageType {
    Log = 0,     // KMT_LOG
    Error = 1,   // KMT_ERROR
    Warning = 2, // KMT_WARNING
    Debug = 3,   // KMT_DEBUG
                 // probably should include KMT_EXTRA_DEBUG in the future
}

#[repr(C)]
pub enum KeyboardKeyPressKind {
    Char = 0,
}

#[repr(C)]
pub struct KeyboardKeyPress {
    pub kind: KeyboardKeyPressKind,
    pub char: c_char,
}

#[allow(dead_code)]
unsafe extern "C" {
    pub fn phys_to_virt(phys: usize) -> usize;
    pub fn map_device_range(phys_start: u64, size: u64) -> *mut c_void;
    pub fn malloc(size: usize) -> *mut c_void;
    pub fn free(ptr: *mut c_void) -> ();
    pub fn malloc_aligned(alignment: u64, size: u64) -> *mut c_void;
    pub fn panic(msg: *const c_char, int_frame: *const c_void) -> i32;
    pub fn keyboard_handle_keypress(keypress: KeyboardKeyPress) -> i32;
    pub fn printk(message_type: KernelMessageType, module: *const c_char, fmt: *const c_char, ...);
}
