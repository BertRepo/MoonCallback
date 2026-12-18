///|
extern "C" fn watch(ctx : @notify.Context) -> Int32 = "mooncallback_async_watch"

///|
extern "C" fn cancel_watch(fd : Int32) -> Int32 = "mooncallback_async_cancel"

///|
async fn arm(
  inbox : @notify.Inbox,
  sub : @notify.Subscription,
) -> @raw_fd.RawFd {
  let fd = inbox.with_producer(sub, (ctx, _, _) => watch(ctx)).unwrap()
  guard fd >= 0 else { abort("cannot start readiness watcher") }
  @raw_fd.RawFd(fd)
}

///|
async fn wait_ready(socket : @raw_fd.RawFd) -> Unit {
  let buf = FixedArray::make(1, b'\x00')
  let result = @async.handle_cancellation(() => socket.read(buf))
  guard result is Some(n) else {
    // Wait for the worker's acknowledgement after it releases its context.
    guard cancel_watch(socket.fd) == 0 else { abort("cannot stop watcher") }
    @async.protect_from_cancel(() => {
      guard socket.read(buf) == 1 else { abort("missing cancellation ack") }
    })
    return
  }
  guard n == 1 && buf[0] == b'\x01' else { abort("readiness failed") }
}

///|
async fn main {
  let inbox = @notify.Inbox::new().unwrap()
  defer ignore(inbox.dispose())
  let received = []
  let sub = inbox
    .subscribe(data => {
      received.push(data)
      Delivered
    })
    .unwrap()
  {
    let idle = arm(inbox, sub)
    defer idle.close()
    let mut cancelled = false
    @async.with_task_group(group => {
      let waiter = group.spawn(() => {
        wait_ready(idle)
        cancelled = @async.is_being_cancelled()
      })
      @async.pause()
      waiter.cancel()
    })
    guard cancelled else { abort("idle watcher was not cancelled") }
  }
  for close in [false, true] {
    let socket = arm(inbox, sub)
    defer socket.close()
    @async.with_task_group(group => {
      let mut waiting = false
      group.spawn_bg(() => {
        guard waiting else { abort("producer ran before read") }
        if close {
          inbox.close()
        } else {
          guard inbox.try_post(sub, b"ping") is Accepted else {
            abort("post failed")
          }
        }
      })
      waiting = true
      wait_ready(socket)
      waiting = false
    })
    match (close, inbox.drain()) {
      (false, Drained(1)) | (true, Closed) => ()
      _ => abort("unexpected wakeup")
    }
  }
  guard received == [b"ping"] else { abort("wrong delivery") }
  println(
    "moonbitlang/async: cancelled idle wait, sibling posted, delivered ping, close woke waiter",
  )
}
