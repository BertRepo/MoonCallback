///|
#external
priv type Batch

///|
extern "C" fn start(ctx : @notify.Context, id : Int32, gen : Int32) -> Batch = "mooncallback_glib_start"

///|
extern "C" fn finish(batch : Batch) -> Int32 = "mooncallback_glib_finish"

///|
fn verify(items : Int32) -> Unit {
  // SHA-256 of the empty string, "abc", and "hello", in submission order.
  let expected = [
    b"e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855", b"ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad",
    b"2cf24dba5fb0a30e26e83b2ac5b9e29e1b161e5c1fa7425e73043362938b9824",
  ]
  let inbox = @notify.Inbox::new(items~).unwrap()
  let order = []
  let subscription = inbox
    .subscribe(fn(data) {
      guard data.length() == 65 else { return DecodeError }
      let i = data[64].to_int()
      guard i < expected.length() &&
        !order.contains(i) &&
        data[:64] == expected[i][:] else {
        return HandlerError
      }
      order.push(i)
      Delivered
    })
    .unwrap()
  let batch = inbox
    .with_producer(subscription, fn(ctx, id, gen) { start(ctx, id, gen) })
    .unwrap()
  // Every callback has freed its source before the owner reads any bytes.
  let full = finish(batch)
  ignore(inbox.drain())
  let stats = inbox.stats().unwrap()
  ignore(inbox.dispose())
  if full < 0 {
    abort("GLib startup, worker thread or post failed")
  }
  if order.length() != items ||
    order[0] != 1 ||
    full != expected.length() - items ||
    stats.rejected != full.to_uint64() ||
    stats.pending != 0UL {
    abort("unexpected SHA-256, task order or queue accounting")
  }
  println(
    "GLib GThreadPool SHA-256: order=\{@debug.to_string(order)} verified=\{items} full=\{full}",
  )
}

///|
fn main {
  verify(3)
  verify(1)
}
