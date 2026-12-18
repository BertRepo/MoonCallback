///|
#external
priv type Session

///|
extern "C" fn start(
  context : @notify.Context,
  id : Int32,
  generation : Int32,
  count : Int32,
) -> Session = "mooncallback_sdl_start"

///|
extern "C" fn is_null(session : Session) -> Bool = "mooncallback_is_null"

///|
extern "C" fn finish(session : Session) -> Int32 = "mooncallback_sdl_finish"

///|
fn push(
  inbox : @notify.Inbox,
  subscription : @notify.Subscription,
  count : Int32,
) -> Int32 {
  let session = inbox
    .with_producer(subscription, fn(ctx, id, gen) { start(ctx, id, gen, count) })
    .unwrap()
  if is_null(session) {
    abort("SDL init/thread failed")
  }
  // Join before drain so every source buffer has already been overwritten.
  finish(session)
}

///|
fn main {
  let inbox = @notify.Inbox::new(items=1000).unwrap()
  let old = inbox.subscribe(fn(_) { abort("cancelled handler ran") }).unwrap()
  if push(inbox, old, 1) != 0 ||
    inbox.stats().unwrap().pending != 1UL ||
    !inbox.cancel(old) {
    abort("expected one queued SDL event before cancellation")
  }
  let count = Ref(0)
  let sum = Ref(0)
  let subscription = inbox
    .subscribe_typed(@notify.decode_u32_le, fn(code) {
      if code != count.val {
        abort("SDL payload changed or arrived out of order")
      }
      count.val += 1
      sum.val += code
      true
    })
    .unwrap()
  if subscription.id != old.id || subscription.generation == old.generation {
    abort("expected subscription ID reuse with a new generation")
  }
  ignore(inbox.drain())
  if count.val != 0 || inbox.stats().unwrap().discarded != 1UL {
    abort("stale SDL event reached replacement")
  }
  // One extra event must report MOONCALLBACK_FULL without waiting for owner progress.
  if push(inbox, subscription, 1001) != 1 {
    abort("expected SDL producer to report MOONCALLBACK_FULL")
  }
  ignore(inbox.drain(max_events=1000))
  let stats = inbox.stats().unwrap()
  if count.val != 1000 ||
    sum.val != 499500 ||
    stats.rejected != 1UL ||
    stats.pending != 0UL {
    abort("SDL adapter mismatch")
  }
  println(
    "SDL2 foreign EventWatch -> owner pump: delivered=\{count.val} sum=\{sum.val}",
  )
  println(
    "SDL2 source overwritten, ID reused: discarded=\{stats.discarded} rejected=\{stats.rejected}",
  )
  ignore(inbox.dispose())
}
