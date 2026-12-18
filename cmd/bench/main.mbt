///|
fn main {
  let q = @notify.Inbox::new().unwrap()
  let data = Bytes::make(65536, b'X')
  let sub = q
    .subscribe(fn(bytes) {
      if bytes.length() != data.length() || bytes[65535] != b'X' {
        abort("corrupt payload")
      }
      @notify.Delivered
    })
    .unwrap()
  for i = 0; i < 1024; i = i + 1 {
    if q.post(sub, data) != 0 {
      abort("post failed")
    }
    ignore(q.drain())
  }
  let delivered = q.stats().unwrap().delivered
  if delivered != 1024UL {
    abort("missing messages")
  }
  ignore(q.dispose())
  println("\{delivered} x 64 KiB")
  measure_callbacks()
}

///|
extern "C" fn begin_samples(
  ctx : @notify.Context,
  id : Int32,
  generation : Int32,
) -> Int32 = "mooncallback_bench_begin"

///|
#borrow(payload)
extern "C" fn record_sample(
  payload : Bytes,
  length : Int32,
  seq : Int32,
) -> Bool = "mooncallback_bench_record"

///|
extern "C" fn report_samples(retries : UInt64) -> Unit = "mooncallback_bench_report"

///|
fn measure_callbacks() -> Unit {
  let inbox = @notify.Inbox::new(items=256, bytes=4096, max_message=16).unwrap()
  defer ignore(inbox.dispose())
  let seen = Ref(0)
  let sub = inbox
    .subscribe(fn(payload) {
      if !record_sample(payload, payload.length(), seen.val) {
        abort("sample corrupted or out of order")
      }
      seen.val += 1
      Delivered
    })
    .unwrap()
  let expected = inbox.with_producer(sub, begin_samples).unwrap()
  if expected <= 0 {
    abort("producer start failed")
  }
  while seen.val < expected {
    if inbox.wait(5000) != 1 {
      abort("no sample for 5 seconds")
    }
    ignore(inbox.drain())
  }
  let stats = inbox.stats().unwrap()
  if stats.delivered != expected.to_uint64() ||
    stats.accepted != stats.delivered ||
    stats.pending != 0UL {
    abort("invalid callback counters")
  }
  report_samples(stats.rejected)
}
