///|
extern "C" fn pause_ms(ms : Int32) -> Unit = "example_pause"

///|
test "owner cancellation removes queued data, deadlines and close settle pending requests" {
  let inbox = @notify.Inbox::new().unwrap()
  let (a, first) = double(inbox, 1)
  assert_true(join(first) == 0 && a.cancel() && !a.cancel())
  assert_true(a.result() is Cancelled && inbox.stats().unwrap().pending == 0UL)
  let (b, second) = double(inbox, 2, ms=5)
  assert_true(join(second) == 0)
  pause_ms(15)
  assert_true(inbox.drain() is Drained(1) && b.result() is TimedOut)
  let (c, third) = double(inbox, 3)
  inbox.close()
  ignore(join(third))
  assert_true(c.result() is Cancelled && inbox.dispose())
}

///|
test "deadline retires generation before a delayed producer can reply" {
  let inbox = @notify.Inbox::new(items=1).unwrap()
  let lease = inbox.acquire_lease().unwrap()
  let (old, (id, gen)) = @rpc.send(inbox, 5, fn(_, id, gen) { Some((id, gen)) }).unwrap()
  pause_ms(15)
  assert_true(old.result() is TimedOut && !old.cancel())
  let (fresh, worker) = double(inbox, 21)
  let delayed = start(lease.context().unwrap(), id, gen, 7)
  assert_true(join(delayed) == 6 && join(worker) == 0)
  assert_true(lease.release() && inbox.drain() is Drained(1))
  assert_true(fresh.result() is Succeeded(b"*") && inbox.dispose())
}

///|
test "worker waits for owner, owner cannot wait on itself" {
  let inbox = @notify.Inbox::new().unwrap()
  let (port, worker) = ask(inbox, 5000, fn(data) {
    if data == b"?" {
      b"!"
    } else {
      b""
    }
  })
  assert_true(inbox.wait(2000) == 1 && inbox.drain() is Drained(1))
  assert_true(join(worker) == 0)
  port.close()
  port.close()
  assert_true(inbox.dispose())
}

///|
test "expired worker skips stale handler and rejects late reply" {
  let inbox = @notify.Inbox::new().unwrap()
  let (port, worker) = ask(inbox, 10, fn(_) { abort("expired") })
  assert_true(join(worker) == 1)
  assert_true(inbox.drain() is Drained(1))
  port.close()
  let (slow, waiting) = ask(inbox, 100, fn(_) {
    pause_ms(150)
    b"!"
  })
  assert_true(inbox.wait(2000) == 1 && inbox.drain() is Drained(1))
  assert_true(join(waiting) == 1)
  slow.close()
  assert_true(inbox.dispose())
}

///|
extern "C" fn cancel_thread(worker : Worker) -> Bool = "example_cancel_thread"

///|
test "pthread cancellation invalidates the worker buffer and unlocks the port" {
  let inbox = @notify.Inbox::new().unwrap()
  let (port, worker) = ask(inbox, 5000, fn(_) { abort("cancelled") })
  assert_true(inbox.wait(2000) == 1 && cancel_thread(worker))
  assert_true(inbox.drain() is Drained(1))
  port.close()
  assert_true(inbox.dispose())
}

///|
test "disposing inbox before port close wakes retained worker" {
  let inbox = @notify.Inbox::new().unwrap()
  let (port, worker) = ask(inbox, 5000, fn(_) { abort("closed") })
  assert_true(inbox.wait(2000) == 1 && inbox.dispose())
  assert_true(join(worker) == 2)
  port.close()
}

///|
test "invalid timeout, failed startup and full queue never leave blocked workers" {
  let inbox = @notify.Inbox::new(items=1).unwrap()
  let failed : (@rpc.Port, Worker)? = @rpc.serve_once(inbox, fn(x) { x }, fn(
    _,
  ) {
    None
  })
  assert_true(
    failed is None && inbox.stats().unwrap().active_subscriptions == 0,
  )
  let (port, invalid) = ask(inbox, -1, fn(_) { abort("invalid") })
  assert_true(join(invalid) == 4)
  port.close()
  let (a, first) = double(inbox, 1)
  assert_true(join(first) == 0)
  let (full, worker) = ask(inbox, 5000, fn(_) { abort("full") })
  assert_true(join(worker) == 6)
  full.close()
  assert_true(a.cancel() && inbox.stats().unwrap().active_subscriptions == 0)
  assert_true(inbox.dispose())
}

///|
test "closing while blocked wakes worker and reclaims queued request" {
  let inbox = @notify.Inbox::new().unwrap()
  let (port, worker) = ask(inbox, 5000, fn(_) { abort("closed") })
  assert_true(inbox.wait(2000) == 1)
  port.close()
  assert_true(inbox.stats().unwrap().pending == 0UL && inbox.dispose())
  assert_true(join(worker) == 2)
}
