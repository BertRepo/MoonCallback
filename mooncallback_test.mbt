///|
test "subscriptions are scoped to their owning inbox" {
  let a = @mooncallback.Inbox::new().unwrap()
  let b = @mooncallback.Inbox::new().unwrap()
  let sa = a.subscribe(fn(_) { @mooncallback.Delivered }).unwrap()
  let hits = Ref(0)
  let sb = b
    .subscribe(fn(_) {
      hits.val += 1
      @mooncallback.Delivered
    })
    .unwrap()
  assert_eq(sa.id, sb.id)
  assert_eq(sa.generation, sb.generation)
  assert_true(sa != sb)
  assert_true(!b.cancel(sa))
  assert_eq(b.post(sa, b"wrong"), 4)
  assert_true(b.try_post(sa, b"wrong") is @mooncallback.InvalidPayload)
  let stats = b.stats().unwrap()
  assert_eq(stats.accepted, 0UL)
  assert_eq(stats.rejected, 0UL)
  assert_true(a.dispose())
  assert_eq(b.post(sa, b"old"), 4)
  assert_eq(b.post(sb, b"right"), 0)
  assert_true(b.drain() is @mooncallback.Drained(1))
  assert_eq(hits.val, 1)
  assert_true(b.cancel(sb))
  assert_true(b.try_post(sb, b"stale") is @mooncallback.Accepted)
  assert_true(b.drain() is @mooncallback.Drained(1))
  assert_eq(b.stats().unwrap().discarded, 1UL)
  assert_true(b.dispose())
}

///|
test "with_producer starts only for a live local subscription" {
  let a = @mooncallback.Inbox::new().unwrap()
  let b = @mooncallback.Inbox::new().unwrap()
  let sa = a.subscribe(fn(_) { @mooncallback.Delivered }).unwrap()
  let sb = b.subscribe(fn(_) { @mooncallback.Delivered }).unwrap()
  let calls = Ref(0)
  let start = fn(_ctx : @mooncallback.Context, id : Int32, generation : Int32) {
    calls.val += 1
    (id, generation)
  }
  assert_true(b.with_producer(sa, start) is None)
  assert_true(b.cancel(sb))
  assert_true(b.with_producer(sb, start) is None)
  let fresh = b.subscribe(fn(_) { @mooncallback.Delivered }).unwrap()
  assert_true(b.with_producer(sb, start) is None)
  assert_eq(b.with_producer(fresh, start), Some((fresh.id, fresh.generation)))
  b.close()
  assert_true(b.with_producer(fresh, start) is None)
  assert_true(b.dispose())
  assert_true(b.with_producer(fresh, start) is None)
  assert_eq(calls.val, 1)
  assert_true(a.dispose())
}

///|
extern "C" fn close_native(ctx : @mooncallback.Context) -> Unit = "mooncallback_close"

///|
test "native close stops new work but preserves accepted data" {
  let q = @mooncallback.Inbox::new().unwrap()
  defer ignore(q.dispose())
  let seen = []
  let sub = q
    .subscribe(fn(data) {
      seen.push(data)
      Delivered
    })
    .unwrap()
  let lease = q.acquire_lease().unwrap()
  defer ignore(lease.release())
  assert_true(q.try_post(sub, b"done") is Accepted)
  close_native(lease.context().unwrap())
  assert_eq(q.wait(0), 1)
  let started = Ref(false)
  let start = fn(_ : @mooncallback.Context, _ : Int32, _ : Int32) {
    started.val = true
  }
  assert_true(q.with_producer(sub, start) is None)
  assert_true(!started.val)
  assert_true(q.subscribe(fn(_) { Delivered }) is None)
  assert_true(q.acquire_lease() is None)
  assert_true(q.try_post(sub, b"late") is InboxClosed)
  assert_true(q.drain() is Drained(1))
  assert_eq(seen, [b"done"])
  assert_eq(q.wait(0), -1)
  assert_true(q.with_producer(sub, start) is None)
  assert_true(q.cancel(sub))
}

