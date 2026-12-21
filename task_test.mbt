///|
test "task delivers the first result once and retains it for late readers" {
  let task : @mooncallback.Task[Int32, String] = @mooncallback.Task::new()
  assert_true(task.result() is Pending)
  let seen = []
  assert_true(
    task.on_complete(fn(result) {
      seen.push(result)
      ignore(task.cancel())
    }),
  )
  assert_false(task.on_complete(fn(result) { seen.push(result) }))
  assert_true(task.succeed(42))
  assert_false(task.succeed(43))
  assert_false(task.fail("late"))
  assert_false(task.timeout())
  assert_true(task.result() is Succeeded(42))
  assert_true(task.on_complete(fn(result) { seen.push(result) }))
  assert_eq(seen.length(), 2)
  assert_true(seen[0] is Succeeded(42))
  assert_true(seen[1] is Succeeded(42))
  assert_false(task.accept_progress(sequence=1UL, now_ms=1UL))
}

///|
test "failure cancellation and timeout reject late completion and progress" {
  let failed : @mooncallback.Task[Int32, String] = @mooncallback.Task::new()
  let cancelled : @mooncallback.Task[Int32, String] = @mooncallback.Task::new()
  let expired : @mooncallback.Task[Int32, String] = @mooncallback.Task::new()
  assert_true(failed.fail("offline"))
  assert_true(cancelled.cancel())
  assert_true(expired.timeout())
  for task in [failed, cancelled, expired] {
    assert_false(task.succeed(1))
    assert_false(task.cancel())
    assert_false(task.accept_progress(sequence=9UL, now_ms=100UL))
  }
  assert_true(failed.result() is Failed("offline"))
  assert_true(cancelled.result() is Cancelled)
  assert_true(expired.result() is TimedOut)
}

///|
test "business sequence and elapsed time independently gate progress" {
  let task : @mooncallback.Task[Int32, String] = @mooncallback.Task::new(
    min_interval_ms=10UL,
  )
  assert_true(task.accept_progress(sequence=0UL, now_ms=100UL))
  assert_false(task.accept_progress(sequence=1UL, now_ms=99UL))
  assert_false(task.accept_progress(sequence=4UL, now_ms=109UL))
  assert_false(task.accept_progress(sequence=3UL, now_ms=110UL))
  assert_false(task.accept_progress(sequence=4UL, now_ms=110UL))
  assert_true(task.accept_progress(sequence=5UL, now_ms=110UL))
}

///|
test "drain filters out-of-order progress and progress after completion" {
  let inbox = @mooncallback.Inbox::new().unwrap()
  defer ignore(inbox.dispose())
  let task : @mooncallback.Task[Int32, String] = @mooncallback.Task::new()
  let seen = []
  let progress = inbox
    .subscribe(fn(bytes) {
      guard bytes.length() == 1 else { return @mooncallback.DecodeError }
      let seq = bytes[0].to_uint64()
      if task.accept_progress(sequence=seq, now_ms=0UL) {
        seen.push(seq)
      }
      @mooncallback.Delivered
    })
    .unwrap()
  let done = inbox
    .subscribe_once(fn(_) {
      ignore(task.succeed(42))
      @mooncallback.Delivered
    })
    .unwrap()
  assert_true(inbox.try_post(progress, b"\x02") is Accepted)
  assert_true(inbox.try_post(progress, b"\x01") is Accepted)
  assert_true(inbox.try_post_final(done, b"done") is Accepted)
  assert_true(inbox.try_post(progress, b"\x03") is Accepted)
  assert_true(inbox.drain() is Drained(4))
  assert_eq(seen, [2UL])
  assert_true(task.result() is Succeeded(42))
}

///|
test "poll the stored result when another task fills the inbox" {
  let inbox = @mooncallback.Inbox::new(items=1).unwrap()
  defer ignore(inbox.dispose())
  let other = inbox.subscribe(fn(_) { @mooncallback.Delivered }).unwrap()
  let task : @mooncallback.Task[Int32, String] = @mooncallback.Task::new()
  // Stand in for a producer's queryable result slot on the owner thread.
  let stored : Ref[Int32?] = Ref(None)
  let poll = fn() {
    if stored.val is Some(value) {
      ignore(task.succeed(value))
    }
  }
  let done = inbox
    .subscribe_once(fn(_) {
      poll()
      @mooncallback.Delivered
    })
    .unwrap()
  let seen = []
  assert_true(task.on_complete(fn(result) { seen.push(result) }))
  assert_true(inbox.try_post(other, b"busy") is Accepted)
  stored.val = Some(42)
  let posted = inbox.try_post_final(done, b"done")
  assert_true(posted is Full)
  match posted {
    Accepted => ()
    _ => {
      poll()
      ignore(inbox.cancel(done))
    }
  }
  assert_true(task.result() is Succeeded(42))
  assert_true(inbox.drain() is Drained(1))
  poll()
  assert_eq(seen.length(), 1)
  assert_true(seen[0] is Succeeded(42))
}
