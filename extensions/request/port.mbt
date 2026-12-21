///|
#external
pub type Call

///|
extern "C" fn new_call(ctx : @notify.Context, id : Int32, gen : Int32) -> Call = "mooncallback_call_new"

///|
extern "C" fn valid(call : Call) -> Bool = "mooncallback_call_valid"

///|
extern "C" fn pending(call : Call) -> Bool = "mooncallback_call_pending"

///|
#borrow(data)
extern "C" fn reply(call : Call, data : Bytes, len : Int32) -> Unit = "mooncallback_call_reply"

///|
extern "C" fn close_call(call : Call) -> Unit = "mooncallback_call_close"

///|
pub struct Port {
  priv inbox : @notify.Inbox
  priv sub : @notify.Subscription
  priv current : Ref[Call?]
}

///|
/// Always close on the owner, including after timeout. Safe inside the handler.
pub fn Port::close(self : Port) -> Unit {
  if self.current.val is Some(call) {
    self.current.val = None
    close_call(call)
    ignore(self.inbox.cancel_and_discard(self.sub))
  }
}

///|
/// Admit one worker request. The launcher borrows Call and must retain it
/// before publishing it to another thread. Only the owner runs handle.
pub fn[T] serve_once(
  inbox : @notify.Inbox,
  handle : (Bytes) -> Bytes,
  start : (Call) -> T?,
) -> (Port, T)? {
  guard inbox.is_owner_thread() else { return None }
  let current : Ref[Call?] = Ref(None)
  guard inbox.subscribe_once(fn(data) {
      if current.val is Some(call) && pending(call) {
        let response = handle(data)
        if current.val is Some(_) {
          reply(call, response, response.length())
        }
      }
      Delivered
    })
    is Some(sub) else {
    return None
  }
  guard inbox.with_producer(sub, new_call) is Some(call) && valid(call) else {
    ignore(inbox.cancel_and_discard(sub))
    return None
  }
  current.val = Some(call)
  let port = { inbox, sub, current, }
  guard start(call) is Some(worker) else {
    port.close()
    return None
  }
  Some((port, worker))
}
