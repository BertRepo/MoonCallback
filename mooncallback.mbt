///|
// A token keeps only this fresh cell alive, never the Inbox or its handlers.
#derive(Debug)
struct InboxIdentity {
  marker : Ref[Bool]
}

///|
impl Eq for InboxIdentity with fn equal(self, other) {
  physical_equal(self.marker, other.marker)
}

///|
#derive(Eq, Debug)
pub struct Subscription {
  priv identity : InboxIdentity
  id : Int32
  generation : Int32
}

///|
#derive(Eq, Debug)
pub(all) enum DispatchResult {
  Delivered
  DecodeError
  HandlerError
}

///|
#derive(Eq, Debug)
pub enum DrainResult {
  Drained(Int32)
  Reentrant
  WrongThread
  Closed
}

///|
#derive(Debug)
pub struct Stats {
  active_subscriptions : Int32
  accepted : UInt64
  rejected : UInt64
  pending : UInt64
  pending_bytes : UInt64
  delivered : UInt64
  discarded : UInt64
  coalesced : UInt64
  decode_errors : UInt64
  handler_errors : UInt64
}

///|
priv enum Handler {
  Copy((Bytes) -> DispatchResult)
  View((Payload) -> DispatchResult)
}

///|
/// The length remains available after dispatch. Reads expire on return.
pub struct Payload {
  length : Int32
  priv source : Ref[Event?]
}

///|
pub fn Payload::get(self : Payload, index : Int32) -> Byte? {
  guard index >= 0 && index < self.length && self.source.val is Some(e) else {
    return None
  }
  Some(event_byte(e, index).to_byte())
}

///|
fn Event::slice(self : Event, offset : Int32, len : Int32) -> Bytes {
  let buffer = FixedArray::make(len, b'\x00')
  event_slice(self, offset, len, buffer)
  Bytes::from_array(buffer[:])
}

///|
pub fn Payload::copy(self : Payload, offset : Int32, len : Int32) -> Bytes? {
  guard offset >= 0 &&
    len >= 0 &&
    offset <= self.length - len &&
    self.source.val is Some(e) else {
    return None
  }
  Some(e.slice(offset, len))
}

///|
struct Slot {
  mut once : Bool
  generation : Int32
  mut handler : Handler?
}

///|
pub struct Inbox {
  priv identity : InboxIdentity
  priv context : Context
  priv fair : Bool
  priv caching : Bool
  priv slots : Array[Slot]
  priv free_ids : Array[Int32]
  priv mut active_count : Int32
  priv mut closed : Bool
  priv mut disposed : Bool
  priv mut draining : Bool
  priv mut delivered : UInt64
  priv mut discarded : UInt64
  priv mut decode_errors : UInt64
  priv mut handler_errors : UInt64
}

///|
pub fn Inbox::new(
  items~ : Int32 = 256,
  bytes~ : Int32 = 8388608,
  max_message~ : Int32 = 1048576,
  fair~ : Bool = false,
  cache_bytes~ : Int32 = 0,
) -> Inbox? {
  if cache_bytes < 0 {
    return None
  }
  let context = raw_create(items, bytes, max_message)
  if context_null(context) {
    return None
  }
  if cache_bytes > 0 {
    raw_cache(context, cache_bytes)
  }
  Some({
    fair,
    caching: cache_bytes > 0,
    context,
    identity: { marker: Ref(false), },
    slots: [],
    free_ids: [],
    active_count: 0,
    closed: false,
    disposed: false,
    draining: false,
    delivered: 0UL,
    discarded: 0UL,
    decode_errors: 0UL,
    handler_errors: 0UL,
  })
}

///|
pub fn Inbox::subscribe(
  self : Inbox,
  handler : (Bytes) -> DispatchResult,
) -> Subscription? {
  self.register(0, Copy(handler))
}

