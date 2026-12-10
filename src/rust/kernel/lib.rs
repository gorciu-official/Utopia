// i was tired of writing .as_ptr()
#[macro_export]
macro_rules! klog {
    ($level:expr, $tag:literal, $msg:literal) => {
        unsafe {
            $crate::kernel::ffi::printk($level, $tag.as_ptr(), $msg.as_ptr());
        }
    };
}
