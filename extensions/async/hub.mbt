///|
#external
priv type Hub

///|
#external
priv type Watch

///|
extern "C" fn open_hub() -> Hub = "mooncallback_async_open"

///|
extern "C" fn invalid(h : Hub) -> Bool = "mooncallback_async_failed"

///|
extern "C" fn close_hub(h : Hub) -> Unit = "mooncallback_async_close"

///|
extern "C" fn key(ctx : @notify.Context) -> Int64 = "mooncallback_async_key"

///|
extern "C" fn watch(h : Hub, ctx : @notify.Context, id : Int64) -> Watch = "mooncallback_async_watch"

///|
extern "C" fn failed(w : Watch) -> Bool = "mooncallback_async_failed"

///|
extern "C" fn unwatch(h : Hub, w : Watch) -> Unit = "mooncallback_async_unwatch"

///|
extern "C" fn take(h : Hub, pipe : @types.Fd) -> Int64 = "mooncallback_async_take"

///|
extern "C" fn disarm(h : Hub) -> Unit = "mooncallback_async_disarm"

///|
priv struct Waiter {
  wake : @semaphore.Semaphore
  mut reader : Bool
}

///|
priv struct Registration {
  key : Int64
  id : Int64
  watch : Watch
  waiters : Map[Int64, Waiter]
  mut done : Bool
  mut error : Bool
}

///|
priv struct Loop {
  hub : Hub
  by_key : Map[Int64, Registration]
  by_id : Map[Int64, Registration]
  mut users : Int32
  mut serial : Int64
  mut pipe : (@pipe.PipeRead, @pipe.PipeWrite)?
}

///|
// Only the single-threaded async runtime touches these maps.
let current : Ref[Loop?] = Ref(None)

///|
fn get_loop() -> Loop raise {
  if current.val is Some(loop_) {
    return loop_
  }
  let hub = open_hub()
  guard !invalid(hub) else { raise WatchError }
  let loop_ : Loop = {
    hub,
    by_key: {},
    by_id: {},
    users: 0,
    serial: 1L,
    pipe: None,
  }
  current.val = Some(loop_)
  loop_
}

///|
fn Loop::drop_pipe(self : Loop) -> Unit {
  if self.pipe is Some((reader, writer)) {
    disarm(self.hub)
    writer.close()
    reader.close()
    self.pipe = None
  }
}

///|
fn Loop::remove(self : Loop, reg : Registration) -> Unit {
  unwatch(self.hub, reg.watch)
  self.by_key.remove(reg.key)
  self.by_id.remove(reg.id)
  reg.done = true
}

///|
async fn Loop::read_until(self : Loop, target : Registration) -> Unit {
  let (reader, writer) = match self.pipe {
    Some(pipe) => pipe
    None => {
      let pipe = @pipe.pipe()
      self.pipe = Some(pipe)
      pipe
    }
  }
  let buf = FixedArray::make(1, b'\x00')
  while !target.done {
    // Taking the last completion and arming the next read use the same lock
    // as the producer. A cancelled read may already have consumed the byte.
    let id = take(self.hub, writer.fd())
    if id == 0 {
      let mut received = false
      defer (if !received { self.drop_pipe() })
      guard reader.read(buf) == 1 else { raise WatchError }
      received = true
    } else {
      guard id != -1 else { raise WatchError }
      guard self.by_id.get(if id < 0 { -id } else { id }) is Some(reg) else {
        continue
      }
      self.remove(reg)
      reg.error = id < 0
      for _, waiter in reg.waiters {
        if !waiter.reader {
          waiter.wake.release()
        }
      }
    }
  }
}

///|
async fn wait_signal(ctx : @notify.Context) -> Unit {
  let loop_ = get_loop()
  loop_.users += 1
  defer {
    loop_.users -= 1
    if loop_.users == 0 {
      loop_.drop_pipe()
      close_hub(loop_.hub)
      current.val = None
    }
  }
  loop_.serial += 1
  let id = loop_.serial
  let k = key(ctx)
  let waiter = {
    wake: @semaphore.Semaphore(1, initial_value=0),
    reader: loop_.by_id.is_empty(),
  }
  let reg = match loop_.by_key.get(k) {
    Some(reg) => reg
    None => {
      let w = watch(loop_.hub, ctx, id)
      guard !failed(w) else { raise WatchError }
      let reg = {
        key: k,
        id,
        watch: w,
        waiters: {},
        done: false,
        error: false,
      }
      loop_.by_key[k] = reg
      loop_.by_id[id] = reg
      reg
    }
  }
  reg.waiters[id] = waiter
  defer {
    reg.waiters.remove(id)
    if !reg.done && reg.waiters.is_empty() {
      loop_.remove(reg)
    }
    if waiter.reader && loop_.by_id.values().next() is Some(next) {
      let successor = next.waiters.values().next().unwrap()
      successor.reader = true
      successor.wake.release()
    }
  }
  if !waiter.reader {
    waiter.wake.acquire()
  }
  if waiter.reader {
    loop_.read_until(reg)
  }
  if reg.error {
    raise WatchError
  }
}
