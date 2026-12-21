///|
#external
priv type Job

///|
extern "C" fn transfer(ctx : @notify.Context, id : Int32, gen : Int32) -> Bool = "pipeline_transfer"

///|
#borrow(data)
extern "C" fn stage(data : Bytes, size : Int32) -> Bool = "pipeline_stage"

///|
extern "C" fn start(ctx : @notify.Context, id : Int32, gen : Int32) -> Job = "mooncallback_ort_start"

///|
extern "C" fn done(job : Job) -> Bool = "mooncallback_ort_done"

///|
extern "C" fn stopped() -> Bool = "mooncallback_ort_stopped"

///|
extern "C" fn finish(job : Job) -> Int32 = "mooncallback_ort_finish"

///|
extern "C" fn fail() -> Unit = "mooncallback_ort_fail"

///|
#borrow(data)
extern "C" fn save(data : Bytes, size : Int32) -> Bool = "pipeline_save"

///|
fn run(inbox : @notify.Inbox) -> Bool {
  let size = 3 * 224 * 224 * 4
  let tensor = Buffer(capacity=size)
  let chunks = inbox
    .subscribe(fn(data) {
      tensor.write_bytesview(data)
      Delivered
    })
    .unwrap()
  let ok = inbox.with_producer(chunks, transfer).unwrap()
  ignore(inbox.drain())
  ignore(inbox.cancel(chunks))
  if !ok || tensor.length() != size || !stage(tensor.to_bytes(), size) {
    println(
      "transfer failed: expected \{size} bytes, received \{tensor.length()}",
    )
    return false
  }
  let result = inbox
    .subscribe_once(fn(data) {
      if save(data, data.length()) {
        Delivered
      } else {
        HandlerError
      }
    })
    .unwrap()
  let job = inbox.with_producer(result, start).unwrap()
  while !done(job) {
    ignore(inbox.wait(10))
  }
  // A stop request suppresses the database write even if ORT has already posted.
  let cancelled = stopped() && inbox.cancel(result)
  ignore(inbox.drain())
  let status = finish(job)
  let stats = inbox.stats().unwrap()
  println(
    "{\"cancelled\":\{cancelled},\"accepted\":\{stats.accepted},\"delivered\":\{stats.delivered},\"discarded\":\{stats.discarded},\"pending\":\{stats.pending},\"errors\":\{stats.handler_errors}}",
  )
  status == 0 &&
  stats.handler_errors == 0UL &&
  stats.rejected == 0UL &&
  stats.pending == 0UL &&
  stats.discarded == (if cancelled { 1UL } else { 0UL })
}

///|
fn main {
  let inbox = @notify.Inbox::new(items=128, bytes=1048576, max_message=65536).unwrap()
  let ok = run(inbox)
  if !inbox.dispose() || !ok {
    fail()
  }
}
