///|
#external
priv type Worker

///|
extern "C" fn start(
  ctx : @notify.Context,
  id : Int32,
  gen : Int32,
  input : Int32,
) -> Worker = "example_double"

///|
extern "C" fn join(worker : Worker) -> Int32 = "example_join"

///|
fn double(
  inbox : @notify.Inbox,
  n : Int32,
  ms~ : Int32 = 5000,
) -> (@rpc.Request, Worker) {
  @rpc.send(inbox, ms, fn(ctx, id, gen) { Some(start(ctx, id, gen, n)) }).unwrap()
}

///|
extern "C" fn launch(call : @rpc.Call, ms : Int32) -> Worker = "example_ask"

///|
fn ask(
  inbox : @notify.Inbox,
  ms : Int32,
  handler : (Bytes) -> Bytes,
) -> (@rpc.Port, Worker) {
  @rpc.serve_once(inbox, handler, fn(call) { Some(launch(call, ms)) }).unwrap()
}

///|
fn main {
  let inbox = @notify.Inbox::new().unwrap()
  let (a, first) = double(inbox, 7)
  let (b, second) = double(inbox, 21)
  guard a.result() is Pending && b.result() is Pending else {
    abort("early reply")
  }
  for _ in 0..<2 {
    guard inbox.wait(2000) == 1 && inbox.drain(max_events=1) is Drained(1) else {
      abort("missing response")
    }
  }
  guard join(first) == 0 && join(second) == 0 else { abort("post failed") }
  guard a.result() is Succeeded(b"\x0e") && b.result() is Succeeded(b"*") else {
    abort("wrong response")
  }
  let (port, worker) = ask(inbox, 5000, fn(data) {
    if data == b"?" {
      b"!"
    } else {
      b""
    }
  })
  guard inbox.wait(2000) == 1 && inbox.drain() is Drained(1) else {
    abort("missing request")
  }
  port.close()
  guard join(worker) == 0 && inbox.dispose() else {
    abort("worker did not receive reply")
  }
  println("7 -> 14, 21 -> 42, worker ? -> owner !")
}
