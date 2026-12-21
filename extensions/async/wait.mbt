///|
#external
priv type Watch

///|
extern "C" fn watch(ctx : @notify.Context, pipe : @types.Fd) -> Watch = "mooncallback_async_watch"

///|
extern "C" fn failed(w : Watch) -> Bool = "mooncallback_async_failed"

///|
extern "C" fn unwatch(w : Watch) -> Unit = "mooncallback_async_unwatch"

///|
#derive(Debug)
pub suberror WatchError

///|
async fn wait_pending(inbox : @notify.Inbox) -> @notify.WaitResult {
  guard inbox.acquire_lease() is Some(lease) else {
    return inbox.wait_status(0)
  }
  defer ignore(lease.release())
  let buf = FixedArray::make(1, b'\x00')
  for ;; {
    let (reader, writer) = @pipe.pipe()
    defer reader.close()
    defer writer.close()
    let w = watch(lease.context().unwrap(), writer.fd())
    guard !failed(w) else { raise WatchError }
    defer unwatch(w)
    guard reader.read(buf) == 1 && buf[0] == b'\x01' else { raise WatchError }
    // Another consumer may already have drained the queue.
    match inbox.wait_status(0) {
      TimedOut => continue
      status => break status
    }
  }
}

///|
/// Wait on the owner thread without dispatching callbacks. Zero probes once,
/// negative waits indefinitely. Task cancellation and pipe errors propagate.
pub async fn wait(
  inbox : @notify.Inbox,
  timeout_ms~ : Int32 = -1,
) -> @notify.WaitResult {
  let status = inbox.wait_status(0)
  guard status is TimedOut && timeout_ms != 0 else { return status }
  if timeout_ms < 0 {
    wait_pending(inbox)
  } else {
    @runtime.with_timeout_opt(timeout_ms, () => wait_pending(inbox)).unwrap_or(
      status,
    )
  }
}

///|
#derive(Debug)
pub suberror AlreadyWaiting

///|
/// The owner loop must keep dispatching while this task is suspended.
pub async fn[T, E] wait_result(
  task : @notify.Task[T, E],
) -> @notify.TaskState[T, E] {
  let ready = @semaphore.Semaphore(1, initial_value=0)
  let signal = fn(_ : @notify.TaskState[T, E]) { ready.release() }
  guard task.on_complete(signal) else { raise AlreadyWaiting }
  defer ignore(task.remove_waiter(signal))
  ready.acquire()
  task.result()
}
