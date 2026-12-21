///|
#external
pub type Context

///|
#external
priv type Event

///|
extern "C" fn raw_create(a : Int32, b : Int32, c : Int32) -> Context = "mooncallback_mb_create"

///|
extern "C" fn context_null(p : Context) -> Bool = "mooncallback_is_null"

///|
extern "C" fn event_null(p : Event) -> Bool = "mooncallback_is_null"

///|
extern "C" fn raw_close(p : Context) -> Unit = "mooncallback_close"

///|
extern "C" fn raw_release(p : Context) -> Unit = "mooncallback_release"

///|
extern "C" fn raw_pop_fair(p : Context) -> Event = "mooncallback_mb_pop_fair"

///|
extern "C" fn raw_pop(p : Context) -> Event = "mooncallback_pop"

///|
extern "C" fn event_id(p : Event) -> Int32 = "mooncallback_event_id"

///|
extern "C" fn event_generation(p : Event) -> Int32 = "mooncallback_event_generation"

///|
extern "C" fn event_length(p : Event) -> Int32 = "mooncallback_mb_length"

///|
#borrow(dest)
extern "C" fn event_slice(
  p : Event,
  offset : Int32,
  len : Int32,
  dest : FixedArray[Byte],
) -> Unit = "mooncallback_mb_slice"

///|
extern "C" fn event_byte(p : Event, offset : Int32) -> Int32 = "mooncallback_mb_byte"

///|
extern "C" fn raw_cache(p : Context, bytes : Int32) -> Unit = "mooncallback_mb_cache"

///|
extern "C" fn recycle(p : Context, e : Event) -> Unit = "mooncallback_recycle"

///|
extern "C" fn event_free(p : Event) -> Unit = "mooncallback_event_free"

///|
#borrow(data)
extern "C" fn raw_snapshot(p : Context, data : FixedArray[UInt64]) -> Unit = "mooncallback_mb_snapshot5"

///|
extern "C" fn raw_try_retain(p : Context) -> Bool = "mooncallback_mb_try_retain"

///|
extern "C" fn raw_wait(p : Context, ms : Int32) -> Int32 = "mooncallback_wait_status"

///|
extern "C" fn raw_owner(p : Context) -> Bool = "mooncallback_is_owner_thread"

///|
#borrow(data)
extern "C" fn raw_post(
  p : Context,
  id : Int32,
  generation : Int32,
  data : Bytes,
  len : Int32,
) -> Int32 = "mooncallback_mb_post"

///|
#borrow(data)
extern "C" fn raw_post_latest(
  p : Context,
  id : Int32,
  generation : Int32,
  data : Bytes,
  len : Int32,
) -> Int32 = "mooncallback_mb_post_latest"

///|
extern "C" fn raw_discard(
  p : Context,
  id : Int32,
  generation : Int32,
) -> UInt64 = "mooncallback_mb_discard"

///|
#borrow(data)
extern "C" fn raw_post_final(
  p : Context,
  id : Int32,
  generation : Int32,
  data : Bytes,
  len : Int32,
) -> Int32 = "mooncallback_mb_post_final"

///|
extern "C" fn raw_register(
  p : Context,
  id : Int32,
  generation : Int32,
  limit : Int32,
  bytes : Int32,
) -> Bool = "mooncallback_mb_register_limits"
