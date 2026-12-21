///|
/// A task starts pending and retains its first terminal result.
#derive(Eq, Debug)
pub enum TaskState[T, E] {
  Pending
  Succeeded(T)
  Failed(E)
  Cancelled
  TimedOut
}

///|
/// Owner-thread state. Native producers must never retain this MoonBit value.
pub struct Task[T, E] {
  priv mut state : TaskState[T, E]
  priv mut waiter : ((TaskState[T, E]) -> Unit)?
  priv min_interval_ms : UInt64
  priv mut highest_sequence : UInt64?
  priv mut last_progress_ms : UInt64?
}

///|
pub fn[T, E] Task::new(min_interval_ms~ : UInt64 = 0UL) -> Task[T, E] {
  {
    state: Pending,
    waiter: None,
    min_interval_ms,
    highest_sequence: None,
    last_progress_ms: None,
  }
}

///|
/// Poll without consuming the result, even if the final notification failed.
pub fn[T, E] Task::result(self : Task[T, E]) -> TaskState[T, E] {
  self.state
}

///|
/// Register one pending waiter, or deliver a stored result immediately.
/// Returns false if another waiter is already registered.
pub fn[T, E] Task::on_complete(
  self : Task[T, E],
  callback : (TaskState[T, E]) -> Unit,
) -> Bool {
  if self.state is Pending {
    guard self.waiter is None else { return false }
    self.waiter = Some(callback)
  } else {
    callback(self.state)
  }
  true
}

///|
/// Remove only the pending registration made with this callback.
pub fn[T, E] Task::remove_waiter(
  self : Task[T, E],
  callback : (TaskState[T, E]) -> Unit,
) -> Bool {
  guard self.waiter is Some(current) && physical_equal(current, callback) else {
    return false
  }
  self.waiter = None
  true
}

///|
fn[T, E] Task::finish(self : Task[T, E], state : TaskState[T, E]) -> Bool {
  guard self.state is Pending else { return false }
  self.state = state
  if self.waiter is Some(callback) {
    self.waiter = None
    callback(state)
  }
  true
}

///|
pub fn[T, E] Task::succeed(self : Task[T, E], value : T) -> Bool {
  self.finish(Succeeded(value))
}

///|
pub fn[T, E] Task::fail(self : Task[T, E], error : E) -> Bool {
  self.finish(Failed(error))
}

///|
/// The caller remains responsible for stopping the native producer.
pub fn[T, E] Task::cancel(self : Task[T, E]) -> Bool {
  self.finish(Cancelled)
}

///|
/// Called by the owner when its deadline expires.
pub fn[T, E] Task::timeout(self : Task[T, E]) -> Bool {
  self.finish(TimedOut)
}

///|
/// Pass a strictly increasing business sequence and monotonic milliseconds.
/// Throttled updates advance the sequence but do not restart the interval.
pub fn[T, E] Task::accept_progress(
  self : Task[T, E],
  sequence~ : UInt64,
  now_ms~ : UInt64,
) -> Bool {
  guard self.state is Pending else { return false }
  if self.highest_sequence is Some(previous) && sequence <= previous {
    return false
  }
  self.highest_sequence = Some(sequence)
  if self.last_progress_ms is Some(last) &&
    (now_ms < last || now_ms - last < self.min_interval_ms) {
    return false
  }
  self.last_progress_ms = Some(now_ms)
  true
}
