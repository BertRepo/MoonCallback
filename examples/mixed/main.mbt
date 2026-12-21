///|
extern "C" fn burst(
  ctx : @notify.Context,
  id : Int32,
  generation : Int32,
  tick_id : Int32,
  tick_generation : Int32,
  count : Int32,
) -> Int32 = "mixed_burst"

///|
extern "C" fn schedule(
  ctx : @notify.Context,
  id : Int32,
  generation : Int32,
) -> Unit = "mixed_schedule"

///|
extern "C" fn iteration() -> Int32 = "mixed_iteration"

///|
fn main {
  // Four SDL codes leave one slot and four bytes for the GLib heartbeat.
  let inbox = @notify.Inbox::new(items=5, bytes=20, max_message=4).unwrap()
  let codes = Ref(0)
  let sdl = inbox
    .subscribe_limited(4, fn(data) {
      guard @notify.decode_u32_le(data) is Some(code) else {
        return DecodeError
      }
      if code != codes.val % 4 {
        abort("unexpected SDL code or order")
      }
      codes.val += 1
      Delivered
    })
    .unwrap()
  let old = inbox
    .subscribe(fn(_) { abort("cancelled GLib handler ran") })
    .unwrap()
  fn flood(tick : @notify.Subscription) -> Unit {
    let full = inbox
      .with_producer(sdl, fn(ctx, id, generation) {
        burst(ctx, id, generation, tick.id, tick.generation, 4096)
      })
      .unwrap()
    if full != 4092 || inbox.stats().unwrap().pending != 5UL {
      abort("SDL burst did not leave room for GLib")
    }
    guard inbox.drain(max_events=4) is Drained(4) else {
      abort("expected four SDL events before GLib")
    }
  }
  flood(old)
  // One tick is pending in the inbox and one still belongs to GLib.
  inbox.with_producer(old, schedule).unwrap()
  if !inbox.cancel_and_discard(old) || inbox.stats().unwrap().pending != 0UL {
    abort("pending tick survived cancellation")
  }
  let ticks = Ref(0)
  let current = inbox
    .subscribe(fn(data) {
      guard data == b"tick" else { return DecodeError }
      ticks.val += 1
      Delivered
    })
    .unwrap()
  if current.id != old.id || current.generation == old.generation {
    abort("expected a new generation on the same GLib subscription ID")
  }
  let late = iteration()
  if late != 6 { // MOONCALLBACK_CANCELLED
    abort("late GLib callback was not rejected after reconnect")
  }
  flood(current)
  ignore(inbox.drain())
  let stats = inbox.stats().unwrap()
  if codes.val != 8 ||
    ticks.val != 1 ||
    stats.discarded != 1UL ||
    stats.pending != 0UL ||
    stats.rejected != 8185UL {
    abort("mixed queue accounting mismatch")
  }
  ignore(inbox.dispose())
  println(
    "SDL2 delivered=\{codes.val} full=\{stats.rejected - 1UL} GLib ticks=\{ticks.val} discarded=\{stats.discarded} late_status=\{late}",
  )
}