///|
test "progress replaces only progress and follows earlier completions" {
  let q = @mooncallback.Inbox::new(items=2, bytes=5).unwrap()
  defer ignore(q.dispose())
  let seen = []
  let s = q
    .subscribe(fn(b) {
      seen.push(b)
      @mooncallback.Delivered
    })
    .unwrap()
  assert_true(q.try_post_latest(s, b"1") is @mooncallback.Accepted)
  assert_true(q.try_post(s, b"ok") is @mooncallback.Accepted)
  assert_true(q.try_post_latest(s, b"100") is @mooncallback.Accepted)
  assert_true(q.try_post_latest(s, b"more") is @mooncallback.Full)
  let stats = q.stats().unwrap()
  assert_eq(stats.coalesced, 1UL)
  assert_eq(stats.pending_bytes, 5UL)
  assert_eq(stats.accepted, 3UL)
  assert_eq(stats.discarded, 1UL)
  assert_eq(stats.rejected, 1UL)
  assert_true(q.drain() is @mooncallback.Drained(2))
  assert_eq(seen, [b"ok", b"100"])
}

///|
test "cancel and discard frees slots immediately without touching a new generation" {
  let q = @mooncallback.Inbox::new(items=1, bytes=1).unwrap()
  defer ignore(q.dispose())
  let old = q.subscribe(fn(_) { abort("stale") }).unwrap()
  assert_true(q.try_post_latest(old, b"1") is @mooncallback.Accepted)
  assert_true(q.cancel_and_discard(old))
  assert_eq(q.wait(0), 0)
  let fresh = q.subscribe(fn(_) { @mooncallback.Delivered }).unwrap()
  assert_eq(old.id, fresh.id)
  assert_eq(q.post(old, b"x"), 6)
  assert_eq(q.wait(0), 0)
  assert_true(q.try_post_latest(fresh, b"2") is @mooncallback.Accepted)
  assert_true(!q.cancel_and_discard(old))
  assert_eq(q.wait(0), 1)
  assert_true(q.drain() is @mooncallback.Drained(1))
  let s = q.stats().unwrap()
  assert_eq(s.delivered, 1UL)
  assert_eq(s.discarded, 1UL)
  assert_eq(s.coalesced, 0UL)
}

///|
test "purge preserves other subscriptions and rejects foreign tokens" {
  let q = @mooncallback.Inbox::new(items=5, bytes=4).unwrap()
  defer ignore(q.dispose())
  let other = @mooncallback.Inbox::new().unwrap()
  defer ignore(other.dispose())
  let stale = q.subscribe(fn(_) { abort("cancelled") }).unwrap()
  let seen = []
  let keep = q
    .subscribe(fn(b) {
      seen.push(b)
      @mooncallback.Delivered
    })
    .unwrap()
  assert_true(other.try_post_latest(stale, b"") is @mooncallback.InvalidPayload)
  assert_true(!other.cancel_and_discard(stale))
  assert_eq(q.post(stale, b""), 0)
  assert_eq(q.post(keep, b"a"), 0)
  assert_true(q.try_post_latest(stale, b"xx") is @mooncallback.Accepted)
  assert_eq(q.post(keep, b"b"), 0)
  assert_eq(q.post(stale, b""), 0)
  assert_true(q.cancel_and_discard(stale))
  assert_eq(q.stats().unwrap().pending_bytes, 2UL)
  assert_eq(q.post(keep, b"cc"), 0)
  assert_eq(q.post(stale, b""), 6)
  assert_true(q.drain() is @mooncallback.Drained(3))
  assert_eq(seen, [b"a", b"b", b"cc"])
  assert_eq(q.stats().unwrap().discarded, 3UL)
  assert_eq(q.stats().unwrap().rejected, 1UL)
  assert_true(q.dispose())
  assert_true(!q.cancel_and_discard(keep))
  assert_true(q.try_post_latest(keep, b"") is @mooncallback.InboxClosed)
}

