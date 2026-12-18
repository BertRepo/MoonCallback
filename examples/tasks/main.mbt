///|
#external
priv type Task

///|
extern "C" fn start(
  ctx : @notify.Context,
  id : Int32,
  gen : Int32,
  divisor : Int32,
) -> Task = "mooncallback_tasks_start"

///|
extern "C" fn poll_task(task : Task) -> Int32 = "mooncallback_tasks_poll"

///|
extern "C" fn finish(task : Task) -> Int32 = "mooncallback_tasks_finish"

///|
fn decode(data : Bytes) -> Result[Int32, String]? {
  guard @notify.decode_tagged(data) is Some((tag, body)) && body.length() == 1 else {
    return None
  }
  match tag {
    0 => Some(Ok(body[0].to_int()))
    1 if body[0] == 0 => Some(Err("division by zero"))
    _ => None
  }
}

///|
fn main {
  let inbox = @notify.Inbox::new(items=1).unwrap()
  let results = []
  let subscriptions = []
  let tasks = []
  for (name, divisor) in [("A", 4), ("B", 2), ("C", 0), ("D", 5)] {
    let sub = inbox
      .subscribe_typed(decode, fn(result) {
        results.push((name, result))
        true
      })
      .unwrap()
    subscriptions.push(sub)
    tasks.push(
      inbox
      .with_producer(sub, fn(ctx, id, gen) { start(ctx, id, gen, divisor) })
      .unwrap(),
    )
  }
  // A stays gated while the owner processes B, C and D in a one-item inbox.
  let mut ok = true
  for i in [1, 2, 3, 0] {
    if (i == 3 && !inbox.cancel(subscriptions[i])) ||
      poll_task(tasks[i]) != 1 ||
      !(inbox.drain() is Drained(1)) {
      ok = false
      break
    }
  }
  for task in tasks {
    if finish(task) != 1 {
      ok = false
    }
  }
  let stats = inbox.stats().unwrap()
  if !inbox.dispose() ||
    !ok ||
    results != [("B", Ok(50)), ("C", Err("division by zero")), ("A", Ok(25))] ||
    stats.accepted != 4UL ||
    stats.delivered != 3UL ||
    stats.discarded != 1UL ||
    stats.rejected != 0UL ||
    stats.pending != 0UL ||
    stats.pending_bytes != 0UL ||
    stats.decode_errors != 0UL ||
    stats.handler_errors != 0UL {
    abort("unexpected poll, task result or queue accounting")
  }
  println("pthread + poll: \{@debug.to_string(results)}, D discarded")
}
