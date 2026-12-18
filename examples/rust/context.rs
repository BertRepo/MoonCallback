use std::ffi::c_void;

// mooncallback.h, ABI v2. The opaque pointer never refers to a MoonBit object.
extern "C" {
    fn mooncallback_retain(ctx: *mut c_void);
    fn mooncallback_release(ctx: *mut c_void);
    fn mooncallback_post(
        ctx: *mut c_void,
        id: u32,
        generation: u32,
        data: *const u8,
        len: usize,
    ) -> i32;
}

pub struct Context(*mut c_void);

// SAFETY: mooncallback_post and mooncallback_release support foreign threads. We move one owned reference.
unsafe impl Send for Context {}

impl Context {
    /// # Safety
    /// The caller must keep its reference alive until retain returns.
    pub unsafe fn retain(borrowed: *mut c_void) -> Self {
        unsafe { mooncallback_retain(borrowed) };
        Self(borrowed)
    }

    pub fn post(&self, id: u32, generation: u32, data: &[u8]) -> i32 {
        // mooncallback_post copies the bytes before returning.
        unsafe { mooncallback_post(self.0, id, generation, data.as_ptr(), data.len()) }
    }
}

impl Drop for Context {
    fn drop(&mut self) {
        unsafe { mooncallback_release(self.0) }
    }
}