///|
test "a queued completion cannot reach the next registration" {
  let q = @mooncallback.Inbox::new().unwrap()
  let old = q.subscribe(fn(_) { abort("cancelled") }).unwrap()
  assert_true(q.try_post(old, b"result") is @mooncallback.Accepted)
  assert_true(q.cancel(old))
  let next = q.subscribe(fn(_) { abort("wrong registration") }).unwrap()
  assert_eq(next.id, old.id)
  assert_true(q.drain() is @mooncallback.Drained(1))
  assert_eq(q.stats().unwrap().discarded, 1UL)
  assert_true(q.dispose())
}

///|
test "completion can reclaim only its pending progress under pressure" {
  let q = @mooncallback.Inbox::new(items=2, bytes=5).unwrap()
  defer ignore(q.dispose())
  let seen = []
  let a = q
    .subscribe(fn(data) {
      seen.push(data)
      Delivered
    })
    .unwrap()
  let b = q
    .subscribe(fn(data) {
      seen.push(data)
      Delivered
    })
    .unwrap()
  assert_true(q.try_post_latest(a, b"1") is Accepted)
  assert_true(q.try_post(b, b"abc") is Accepted)
  assert_true(q.try_post_final(b, b"x") is Full)
  assert_true(q.try_post_final(a, b"xyz") is Full)
  assert_true(q.try_post_final(a, b"ok") is Accepted)
  assert_true(q.try_post_latest(a, b"2") is Full)
  assert_eq(q.stats().unwrap().pending_bytes, 5UL)
  assert_eq(q.stats().unwrap().coalesced, 1UL)
  assert_true(q.drain() is Drained(2))
  assert_eq(seen, [b"abc", b"ok"])
  assert_true(q.try_post_latest(a, b"3") is Accepted)
  assert_true(q.try_post_final(a, b"end") is Accepted)
  assert_true(q.drain() is Drained(2))
  assert_eq(seen, [b"abc", b"ok", b"3", b"end"])
}

///|
test "progress index isolates reused IDs and removes the right generation" {
  let q = @mooncallback.Inbox::new(items=2).unwrap()
  defer ignore(q.dispose())
  let old = q.subscribe(fn(_) { abort("stale") }).unwrap()
  assert_true(q.try_post_latest(old, b"old") is Accepted)
  assert_true(q.cancel(old))
  let seen = []
  let fresh = q
    .subscribe(fn(data) {
      seen.push(data)
      Delivered
    })
    .unwrap()
  assert_eq(old.id, fresh.id)
  assert_true(q.try_post_latest(fresh, b"new") is Accepted)
  assert_true(q.try_post_final(old, b"late") is Accepted)
  assert_true(q.try_post_latest(fresh, b"now") is Accepted)
  assert_true(q.drain() is Drained(2))
  assert_eq(seen, [b"now"])
  assert_eq(q.stats().unwrap().coalesced, 2UL)
  assert_true(q.try_post_latest(fresh, b"more") is Accepted)
  assert_true(q.cancel_and_discard(fresh))
  assert_eq(q.wait(0), 0)
}

///|
test "typed wait and active subscription counts survive native close" {
  let q = @mooncallback.Inbox::new().unwrap()
  assert_true(q.is_owner_thread())
  assert_true(q.wait_status(0) is TimedOut)
  let a = q.subscribe(fn(_) { Delivered }).unwrap()
  let b = q.subscribe(fn(_) { Delivered }).unwrap()
  assert_eq(q.stats().unwrap().active_subscriptions, 2)
  assert_true(q.cancel(a))
  assert_true(!q.cancel(a))
  assert_true(q.try_post(b, b"ok") is Accepted)
  let lease = q.acquire_lease().unwrap()
  close_native(lease.context().unwrap())
  assert_true(lease.release())
  assert_true(q.wait_status(0) is Ready)
  assert_eq(q.stats().unwrap().active_subscriptions, 1)
  assert_true(q.drain() is Drained(1))
  assert_true(q.wait_status(0) is QueueClosed)
  q.close()
  assert_eq(q.stats().unwrap().active_subscriptions, 0)
  assert_true(q.dispose())
  assert_true(q.wait_status(0) is QueueClosed)
  assert_true(!q.is_owner_thread())
}

