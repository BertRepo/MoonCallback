///|
#external
priv type Worker

///|
extern "C" fn start(ctx : @notify.Context, id : Int32, gen : Int32) -> Worker = "mooncallback_cpp_start"

///|
extern "C" fn finish(worker : Worker, fail : Bool) -> Int32 = "mooncallback_cpp_finish"

///|
fn main {
  let inbox = @notify.Inbox::new().unwrap()
  let received = []
  let collect = fn(data : Bytes) -> @notify.DispatchResult {
    received.push(data)
    Delivered
  }
  let sub = inbox.subscribe(collect).unwrap()
  let worker = inbox.with_producer(sub, start).unwrap()
  if finish(worker, false) != 0 {
    abort("worker post failed")
  }
  ignore(inbox.drain())
  if received != [b"C++"] {
    abort("source overwrite changed the payload")
  }
  let late = inbox.with_producer(sub, start).unwrap()
  if !inbox.cancel(sub) {
    abort("cancel failed")
  }
  let replacement = inbox.subscribe(collect).unwrap()
  if replacement.id != sub.id || replacement.generation == sub.generation {
    abort("slot was not reused with a new generation")
  }
  if finish(late, false) != 0 {
    abort("late post was not accepted")
  }
  ignore(inbox.drain())
  let stats = inbox.stats().unwrap()
  if received.length() != 1 || stats.discarded != 1UL {
    abort("stale event reached replacement")
  }
  let failing = inbox.with_producer(replacement, start).unwrap()
  if finish(failing, true) != -2 || inbox.wait(0) != 0 {
    abort("worker exception was not contained")
  }
  let last = inbox.with_producer(replacement, start).unwrap()
  if !inbox.dispose() || finish(last, false) != 3 {
    abort("expected MOONCALLBACK_CLOSED after dispose")
  }
  println(
    "C++17 std::thread: copy verified, stale discarded, exception caught, MOONCALLBACK_CLOSED after dispose",
  )
}
