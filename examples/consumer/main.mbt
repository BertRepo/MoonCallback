///|
extern "C" fn sample(
  context : @notify.Context,
  id : Int32,
  generation : Int32,
) -> Int32 = "device_sample"

///|
fn main {
  let inbox = @notify.Inbox::new(items=2048).unwrap()
  let count = Ref(0)
  let sub = inbox
    .subscribe_typed(@notify.decode_u32_le, fn(n) {
      if n != count.val {
        abort("out-of-order sample")
      }
      count.val += 1
      true
    })
    .unwrap()
  let status = inbox.with_producer(sub, sample).unwrap()
  while inbox.wait(0) == 1 {
    ignore(inbox.drain(max_events=64))
  }
  ignore(inbox.dispose())
  if status != 0 || count.val != 2048 {
    abort("incomplete sample batch")
  }
  println("independent consumer: \{count.val} native notifications")
}
