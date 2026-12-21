//! Single-owner queue backed by the installed MoonCallback ABI v2 static library.
use std::ffi::{c_int, c_void};
use std::ptr::NonNull;

extern "C" {
    fn mooncallback_create(items: usize, bytes: usize, max_message: usize) -> *mut c_void;
    fn mooncallback_retain(ctx: *mut c_void);
    fn mooncallback_release(ctx: *mut c_void);
    fn mooncallback_close(ctx: *mut c_void);
    fn mooncallback_post(
        ctx: *mut c_void,
        id: u32,
        generation: u32,
        data: *const u8,
        len: usize,
    ) -> c_int;
    fn mooncallback_pop(ctx: *mut c_void) -> *mut c_void;
    fn mooncallback_event_id(event: *mut c_void) -> u32;
    fn mooncallback_event_generation(event: *mut c_void) -> u32;
    fn mooncallback_event_data(event: *mut c_void) -> *const u8;
    fn mooncallback_event_length(event: *mut c_void) -> usize;
    fn mooncallback_event_free(event: *mut c_void);
}

/// Stays on the creating thread. Dropping the queue closes it to remaining senders.
pub struct Queue(NonNull<c_void>);
pub struct Sender(NonNull<c_void>);
pub struct Event(NonNull<c_void>);

// SAFETY: each sender owns a retained reference. C synchronizes post and release.
unsafe impl Send for Sender {}

#[derive(Debug, PartialEq, Eq)]
pub enum PostError {
    Full,
    Oversize,
    Closed,
    Invalid,
    NoMemory,
    Cancelled,
    Unknown(c_int),
}

impl Queue {
    /// Returns None for zero limits or native initialization failure.
    pub fn new(items: usize, bytes: usize, max_message: usize) -> Option<Self> {
        NonNull::new(unsafe { mooncallback_create(items, bytes, max_message) }).map(Self)
    }

    pub fn sender(&self) -> Sender {
        unsafe { mooncallback_retain(self.0.as_ptr()) };
        Sender(self.0)
    }

    /// Stop new posts while keeping queued events readable.
    pub fn close(&self) {
        unsafe { mooncallback_close(self.0.as_ptr()) }
    }

    pub fn pop(&mut self) -> Option<Event> {
        NonNull::new(unsafe { mooncallback_pop(self.0.as_ptr()) }).map(Event)
    }
}

impl Sender {
    /// The native queue copies the bytes before returning success.
    pub fn post(&self, id: u32, generation: u32, data: &[u8]) -> Result<(), PostError> {
        let result = unsafe {
            mooncallback_post(self.0.as_ptr(), id, generation, data.as_ptr(), data.len())
        };
        Err(match result {
            0 => return Ok(()),
            1 => PostError::Full,
            2 => PostError::Oversize,
            3 => PostError::Closed,
            4 => PostError::Invalid,
            5 => PostError::NoMemory,
            6 => PostError::Cancelled,
            code => PostError::Unknown(code),
        })
    }
}

impl Event {
    pub fn id(&self) -> u32 {
        unsafe { mooncallback_event_id(self.0.as_ptr()) }
    }

    pub fn generation(&self) -> u32 {
        unsafe { mooncallback_event_generation(self.0.as_ptr()) }
    }

    pub fn data(&self) -> &[u8] {
        let ptr = self.0.as_ptr();
        // SAFETY: pop transfers an immutable allocation to Event until Drop.
        // Only Rust slices can enter this queue, so length fits in isize.
        unsafe {
            std::slice::from_raw_parts(mooncallback_event_data(ptr), mooncallback_event_length(ptr))
        }
    }
}

impl Drop for Event {
    fn drop(&mut self) {
        unsafe { mooncallback_event_free(self.0.as_ptr()) }
    }
}

impl Drop for Queue {
    fn drop(&mut self) {
        self.close();
        unsafe { mooncallback_release(self.0.as_ptr()) }
    }
}

impl Drop for Sender {
    fn drop(&mut self) {
        unsafe { mooncallback_release(self.0.as_ptr()) }
    }
}
