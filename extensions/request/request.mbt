///|
extern "C" fn now_ns() -> UInt64 = "mooncallback_request_now"

///|
pub struct Request {
  priv inbox : @notify.Inbox
  priv sub : @notify.Subscription
  priv deadline : UInt64
  priv task : @notify.Task[Bytes, Unit]
}

///|
/// Start a nonblocking producer. None means startup failed. The returned
/// producer handle stays with the caller for stopping and joining.
pub fn[T] send(
  inbox : @notify.Inbox,
  timeout_ms : Int32,
  start : (@notify.Context, Int32, Int32) -> T?,
) -> (Request, T)? {
  guard timeout_ms > 0 && inbox.is_owner_thread() else { return None }
  let deadline = now_ns() + timeout_ms.to_uint64() * 1000000UL
  let task : @notify.Task[Bytes, Unit] = @notify.Task::new()
  guard inbox.subscribe_once(fn(data) {
      if now_ns() >= deadline {
        ignore(task.timeout())
      } else {
        ignore(task.succeed(data))
      }
      Delivered
    })
    is Some(sub) else {
    return None
  }
  guard inbox.with_producer(sub, start) is Some(Some(worker)) else {
    ignore(inbox.cancel_and_discard(sub))
    return None
  }
  Some(({ inbox, sub, deadline, task, }, worker))
}

///|
/// Poll on the owner to expire an unanswered request even when no events arrive.
pub fn Request::result(self : Request) -> @notify.TaskState[Bytes, Unit] {
  if self.task.result() is Pending {
    if self.inbox.wait_status(0) is QueueClosed {
      ignore(self.task.cancel())
    } else if now_ns() >= self.deadline {
      ignore(self.inbox.cancel_and_discard(self.sub))
      ignore(self.task.timeout())
    }
  }
  self.task.result()
}

///|
pub fn Request::cancel(self : Request) -> Bool {
  guard self.result() is Pending else { return false }
  ignore(self.inbox.cancel_and_discard(self.sub))
  self.task.cancel()
}
