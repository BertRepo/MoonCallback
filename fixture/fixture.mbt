///|
#external
priv type Handle

///|
extern "C" fn start_raw(
  context : @notify.Context,
  id : Int32,
  generation : Int32,
  count : Int32,
) -> Handle = "mooncallback_fixture_start"

///|
extern "C" fn is_null(handle : Handle) -> Bool = "mooncallback_is_null"

///|
extern "C" fn join_raw(handle : Handle) -> Unit = "mooncallback_fixture_join"

///|
pub struct Worker {
  priv handle : Handle
  priv mut joined : Bool
}

///|
pub fn start(
  inbox : @notify.Inbox,
  subscription : @notify.Subscription,
  count : Int32,
) -> Worker? {
  let handle = match
    inbox.with_producer(subscription, fn(ctx, id, generation) {
      start_raw(ctx, id, generation, count)
    }) {
    None => return None
    Some(handle) => handle
  }
  if is_null(handle) {
    None
  } else {
    Some({ handle, joined: false, })
  }
}

///|
pub fn Worker::join(self : Worker) -> Unit {
  if !self.joined {
    join_raw(self.handle)
    self.joined = true
  }
}
