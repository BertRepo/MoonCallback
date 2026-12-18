///|
extern "C" fn transfer(ctx : @notify.Context, id : Int32, gen : Int32) -> Int32 = "nn_curl_transfer"

///|
fn verify(items : Int32) -> Unit {
  let inbox = @notify.Inbox::new(items~).unwrap()
  let events : Array[Bytes] = []
  let sub = inbox
    .subscribe(fn(data) {
      events.push(data)
      Delivered
    })
    .unwrap()
  // Join before draining so every progress update competes for the same slot.
  let completion = inbox.with_producer(sub, transfer).unwrap()
  let queued = inbox.stats().unwrap()
  ignore(inbox.drain())
  let stats = inbox.stats().unwrap()
  ignore(inbox.dispose())
  let expected_full = if items == 1 { 1 } else { 0 }
  if completion != expected_full ||
    queued.pending != items.to_uint64() ||
    stats.coalesced == 0UL ||
    stats.accepted != stats.coalesced + stats.delivered ||
    stats.rejected != expected_full.to_uint64() ||
    stats.pending != 0UL ||
    stats.delivered != items.to_uint64() ||
    events.length() != items ||
    @notify.decode_u32_le(events[0]) != Some(1048576) ||
    (items == 2 && events[1] != b"\x00") {
    abort("unexpected libcurl progress, completion or queue accounting")
  }
  let result = if items == 2 {
    "queued"
  } else {
    "full, joined worker confirmed success"
  }
  println(
    "libcurl file: bytes=1048576 coalesced=\{stats.coalesced} completion=\{result}",
  )
}

///|
fn main {
  verify(2)
  verify(1)
}
