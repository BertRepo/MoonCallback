use std::ffi::c_void;
use std::panic::catch_unwind;
use std::ptr;
use std::sync::mpsc;
use std::thread;

// mooncallback.h, ABI v1. The opaque pointer never refers to a MoonBit object.
extern "C" {
    fn nn_retain(ctx: *mut c_void);
    fn nn_release(ctx: *mut c_void);
    fn nn_post(ctx: *mut c_void, id: u32, generation: u32, data: *const u8, len: usize) -> i32;
}

struct Context(*mut c_void);

// SAFETY: nn_post and nn_release support foreign threads. We move one owned reference.
unsafe impl Send for Context {}

impl Drop for Context {
    fn drop(&mut self) {
        unsafe { nn_release(self.0) }
    }
}

impl Context {
    fn post(&self, id: u32, generation: u32) -> i32 {
        let mut source = *b"Rust\0post";
        let result = unsafe { nn_post(self.0, id, generation, source.as_ptr(), source.len()) };
        source.fill(0);
        std::hint::black_box(&source);
        result
    }
}

pub struct Worker {
    go: mpsc::Sender<()>,
    thread: thread::JoinHandle<i32>,
}

// SAFETY: with_producer lends a live context for the duration of this call.
#[no_mangle]
pub unsafe extern "C" fn nn_rust_start(ctx: *mut c_void, id: u32, generation: u32) -> *mut Worker {
    catch_unwind(|| {
        nn_retain(ctx);
        let owned = Context(ctx);
        let (go, ready) = mpsc::channel();
        let thread = thread::spawn(move || {
            // The owner can cancel or dispose before authorizing the post.
            if ready.recv().is_err() {
                return -1;
            }
            owned.post(id, generation)
        });
        Box::into_raw(Box::new(Worker { go, thread }))
    })
    .unwrap_or(ptr::null_mut())
}

// SAFETY: consume exactly once, including a null result from failed startup.
#[no_mangle]
pub unsafe extern "C" fn nn_rust_finish(worker: *mut Worker) -> i32 {
    // The handle is consumed, so no caller can reuse it after a panic.
    catch_unwind(std::panic::AssertUnwindSafe(move || {
        if worker.is_null() {
            return -1;
        }
        let Worker { go, thread } = *Box::from_raw(worker);
        let _ = go.send(());
        thread.join().unwrap_or(-1)
    }))
    .unwrap_or(-1)
}
