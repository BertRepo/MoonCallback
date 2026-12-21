///|
async test "timeout and poll leave a reusable inbox" {
  let inbox = @notify.Inbox::new().unwrap()
  defer ignore(inbox.dispose())
  let sub = inbox.subscribe(_ => Delivered).unwrap()
  assert_true(@async.wait(inbox, timeout_ms=0) is TimedOut)
  assert_true(@async.wait(inbox, timeout_ms=10) is TimedOut)
  assert_true(inbox.try_post(sub, b"one") is Accepted)
  assert_true(inbox.try_post(sub, b"two") is Accepted)
  assert_true(@async.wait(inbox, timeout_ms=0) is Ready)
  assert_true(inbox.drain(max_events=1) is Drained(1))
  assert_true(@async.wait(inbox) is Ready)
  assert_true(inbox.drain() is Drained(1))
}

///|
async test "cancel one idle wait without cancelling its peers" {
  let inbox = @notify.Inbox::new().unwrap()
  defer ignore(inbox.dispose())
  let sub = inbox.subscribe(_ => Delivered).unwrap()
  @runtime.with_task_group(group => {
    let mut cancelled = false
    let first = group.spawn(() => {
      let result = @runtime.handle_cancellation(() => @async.wait(inbox))
      cancelled = result is None
    })
    let second = group.spawn(() => @async.wait(inbox))
    let third = group.spawn(() => @async.wait(inbox))
    @runtime.pause()
    first.cancel()
    first.wait()
    assert_true(cancelled)
    assert_true(inbox.try_post(sub, b"ping") is Accepted)
    assert_true(second.wait() is Ready)
    assert_true(third.wait() is Ready)
    assert_true(inbox.drain() is Drained(1))
  })
}

///|
async test "close and dispose wake outstanding waits" {
  for dispose in [false, true] {
    let inbox = @notify.Inbox::new().unwrap()
    defer ignore(inbox.dispose())
    @runtime.with_task_group(group => {
      let waiter = group.spawn(() => @async.wait(inbox))
      @runtime.pause()
      if dispose {
        assert_true(inbox.dispose())
      } else {
        inbox.close()
      }
      assert_true(waiter.wait() is QueueClosed)
      assert_true(@async.wait(inbox, timeout_ms=0) is QueueClosed)
    })
  }
}

///|
async test "cancelling a signalled wait never consumes the message" {
  let inbox = @notify.Inbox::new().unwrap()
  defer ignore(inbox.dispose())
  let sub = inbox.subscribe(_ => Delivered).unwrap()
  for _ in 0..<100 {
    @runtime.with_task_group(group => {
      let task = group.spawn(() => @async.wait(inbox))
      @runtime.pause()
      assert_true(inbox.try_post(sub, b"ping") is Accepted)
      task.cancel()
    })
    assert_true(@async.wait(inbox, timeout_ms=0) is Ready)
    assert_true(inbox.drain() is Drained(1))
  }
  assert_true(@async.wait(inbox, timeout_ms=10) is TimedOut)
}

///|
async test "many independent inboxes can wait together" {
  let inboxes = Array::makei(80, _ => @notify.Inbox::new().unwrap())
  defer (for inbox in inboxes {
    ignore(inbox.dispose())
  })
  @runtime.with_task_group(group => {
    let tasks = inboxes.map(inbox => group.spawn(() => @async.wait(inbox)))
    @runtime.pause()
    for i, inbox in inboxes {
      if i % 2 == 0 {
        inbox.close()
      } else {
        let sub = inbox.subscribe(_ => Delivered).unwrap()
        assert_true(inbox.try_post(sub, b"data") is Accepted)
      }
    }
    for i, task in tasks {
      if i % 2 == 0 {
        assert_true(task.wait() is QueueClosed)
      } else {
        assert_true(task.wait() is Ready)
        assert_true(inboxes[i].drain() is Drained(1))
      }
    }
  })
}

///|
async test "cancelling the reader preserves queued wakes and ignores stale ones" {
  let first = @notify.Inbox::new().unwrap()
  defer ignore(first.dispose())
  let second = @notify.Inbox::new().unwrap()
  defer ignore(second.dispose())
  let a = first.subscribe(_ => Delivered).unwrap()
  let b = second.subscribe(_ => Delivered).unwrap()
  @runtime.with_timeout(10000, () => {
    for _ in 0..<100 {
      @runtime.with_task_group(group => {
        let reader = group.spawn(() => {
          @runtime.handle_cancellation(() => @async.wait(first))
        })
        let peer = group.spawn(() => @async.wait(second))
        @runtime.pause()
        assert_true(first.try_post(a, b"old") is Accepted)
        assert_true(second.try_post(b, b"peer") is Accepted)
        reader.cancel()
        ignore(reader.wait())
        assert_true(first.drain() is Drained(1))
        let next = group.spawn(() => @async.wait(first))
        @runtime.pause()
        assert_true(peer.wait() is Ready)
        assert_true(second.drain() is Drained(1))
        assert_true(next.try_wait() is None)
        assert_true(first.try_post(a, b"new") is Accepted)
        assert_true(next.wait() is Ready)
        assert_true(first.drain() is Drained(1))
      })
    }
  })
}

///|
async test "a drained signal rearms shared waits after reader timeout" {
  let inbox = @notify.Inbox::new().unwrap()
  defer ignore(inbox.dispose())
  let sub = inbox.subscribe(_ => Delivered).unwrap()
  @runtime.with_timeout(5000, () => {
    @runtime.with_task_group(group => {
      let first = group.spawn(() => @async.wait(inbox, timeout_ms=20))
      let peers = Array::makei(128, _ => group.spawn(() => @async.wait(inbox)))
      @runtime.pause()
      assert_true(inbox.try_post(sub, b"old") is Accepted)
      assert_true(inbox.drain() is Drained(1))
      assert_true(first.wait() is TimedOut)
      for peer in peers {
        assert_true(peer.try_wait() is None)
      }
      assert_true(inbox.try_post(sub, b"new") is Accepted)
      for peer in peers {
        assert_true(peer.wait() is Ready)
      }
      assert_true(inbox.drain() is Drained(1))
    })
  })
}

///|
async test "a cancelled result waiter leaves the task available" {
  let task : @notify.Task[Int32, String] = @notify.Task::new()
  @runtime.with_task_group(group => {
    let first = group.spawn(() => {
      @runtime.handle_cancellation(() => @async.wait_result(task))
    })
    @runtime.pause()
    first.cancel()
    assert_true(first.wait() is None)
    let second = group.spawn(() => @async.wait_result(task))
    @runtime.pause()
    assert_true(task.succeed(42))
    assert_true(second.wait() is Succeeded(42))
  })
  assert_true(@async.wait_result(task) is Succeeded(42))
}