///|
test "tagged events distinguish missing tags, empty payloads and binary data" {
  assert_true(@mooncallback.decode_tagged(b"") is None)
  let (tag, body) = @mooncallback.decode_tagged(b"\xff").unwrap()
  assert_eq(tag, b'\xff')
  assert_eq(body.length(), 0)
  let q = @mooncallback.Inbox::new().unwrap()
  defer ignore(q.dispose())
  let s = q
    .subscribe_typed(@mooncallback.decode_tagged, fn(event) {
      let (tag, payload) = event
      tag == b'\x01' &&
      payload.length() == 2 &&
      payload[0] == b'\x00' &&
      payload[1] == b'\xff'
    })
    .unwrap()
  assert_true(q.try_post(s, b"\x01\x00\xff") is Accepted)
  assert_true(q.drain() is Drained(1))
  assert_eq(q.stats().unwrap().handler_errors, 0UL)
}

///|
test "one-shot registration expires before callback and never consumes the next generation" {
  let q = @mooncallback.Inbox::new().unwrap()
  defer ignore(q.dispose())
  let seen = []
  let original = q
    .subscribe_once(fn(data) {
      seen.push(data)
      let next = q
        .subscribe(fn(value) {
          seen.push(value)
          Delivered
        })
        .unwrap()
      ignore(q.try_post(next, b"fresh"))
      ignore(q.try_post(next, b"again"))
      HandlerError
    })
    .unwrap()
  assert_true(q.try_post(original, b"first") is Accepted)
  assert_true(q.try_post(original, b"duplicate") is Accepted)
  assert_true(q.drain() is Drained(4))
  assert_eq(seen, [b"first", b"fresh", b"again"])
  assert_true(!q.cancel(original))
  let stats = q.stats().unwrap()
  assert_eq(stats.discarded, 1UL)
  assert_eq(stats.handler_errors, 1UL)
  assert_eq(stats.active_subscriptions, 1)
}

///|
test "a busy producer cannot take its neighbour's slot" {
  let q = @mooncallback.Inbox::new(items=2).unwrap()
  defer ignore(q.dispose())
  let seen = []
  let record = fn(data) {
    seen.push(data)
    @mooncallback.Delivered
  }
  assert_true(q.subscribe_limited(0, record) is None)
  let a = q.subscribe_limited(1, record).unwrap()
  let b = q.subscribe(record).unwrap()
  assert_true(q.try_post_latest(a, b"1") is Accepted)
  assert_true(q.try_post(a, b"overflow") is Full)
  assert_true(q.try_post_latest(a, b"2") is Accepted)
  assert_true(q.try_post_final(a, b"done") is Accepted)
  assert_true(q.try_post(b, b"read") is Accepted)
  assert_true(q.drain() is Drained(2))
  assert_eq(seen, [b"done", b"read"])
  assert_true(q.try_post(a, b"again") is Accepted)
  assert_true(q.cancel_and_discard(a))
  assert_true(q.try_post_latest(a, b"late") is Cancelled)
  assert_true(q.try_post_final(a, b"late") is Cancelled)
  assert_eq(q.stats().unwrap().pending, 0UL)
}

///|
test "borrowed payload expires before its node can be reused" {
  let q = @mooncallback.Inbox::new(cache_bytes=4096).unwrap()
  let saved : Ref[@mooncallback.Payload?] = Ref(None)
  let s = q
    .subscribe_view(view => {
      saved.val = Some(view)
      if view.get(-1) is None &&
        view.get(3) is None &&
        view.get(1) is Some(b'b') &&
        view.copy(1, 2) is Some(b"bc") &&
        view.copy(1, 2147483647) is None {
        @mooncallback.Delivered
      } else {
        @mooncallback.DecodeError
      }
    })
    .unwrap()
  assert_eq(q.post(s, b"abc"), 0)
  ignore(q.drain())
  let first = saved.val.unwrap()
  assert_eq(q.post(s, b"abc"), 0)
  ignore(q.drain())
  assert_true(first.get(0) is None)
  assert_eq(q.stats().unwrap().delivered, 2UL)
  assert_true(q.dispose())
  assert_true(saved.val.unwrap().copy(0, 0) is None)
}

