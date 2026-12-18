use std::ffi::c_void;
use std::panic::catch_unwind;
use std::ptr;
use std::sync::mpsc;
use std::thread;

mod context;
use context::Context;

pub struct Worker {
    go: mpsc::Sender<()>,
    thread: thread::JoinHandle<i32>,
}

// SAFETY: with_producer lends a live context for the duration of this call.
#[no_mangle]
pub unsafe extern "C" fn mooncallback_rust_start(
    ctx: *mut c_void,
    id: u32,
    generation: u32,
) -> *mut Worker {
    catch_unwind(|| {
        let owned = Context::retain(ctx);
        let (go, ready) = mpsc::channel();
        let thread = thread::Builder::new().spawn(move || {
            // The owner can cancel or dispose before authorizing the post.
            if ready.recv().is_err() {
                return -1;
            }
            let mut source = *b"Rust\0post";
            let result = owned.post(id, generation, &source);
            source.fill(0);
            std::hint::black_box(&source);
            result
        });
        match thread {
            Ok(thread) => Box::into_raw(Box::new(Worker { go, thread })),
            Err(_) => ptr::null_mut(),
        }
    })
    .unwrap_or(ptr::null_mut())
}

// SAFETY: consume exactly once, including a null result from failed startup.
#[no_mangle]
pub unsafe extern "C" fn mooncallback_rust_finish(worker: *mut Worker) -> i32 {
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
