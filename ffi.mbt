///|
#external
pub type Context

///|
#external
priv type Event

///|
extern "C" fn raw_create(a : Int32, b : Int32, c : Int32) -> Context = "nn_mb_create"

///|
extern "C" fn context_null(p : Context) -> Bool = "nn_is_null"

///|
extern "C" fn event_null(p : Event) -> Bool = "nn_is_null"

///|
extern "C" fn raw_close(p : Context) -> Unit = "nn_close"

///|
extern "C" fn raw_release(p : Context) -> Unit = "nn_release"

///|
extern "C" fn raw_pop(p : Context) -> Event = "nn_pop"

///|
extern "C" fn event_id(p : Event) -> Int32 = "nn_event_id"

///|
extern "C" fn event_generation(p : Event) -> Int32 = "nn_event_generation"

///|
extern "C" fn event_length(p : Event) -> Int32 = "nn_mb_length"

///|
#borrow(dest)
extern "C" fn event_copy(p : Event, dest : FixedArray[Byte]) -> Unit = "nn_mb_copy"

///|
extern "C" fn event_free(p : Event) -> Unit = "nn_event_free"

///|
#borrow(data)
extern "C" fn raw_snapshot(p : Context, data : FixedArray[UInt64]) -> Unit = "nn_mb_snapshot5"

///|
extern "C" fn raw_try_retain(p : Context) -> Bool = "nn_mb_try_retain"

///|
extern "C" fn raw_closed(p : Context) -> Bool = "nn_is_closed"

///|
extern "C" fn raw_wait(p : Context, ms : Int32) -> Int32 = "nn_wait"

///|
#borrow(data)
extern "C" fn raw_post(
  p : Context,
  id : Int32,
  generation : Int32,
  data : Bytes,
  len : Int32,
) -> Int32 = "nn_mb_post"

///|
#borrow(data)
extern "C" fn raw_post_latest(
  p : Context,
  id : Int32,
  generation : Int32,
  data : Bytes,
  len : Int32,
) -> Int32 = "nn_mb_post_latest"

///|
extern "C" fn raw_discard(
  p : Context,
  id : Int32,
  generation : Int32,
) -> UInt64 = "nn_mb_discard"

///|
#borrow(data)
extern "C" fn raw_post_final(
  p : Context,
  id : Int32,
  generation : Int32,
  data : Bytes,
  len : Int32,
) -> Int32 = "nn_mb_post_final"