///|
test "round robin survives drain budgets, cancellation and id reuse" {
  let q = @mooncallback.Inbox::new(fair=true).unwrap()
  let seen = []
  let add = fn(b : Bytes) {
    seen.push(b)
    @mooncallback.Delivered
  }
  let a = q.subscribe(add).unwrap()
  let b = q.subscribe(add).unwrap()
  let c = q.subscribe(add).unwrap()
  for v in [b"a", b"aa", b"aaa"] {
    assert_eq(q.post(a, v), 0)
  }
  assert_eq(q.post(b, b"b"), 0)
  assert_eq(q.post(c, b"c"), 0)
  ignore(q.drain(max_events=1))
  ignore(q.drain(max_bytes=1))
  ignore(q.cancel_and_discard(b))
  let d = q.subscribe(add).unwrap()
  assert_eq(q.post(d, b"d"), 0)
  ignore(q.drain())
  assert_eq(seen, [b"a", b"b", b"c", b"aa", b"d", b"aaa"])
  assert_true(q.dispose())
}

///|
test "byte quota charges replacements only for their net change" {
  let q = @mooncallback.Inbox::new(bytes=10, cache_bytes=1024).unwrap()
  let add = fn(_ : Bytes) { @mooncallback.Delivered }
  let a = q.subscribe_limited(8, add, max_bytes=5).unwrap()
  let b = q.subscribe(add).unwrap()
  assert_eq(q.post(a, b"123456"), 2)
  assert_eq(q.post(a, b"abc"), 0)
  assert_true(q.try_post_latest(a, b"12") is @mooncallback.Accepted)
  assert_true(q.try_post_latest(a, b"123") is @mooncallback.Full)
  assert_eq(q.post(a, b"a"), 1)
  assert_eq(q.post(b, b"12345"), 0)
  assert_true(q.try_post_final(a, b"1") is @mooncallback.Accepted)
  assert_eq(q.post(a, b"a"), 0)
  ignore(q.cancel_and_discard(a))
  let c = q.subscribe_limited(1, add, max_bytes=5).unwrap()
  assert_eq(q.post(c, b"12345"), 0)
  ignore(q.drain())
  assert_eq(q.post(c, b"12345"), 0)
  assert_true(q.dispose())
}

///|
test "new subscriptions cannot jump ahead of a waiting source" {
  let q = @mooncallback.Inbox::new(fair=true).unwrap()
  let seen = []
  let add = fn(b : Bytes) {
    seen.push(b)
    @mooncallback.Delivered
  }
  let a = q.subscribe(add).unwrap()
  assert_eq(q.post(a, b"a"), 0)
  assert_eq(q.post(a, b"aa"), 0)
  ignore(q.drain(max_events=1))
  let b = q.subscribe(add).unwrap()
  assert_eq(q.post(b, b"b"), 0)
  ignore(q.drain())
  assert_true(q.dispose())
  assert_eq(seen, [b"a", b"aa", b"b"])
}

///|
test "fair dispatch keeps each source contiguous across replacement and retirement" {
  let q = @mooncallback.Inbox::new(fair=true, cache_bytes=8192).unwrap()
  let seen = []
  let add = fn(b : Bytes) {
    seen.push(b)
    @mooncallback.Delivered
  }
  let a = q.subscribe_limited(3, add, max_bytes=6).unwrap()
  let b = q.subscribe(add).unwrap()
  let c = q.subscribe(add).unwrap()
  ignore(q.post(a, b"a"))
  ignore(q.post(b, b"b"))
  ignore(q.try_post_latest(a, b"x"))
  ignore(q.post(c, b"c"))
  ignore(q.post(a, b"aa"))
  ignore(q.post(b, b"bb"))
  assert_true(q.try_post_latest(a, b"xx") is @mooncallback.Accepted)
  assert_true(q.try_post_final(a, b"end") is @mooncallback.Accepted)
  ignore(q.drain(max_events=1))
  ignore(q.cancel_and_discard(b))
  let d = q.subscribe(add).unwrap()
  assert_eq(q.post(d, b"d"), 0)
  ignore(q.drain())
  assert_true(q.dispose())
  assert_eq(seen, [b"a", b"c", b"aa", b"d", b"end"])
}
