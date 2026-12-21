///|
extern "C" fn start(
  ctx : @notify.Context,
  id : Int32,
  generation : Int32,
) -> Int32 = "sqlite_samples_start"

///|
extern "C" fn join_reader() -> Int32 = "sqlite_samples_join"

///|
fn main {
  // Smaller than the first 32-row SQL page, forcing a partial post.
  let inbox = @notify.Inbox::new(items=8).unwrap()
  let seen = Ref(0)
  let sub = inbox
    .subscribe_typed(@notify.decode_u32_le, fn(sample) {
      seen.val += 1
      let seq = sample & 0xffff
      let mv = sample >> 16
      seq == seen.val && mv == 3000 + seq % 101
    })
    .unwrap()
  if inbox.with_producer(sub, start) != Some(0) {
    ignore(inbox.dispose())
    abort("cannot start SQLite reader")
  }
  let mut finished = false
  while true {
    match inbox.wait_status(5000) {
      Ready =>
        match inbox.drain(max_events=3, max_bytes=12) {
          Drained(n) if n > 0 && n <= 3 => continue
          _ => break
        }
      QueueClosed => {
        finished = true
        break
      }
      TimedOut | WaitError => break
    }
  }
  // On failure unblock a reader retrying a full inbox before joining it.
  if !finished {
    inbox.close()
  }
  let partial = join_reader()
  let stats = inbox.stats().unwrap()
  let disposed = inbox.dispose()
  if !finished ||
    !disposed ||
    partial <= 0 ||
    seen.val != 257 ||
    stats.accepted != 257UL ||
    stats.delivered != 257UL ||
    stats.pending != 0UL ||
    stats.handler_errors != 0UL ||
    stats.decode_errors != 0UL {
    abort(
      "SQLite stream failed or samples were lost, duplicated or out of order",
    )
  }
  println(
    "SQLite: samples=\{seen.val} partial_batches=\{partial} pending=\{stats.pending}",
  )
}