///|
/// Limit pending messages for this subscription. Both the subscription and the shared inbox limits apply.
pub fn Inbox::subscribe_limited(
  self : Inbox,
  max_pending : Int32,
  max_bytes~ : Int32 = 2147483647,
  handler : (Bytes) -> DispatchResult,
) -> Subscription? {
  if max_pending <= 0 || max_bytes <= 0 {
    return None
  }
  self.register(max_pending, Copy(handler), max_bytes~)
}

///|
pub fn Inbox::subscribe_view(
  self : Inbox,
  handler : (Payload) -> DispatchResult,
) -> Subscription? {
  self.register(0, View(handler))
}

///|
fn Inbox::register(
  self : Inbox,
  limit : Int32,
  handler : Handler,
  max_bytes~ : Int32 = 0,
) -> Subscription? {
  if self.closed {
    return None
  }
  let id = self.free_ids.last().unwrap_or(self.slots.length())
  let fresh = id == self.slots.length()
  let generation = if fresh { 1 } else { self.slots[id].generation + 1 }
  if !raw_register(self.context, id, generation, limit, max_bytes) {
    return None
  }
  let slot : Slot = { once: false, generation, handler: Some(handler), }
  if fresh {
    self.slots.push(slot)
  } else {
    ignore(self.free_ids.pop())
    self.slots[id] = slot
  }
  self.active_count += 1
  Some({ identity: self.identity, id, generation, })
}

///|
fn Inbox::retire(self : Inbox, id : Int32) -> Unit {
  let slot = self.slots[id]
  slot.handler = None
  self.active_count -= 1
  if slot.generation < 2147483647 {
    self.free_ids.push(id)
  }
}

///|
/// Expire before the first dispatch, including decoding or handler failure.
/// Use a separate subscription for progress on the same task.
pub fn Inbox::subscribe_once(
  self : Inbox,
  handler : (Bytes) -> DispatchResult,
) -> Subscription? {
  guard self.subscribe(handler) is Some(sub) else { return None }
  self.slots[sub.id].once = true
  Some(sub)
}

///|
pub fn[T] Inbox::subscribe_typed(
  self : Inbox,
  decode : (Bytes) -> T?,
  handler : (T) -> Bool,
) -> Subscription? {
  self.subscribe(fn(bytes) {
    match decode(bytes) {
      None => DecodeError
      Some(value) => if handler(value) { Delivered } else { HandlerError }
    }
  })
}

///|
fn Inbox::active(self : Inbox, subscription : Subscription) -> Bool {
  if self.closed ||
    self.identity != subscription.identity ||
    subscription.id < 0 ||
    subscription.id >= self.slots.length() {
    return false
  }
  let slot = self.slots[subscription.id]
  slot.generation == subscription.generation && slot.handler is Some(_)
}

///|
pub fn Inbox::cancel(self : Inbox, subscription : Subscription) -> Bool {
  if !self.active(subscription) {
    return false
  }
  self.retire(subscription.id)
  true
}

///|
/// Cancel and reclaim queued payloads for this generation in one scan.
/// Late posts for this generation return Cancelled without occupying space.
pub fn Inbox::cancel_and_discard(
  self : Inbox,
  subscription : Subscription,
) -> Bool {
  if !self.cancel(subscription) {
    return false
  }
  self.discarded += raw_discard(
    self.context,
    subscription.id,
    subscription.generation,
  )
  true
}

///|
// Owner convenience only: foreign producers use mooncallback_post and an acquired C lease.
pub fn Inbox::post(
  self : Inbox,
  subscription : Subscription,
  data : Bytes,
) -> Int32 {
  if self.identity != subscription.identity {
    return 4
  }
  if self.disposed {
    return 3
  }
  raw_post(
    self.context,
    subscription.id,
    subscription.generation,
    data,
    data.length(),
  )
}

///|
#derive(Eq, Debug)
pub enum PostResult {
  Accepted
  Full
  Oversize
  InboxClosed
  InvalidPayload
  OutOfMemory
  Cancelled
  UnknownStatus(Int32)
}

///|
/// Accepted means queued. Cancellation can still prevent delivery.
pub fn Inbox::try_post(
  self : Inbox,
  subscription : Subscription,
  data : Bytes,
) -> PostResult {
  post_result(self.post(subscription, data))
}

