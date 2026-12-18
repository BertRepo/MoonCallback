///|
fn main {
  let inbox = @notify.Inbox::new(items=20000).unwrap()
  let total = Ref(0)
  let subscription = inbox
    .subscribe_typed(@notify.decode_u32_le, fn(value) {
      total.val += value
      true
    })
    .unwrap()
  let a = @fixture.start(inbox, subscription, 5000).unwrap()
  let b = @fixture.start(inbox, subscription, 5000).unwrap()
  a.join()
  b.join()
  while inbox.stats().unwrap().pending > 0UL {
    ignore(inbox.wait(100))
    ignore(inbox.drain(max_events=128))
  }
  let stats = inbox.stats().unwrap()
  println("MoonCallback: two native worker threads -> MoonBit owner")
  println(
    "accepted=\{stats.accepted} delivered=\{stats.delivered} discarded=\{stats.discarded} pending=\{stats.pending} rejected=\{stats.rejected}",
  )
  println("sum=\{total.val} expected=24995000")
  ignore(inbox.dispose())
  if stats.accepted != 10000UL ||
    stats.delivered != 10000UL ||
    stats.pending != 0UL ||
    stats.discarded != 0UL ||
    stats.rejected != 0UL ||
    total.val != 24995000 {
    abort("native delivery mismatch")
  }
}
