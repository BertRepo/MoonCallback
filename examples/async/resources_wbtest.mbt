///|
extern "C" fn resources() -> Int32 = "async_resources"

///|
async test "resources held by concurrent waits" {
  for n in [80, 512] {
    for shared in [false, true] {
      let before = resources()
      let inboxes = Array::makei(if shared { 1 } else { n }, _ => {
        @notify.Inbox::new().unwrap()
      })
      @async.with_task_group(group => {
        let mut started = 0
        let tasks = Array::makei(n, i => {
          group.spawn(() => {
            started += 1
            @bridge.wait(inboxes[i % inboxes.length()])
          })
        })
        @async.pause()
        assert_eq(started, n)
        let pending = resources()
        for inbox in inboxes {
          inbox.close()
        }
        for task in tasks {
          assert_true(task.wait() is QueueClosed)
        }
        for inbox in inboxes {
          ignore(inbox.dispose())
        }
        @async.sleep(20)
        let after = resources()
        println(
          "waits=\{n} inboxes=\{inboxes.length()} before=\{before} pending=\{pending} after=\{after}",
        )
        assert_true(before > 0 && pending > 0 && after > 0)
        if @async.platform is Linux {
          assert_eq(pending - before, inboxes.length() + 4)
          assert_eq(after, before)
        } else {
          // Allow for process-wide thread pool handles on Windows.
          assert_true(pending - before <= 2 * inboxes.length() + 64)
          assert_true(after - before <= 96)
        }
      })
    }
  }
}
