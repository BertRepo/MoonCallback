///|
test "typed post distinguishes capacity, message size and shutdown" {
  let q = @notify.Inbox::new(items=1, bytes=2, max_message=2).unwrap()
  let sub = q.subscribe(fn(_) { @notify.Delivered }).unwrap()
  assert_true(q.try_post(sub, b"abc") is @notify.Oversize)
  assert_true(q.try_post(sub, b"ab") is @notify.Accepted)
  assert_true(q.try_post(sub, b"") is @notify.Full)
  assert_true(q.drain() is @notify.Drained(1))
  assert_true(q.try_post(sub, b"") is @notify.Accepted)
  q.close()
  assert_true(q.try_post(sub, b"") is @notify.InboxClosed)
  assert_eq(q.stats().unwrap().rejected, 3UL)
  assert_true(q.dispose())
  assert_true(q.try_post(sub, b"") is @notify.InboxClosed)
}

///|
test "foreign workers copied payload and owner typed delivery" {
  let q = @notify.Inbox::new(items=20000).unwrap()
  let sum = Ref(0)
  let s = q
    .subscribe_typed(@notify.decode_u32_le, fn(n) {
      sum.val += n
      true
    })
    .unwrap()
  let a = @fixture.start(q, s, 5000).unwrap()
  let b = @fixture.start(q, s, 5000).unwrap()
  a.join()
  b.join()
  b.join()
  assert_eq(q.wait(0), 1)
  while q.stats().unwrap().pending > 0UL {
    ignore(q.drain(max_events=71))
  }
  assert_eq(sum.val, 24995000)
  let stats = q.stats().unwrap()
  assert_eq(stats.accepted, 10000UL)
  assert_eq(stats.delivered, 10000UL)
  assert_eq(stats.pending, 0UL)
  assert_eq(stats.discarded, 0UL)
  assert_eq(stats.rejected, 0UL)
  assert_true(q.dispose())
}

///|
test "cancel reuse generation and decoding errors" {
  let q = @notify.Inbox::new().unwrap()
  let s = q.subscribe(fn(_) { @notify.Delivered }).unwrap()
  assert_eq(q.post(s, b"old"), 0)
  assert_true(q.cancel(s))
  let called = Ref(0)
  let next = q
    .subscribe_typed(@notify.decode_u32_le, fn(_) {
      called.val += 1
      true
    })
    .unwrap()
  assert_eq(next.id, s.id)
  assert_true(next.generation != s.generation)
  assert_true(!q.cancel(s))
  assert_eq(q.post(next, b"bad"), 0)
  ignore(q.drain())
  assert_eq(called.val, 0)
  let stats = q.stats().unwrap()
  assert_eq(stats.discarded, 2UL)
  assert_eq(stats.decode_errors, 1UL)
  assert_true(q.dispose())
}

///|
test "byte item oversize budgets close reentry and producer lifetime" {
  let q = @notify.Inbox::new(items=2, bytes=4, max_message=4).unwrap()
  let called = Ref(0)
  let reentrant = Ref(false)
  let refused = Ref(false)
  let s = q
    .subscribe(fn(_) {
      called.val += 1
      reentrant.val = q.drain() is @notify.Reentrant
      refused.val = !q.dispose()
      q.close()
      @notify.Delivered
    })
    .unwrap()
  assert_eq(q.post(s, b"ab"), 0)
  assert_eq(q.post(s, b"cd"), 0)
  assert_eq(q.post(s, b""), 1)
  assert_eq(q.post(s, b"12345"), 2)
  assert_true(q.drain(max_events=0) is @notify.Drained(0))
  assert_true(q.drain() is @notify.Drained(1))
  assert_eq(called.val, 1)
  assert_true(reentrant.val)
  assert_true(refused.val)
  assert_eq(q.post(s, b"x"), 3)
  let stats = q.stats().unwrap()
  assert_eq(stats.accepted, 2UL)
  assert_eq(stats.delivered, 1UL)
  assert_eq(stats.discarded, 1UL)
  assert_eq(stats.rejected, 3UL)
  assert_eq(q.wait(0), -1)
  assert_true(q.dispose())
  let r = @notify.Inbox::new().unwrap()
  let t = r.subscribe(fn(_) { @notify.Delivered }).unwrap()
  let lease = r.acquire_lease().unwrap()
  let same_lease = lease
  let worker = @fixture.start(r, t, 100000).unwrap()
  assert_true(r.dispose())
  assert_true(r.acquire_lease() is None)
  assert_true(lease.context() is Some(_))
  assert_true(lease.release())
  assert_true(!same_lease.release())
  assert_true(same_lease.context() is None)
  worker.join()
}

