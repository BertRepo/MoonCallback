///|
extern "C" fn transfer(
  ctx : @notify.Context,
  id : Int32,
  gen : Int32,
  prefer_final : Bool,
) -> Int32 = "mooncallback_curl_transfer"

///|
fn verify(items : Int32, prefer_final : Bool) -> Unit {
  let inbox = @notify.Inbox::new(items~).unwrap()
  let events : Array[Bytes] = []
  let sub = inbox
    .subscribe(fn(data) {
      events.push(data)
      Delivered
    })
    .unwrap()
  // Join before draining so every progress update competes for the same slot.
  let completion = inbox
    .with_producer(sub, fn(ctx, id, gen) {
      transfer(ctx, id, gen, prefer_final)
    })
    .unwrap()
  let queued = inbox.stats().unwrap()
  ignore(inbox.drain())
  let stats = inbox.stats().unwrap()
  ignore(inbox.dispose())
  let expected_full = if items == 1 && !prefer_final { 1 } else { 0 }
  if completion != expected_full ||
    queued.pending != items.to_uint64() ||
    stats.coalesced == 0UL ||
    stats.accepted != stats.coalesced + stats.delivered ||
    stats.rejected != expected_full.to_uint64() ||
    stats.pending != 0UL ||
    stats.delivered != items.to_uint64() ||
    events.length() != items ||
    (!prefer_final && @notify.decode_u32_le(events[0]) != Some(1048576)) ||
    (prefer_final && events != [b"\x00"]) ||
    (items == 2 && events[1] != b"\x00") {
    abort("unexpected libcurl progress, completion or queue accounting")
  }
  let result = if prefer_final {
    "replaced progress"
  } else if items == 2 {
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
  verify(2, false)
  verify(1, false)
  verify(1, true)
}
