///|
#external
priv type Worker

///|
extern "C" fn start(ctx : @notify.Context, id : Int32, gen : Int32) -> Worker = "mooncallback_rust_start"

///|
extern "C" fn finish(worker : Worker) -> Int32 = "mooncallback_rust_finish"

///|
fn main {
  let inbox = @notify.Inbox::new(items=2).unwrap()
  let old = inbox.subscribe(fn(_) { abort("cancelled handler ran") }).unwrap()
  let stale = inbox.with_producer(old, start).unwrap()
  if !inbox.cancel(old) {
    abort("cancel failed")
  }
  let received = []
  let current = inbox
    .subscribe(fn(data) {
      received.push(data)
      Delivered
    })
    .unwrap()
  if current.id != old.id || current.generation == old.generation {
    abort("expected slot reuse with a fresh generation")
  }
  let active = inbox.with_producer(current, start).unwrap()
  // Both source buffers have been overwritten and dropped before drain.
  let stale_status = finish(stale)
  let active_status = finish(active)
  if stale_status != 0 || active_status != 0 || !(inbox.drain() is Drained(2)) {
    abort("expected two accepted Rust posts")
  }
  let stats = inbox.stats().unwrap()
  if stats.discarded != 1UL ||
    stats.delivered != 1UL ||
    received.length() != 1 ||
    received[0] != b"Rust\x00post" {
    abort("unexpected generation or copied payload")
  }
  let late = inbox.with_producer(current, start).unwrap()
  let disposed = inbox.dispose()
  let late_status = finish(late)
  if !disposed || late_status != 3 {
    abort("expected MOONCALLBACK_CLOSED after dispose")
  }
  println("Rust std::thread: copied=1 discarded=1 closed=1")
}