///|
/// Replace pending progress for this subscription. Ordinary posts stay FIFO.
/// A rejected update leaves the previous value queued.
pub fn Inbox::try_post_latest(
  self : Inbox,
  subscription : Subscription,
  data : Bytes,
) -> PostResult {
  self.post_update(subscription, data, raw_post_latest)
}

///|
/// Prefer normal FIFO delivery. If full, reclaim only this subscription's
/// pending progress. Check the result: the completion can still be rejected.
pub fn Inbox::try_post_final(
  self : Inbox,
  subscription : Subscription,
  data : Bytes,
) -> PostResult {
  self.post_update(subscription, data, raw_post_final)
}

///|
fn Inbox::post_update(
  self : Inbox,
  subscription : Subscription,
  data : Bytes,
  send : (Context, Int32, Int32, Bytes, Int32) -> Int32,
) -> PostResult {
  if self.identity != subscription.identity {
    return InvalidPayload
  }
  if self.disposed {
    return InboxClosed
  }
  post_result(
    send(
      self.context,
      subscription.id,
      subscription.generation,
      data,
      data.length(),
    ),
  )
}

///|
fn post_result(code : Int32) -> PostResult {
  match code {
    0 => Accepted
    1 => Full
    2 => Oversize
    3 => InboxClosed
    4 => InvalidPayload
    5 => OutOfMemory
    6 => Cancelled
    code => UnknownStatus(code)
  }
}

///|
#derive(Eq, Debug)
pub enum WaitResult {
  Ready
  TimedOut
  QueueClosed
  WaitError
}

///|
/// Diagnostic only. Do not pass MoonBit values between native threads.
pub fn Inbox::is_owner_thread(self : Inbox) -> Bool {
  !self.disposed && raw_owner(self.context)
}

///|
/// Ready takes precedence over native close while accepted data remains.
pub fn Inbox::wait_status(self : Inbox, timeout_ms : Int32) -> WaitResult {
  if self.disposed {
    return QueueClosed
  }
  match raw_wait(self.context, timeout_ms) {
    1 => Ready
    0 => TimedOut
    -1 => QueueClosed
    _ => WaitError
  }
}

///|
pub fn Inbox::wait(self : Inbox, timeout_ms : Int32) -> Int32 {
  match self.wait_status(timeout_ms) {
    Ready => 1
    QueueClosed => -1
    TimedOut | WaitError => 0
  }
}

///|
pub fn Inbox::stats(self : Inbox) -> Stats? {
  if self.disposed {
    return None
  }
  let native : FixedArray[UInt64] = FixedArray::make(5, 0UL)
  raw_snapshot(self.context, native)
  Some({
    active_subscriptions: self.active_count,
    accepted: native[0],
    rejected: native[1],
    pending: native[2],
    pending_bytes: native[3],
    delivered: self.delivered,
    discarded: self.discarded + native[4],
    coalesced: native[4],
    decode_errors: self.decode_errors,
    handler_errors: self.handler_errors,
  })
}

///|
// Cancels all subscriptions and discards pending. Safe inside a handler.
pub fn Inbox::close(self : Inbox) -> Unit {
  if self.closed {
    return
  }
  self.closed = true
  self.active_count = 0
  raw_close(self.context)
  for slot in self.slots {
    slot.handler = None
  }
  while true {
    let event = raw_pop(self.context)
    if event_null(event) {
      break
    }
    event_free(event)
    self.discarded += 1UL
  }
}

///|
// Must be called on owner; refuses release during an active drain.
pub fn Inbox::dispose(self : Inbox) -> Bool {
  if self.disposed {
    return true
  }
  if self.draining {
    return false
  }
  self.close()
  raw_release(self.context)
  self.disposed = true
  true
}

///|
fn Inbox::release_event(self : Inbox, event : Event) -> Unit {
  if self.caching {
    recycle(self.context, event)
  } else {
    event_free(event)
  }
}

