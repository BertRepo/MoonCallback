///|
async fn main {
  let inbox = @notify.Inbox::new().unwrap()
  defer ignore(inbox.dispose())
  let received = []
  let sub = inbox
    .subscribe(data => {
      received.push(data)
      Delivered
    })
    .unwrap()
  @async.with_task_group(group => {
    group.spawn_bg(() => {
      guard inbox.try_post(sub, b"ping") is Accepted else {
        abort("post failed")
      }
    })
    guard @bridge.wait(inbox, timeout_ms=5000) is Ready else {
      abort("wait failed")
    }
    guard inbox.drain() is Drained(1) else { abort("drain failed") }
  })
  guard received == [b"ping"] else { abort("wrong delivery") }
  println("moonbitlang/async: delivered ping")
}