///|
test "soft byte budget handler failures and handler-visible accounting" {
  assert_true(@notify.Inbox::new(items=0) is None)
  let q = @notify.Inbox::new(items=10, bytes=6, max_message=4).unwrap()
  let exact = Ref(true)
  let s = q
    .subscribe(fn(_) {
      let stats = q.stats().unwrap()
      exact.val = exact.val &&
        stats.accepted == stats.delivered + stats.discarded + stats.pending
      @notify.HandlerError
    })
    .unwrap()
  assert_eq(q.post(s, b"1234"), 0)
  assert_eq(q.post(s, b"567"), 1) // bytes full before item limit.
  assert_eq(q.post(s, b"ab"), 0)
  assert_true(q.drain(max_bytes=0) is @notify.Drained(0))
  assert_true(q.drain(max_bytes=1) is @notify.Drained(1)) // one overshoots for progress.
  assert_eq(q.stats().unwrap().pending_bytes, 2UL)
  assert_true(q.drain(max_events=1) is @notify.Drained(1))
  assert_true(exact.val)
  assert_eq(q.stats().unwrap().handler_errors, 2UL)
  assert_eq(q.stats().unwrap().delivered, 2UL)
  assert_true(q.dispose())
  assert_true(q.dispose())
  assert_true(q.stats() is None)
  assert_true(q.subscribe(fn(_) { @notify.Delivered }) is None)
}

///|
test "payload survives drain and slot reuse respects the byte budget" {
  let q = @notify.Inbox::new().unwrap()
  let seen : Array[Bytes] = []
  let old = q.subscribe(fn(_) { abort("cancelled") }).unwrap()
  let large = Bytes::make(1048576, b'X')
  assert_eq(q.post(old, large), 0)
  assert_true(q.cancel(old))
  let sub = q
    .subscribe(fn(data) {
      seen.push(data)
      @notify.Delivered
    })
    .unwrap()
  for data in [b"", b"\x00\xff\x01", large] {
    assert_eq(q.post(sub, data), 0)
  }
  assert_true(q.drain(max_bytes=1) is @notify.Drained(1))
  assert_eq(q.stats().unwrap().discarded, 1UL)
  assert_true(q.drain() is @notify.Drained(3))
  assert_true(q.dispose())
  assert_eq(seen[0], b"")
  assert_eq(seen[1], b"\x00\xff\x01")
  assert_true(seen[2] == large)
}

///|
test "handler can cancel following queued notification" {
  let q = @notify.Inbox::new().unwrap()
  let late = q.subscribe(fn(_) { @notify.Delivered }).unwrap()
  let first = q
    .subscribe(fn(_) {
      ignore(q.cancel(late))
      @notify.Delivered
    })
    .unwrap()
  ignore(q.post(first, b""))
  ignore(q.post(late, b""))
  assert_true(q.drain() is @notify.Drained(2))
  assert_eq(q.stats().unwrap().delivered, 1UL)
  assert_eq(q.stats().unwrap().discarded, 1UL)
  assert_true(q.dispose())
}

///|
test "a worker cannot start on a token from a disposed inbox" {
  let a = @notify.Inbox::new().unwrap()
  let old = a.subscribe(fn(_) { @notify.Delivered }).unwrap()
  assert_true(a.dispose())
  let b = @notify.Inbox::new().unwrap()
  let fresh = b.subscribe(fn(_) { abort("foreign token") }).unwrap()
  assert_eq(old.id, fresh.id)
  assert_true(@fixture.start(b, old, 1) is None)
  assert_eq(b.wait(0), 0)
  assert_true(b.dispose())
}

///|
test "closing during decoding finishes only the current dispatch" {
  let q = @notify.Inbox::new(bytes=2, max_message=4).unwrap()
  let hits = Ref(0)
  let s = q
    .subscribe_typed(
      fn(data) {
        q.close()
        Some(data)
      },
      fn(_) {
        hits.val += 1
        true
      },
    )
    .unwrap()
  assert_true(q.try_post(s, b"abc") is @notify.Oversize)
  assert_true(q.try_post(s, b"a") is @notify.Accepted)
  assert_true(q.try_post(s, b"b") is @notify.Accepted)
  assert_true(q.drain() is @notify.Drained(1))
  assert_eq(hits.val, 1)
  assert_eq(q.stats().unwrap().discarded, 1UL)
  assert_true(q.dispose())
}