///|
pub fn Inbox::drain(
  self : Inbox,
  max_events~ : Int32 = 256,
  max_bytes~ : Int32 = 1048576,
) -> DrainResult {
  if self.draining {
    return Reentrant
  }
  if self.closed {
    return Closed
  }
  if !self.is_owner_thread() {
    return WrongThread
  }
  self.draining = true
  let mut count = 0
  let mut bytes = 0
  // Soft byte budget: one event may exceed remaining bytes, ensuring progress.
  while count < max_events && bytes < max_bytes && !self.closed {
    let event = if self.fair {
      raw_pop_fair(self.context)
    } else {
      raw_pop(self.context)
    }
    if event_null(event) {
      break
    }
    let id = event_id(event)
    let generation = event_generation(event)
    let length = event_length(event)
    count += 1
    bytes = if length >= max_bytes - bytes { max_bytes } else { bytes + length }
    let handler = if id >= 0 &&
      id < self.slots.length() &&
      self.slots[id].generation == generation {
      self.slots[id].handler
    } else {
      None
    }
    match handler {
      None => {
        self.release_event(event)
        self.discarded += 1UL
      }
      Some(run) => {
        if self.slots[id].once {
          self.retire(id)
        }
        self.delivered += 1UL
        let result = match run {
          Copy(f) => {
            let data = event.slice(0, length)
            self.release_event(event)
            f(data)
          }
          View(f) => {
            let source = Ref(Some(event))
            let result = f({ length, source, })
            source.val = None
            self.release_event(event)
            result
          }
        }
        match result {
          Delivered => ()
          DecodeError => {
            self.delivered -= 1UL
            self.discarded += 1UL
            self.decode_errors += 1UL
          }
          HandlerError => self.handler_errors += 1UL
        }
      }
    }
  }
  self.draining = false
  Drained(count)
}

///|
// A shared MoonBit wrapper owns exactly one native reference.
pub struct Lease {
  priv context : Context
  priv mut released : Bool
}

///|
pub fn Inbox::acquire_lease(self : Inbox) -> Lease? {
  if self.closed || !raw_try_retain(self.context) {
    return None
  }
  Some({ context: self.context, released: false, })
}

///|
/// Acquiring the lease admits this start. A concurrent close after admission
/// may still cause the producer to receive MOONCALLBACK_CLOSED. The context
/// is borrowed until start returns. A producer must retain its own reference
/// before publishing the pointer to a worker or storing it beyond this call.
pub fn[T] Inbox::with_producer(
  self : Inbox,
  subscription : Subscription,
  start : (Context, Int32, Int32) -> T,
) -> T? {
  if !self.active(subscription) {
    return None
  }
  guard self.acquire_lease() is Some(lease) else { return None }
  defer ignore(lease.release())
  Some(start(lease.context, subscription.id, subscription.generation))
}

///|
// Borrow for extern integration only while this lease remains live. A native
// adapter that stores this pointer must retain its own reference before return.
pub fn Lease::context(self : Lease) -> Context? {
  if self.released {
    None
  } else {
    Some(self.context)
  }
}

///|
// Aliased wrappers share the released flag, so repeated release is safe.
pub fn Lease::release(self : Lease) -> Bool {
  if self.released {
    return false
  }
  self.released = true
  raw_release(self.context)
  true
}

///|
pub fn decode_u32_le(bytes : Bytes) -> Int32? {
  if bytes.length() != 4 {
    return None
  }
  Some(
    bytes[0].to_int() |
    (bytes[1].to_int() << 8) |
    (bytes[2].to_int() << 16) |
    (bytes[3].to_int() << 24),
  )
}

///|
/// Optional wire format: one tag byte followed by an arbitrary binary payload.
/// The view borrows the received Bytes without allocating a second payload.
pub fn decode_tagged(bytes : Bytes) -> (Byte, BytesView)? {
  if bytes.length() == 0 {
    None
  } else {
    Some((bytes[0], bytes[1:]))
  }
}
