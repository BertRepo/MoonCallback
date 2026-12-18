///|
#external
priv type Job

///|
extern "C" fn start(
  context : @notify.Context,
  id : Int32,
  generation : Int32,
) -> Job = "mooncallback_ort_start"

///|
extern "C" fn done(job : Job) -> Bool = "mooncallback_ort_done"

///|
extern "C" fn stopped() -> Bool = "mooncallback_ort_stopped"

///|
#borrow(data)
extern "C" fn emit(data : Bytes, length : Int32) -> Unit = "mooncallback_ort_emit"

///|
extern "C" fn finish(job : Job) -> Int32 = "mooncallback_ort_finish"

///|
extern "C" fn fail_worker() -> Unit = "mooncallback_ort_fail"

///|
fn main {
  let inbox = @notify.Inbox::new().unwrap()
  let handled = Ref(false)
  let subscription = inbox
    .subscribe(fn(bytes) {
      // This closure runs only during the MoonBit owner's drain.
      emit(bytes, bytes.length())
      handled.val = true
      @notify.Delivered
    })
    .unwrap()
  let job = inbox
    .with_producer(subscription, fn(ctx, id, gen) { start(ctx, id, gen) })
    .unwrap()
  let mut cancelled = stopped() && inbox.cancel(subscription)
  // One result per worker. Wait for the callback to erase its source before drain.
  while !done(job) {
    ignore(inbox.wait(10))
    if !cancelled && stopped() {
      cancelled = inbox.cancel(subscription)
    }
  }
  if !cancelled && stopped() {
    cancelled = inbox.cancel(subscription)
  }
  ignore(inbox.drain())
  let status = finish(job)
  let stats = inbox.stats().unwrap()
  ignore(inbox.dispose())
  if status != 0 {
    fail_worker()
  }
  println(
    "{\"ownerHandled\":\{handled.val},\"cancelled\":\{cancelled},\"postResult\":\{status},\"accepted\":\{stats.accepted},\"rejected\":\{stats.rejected},\"pending\":\{stats.pending},\"delivered\":\{stats.delivered},\"discarded\":\{stats.discarded}}",
  )
}
