# MoonCallback

A bounded queue for MoonBit Native. C, C++ and Rust workers post bytes. The MoonBit thread that owns the inbox calls `drain()` to run handlers.

[中文](README.md) · [Examples](https://github.com/BertRepo/MoonCallback/tree/main/examples) · [C API](mooncallback.h) · [Build and test](https://github.com/BertRepo/MoonCallback/blob/main/VERIFICATION.md)

## Quick start

Use MoonBit 1.0.0 RC1 with GCC on Linux x86-64 or MSVC on Windows x64.

```sh
git clone https://github.com/BertRepo/MoonCallback.git
cd MoonCallback
moon -C examples/consumer run . --target native
# independent consumer: 2048 native notifications
```

The [C worker](https://github.com/BertRepo/MoonCallback/blob/main/examples/consumer/device.c) sends 2,048 little-endian integers. The [MoonBit consumer](https://github.com/BertRepo/MoonCallback/blob/main/examples/consumer/main.mbt) checks every value in order.

## Local dependency

For a local build, put the module in `lib` beside `app`. Set `members = ["../lib", "."]` in `app/moon.work`. Import `"mooncallback/mooncallback@0.1.0"` in `app/moon.mod` and `"mooncallback/mooncallback" @notify` in `app/moon.pkg`. Add `options("native-stub": ["device.c"])` and copy `mooncallback.h` beside your adapter.

1. Create an `Inbox` and register a handler with `subscribe`. Call `inbox.with_producer(sub, start)` on the same thread. Check both the optional return value and the adapter's startup status.
2. `start` borrows a context, subscription ID and generation. Call `mooncallback_retain` before passing the context to a worker. Keep MoonBit objects on the owner thread.
3. Call `mooncallback_post(ctx, id, generation, data, len)` from the worker. On success the queue owns a copy of the bytes. Encode any data behind pointers separately.
4. On the owner thread, use `wait_status(ms)` to distinguish readiness, timeout, closure and system errors and `drain()` to dispatch it. A host loop can watch `mooncallback_poll_fd` on Linux or `mooncallback_wait_handle` on Windows. Hold a lease until you unregister the wait source. Never reset or consume its signal yourself.
5. `cancel` stops dispatch for one subscription. `cancel_and_discard` also frees pending messages and rejects late posts for that generation with `MOONCALLBACK_CANCELLED`. Stop the native producer separately. Once callbacks have finished, release the worker's reference with `mooncallback_release`. Call `dispose()` outside dispatch on the owner thread.

## Backpressure

The default limits are 256 messages, 8 MiB of pending payload and 1 MiB per message. `MOONCALLBACK_FULL` means the queue lacks space. `MOONCALLBACK_OVERSIZE` means the message cannot fit even in an empty queue. Posting takes a lock and may allocate memory. Keep hard real-time callbacks and synchronous decisions on the native side.

Use `mooncallback_post_latest` for progress. It replaces only a pending update for the same subscription and generation. Stop progress before sending completion. Use `mooncallback_post_final` to reclaim that pending update only if the completion would otherwise hit `MOONCALLBACK_FULL`. Keep the result separately in case it still cannot fit.

Native `mooncallback_close` prevents new subscriptions and producer leases. Drain accepted data before calling `Inbox::close`, which discards pending messages.

`subscribe_limited(4, handler, max_bytes=65536)` caps one subscription at four messages and 64 KiB within the shared budget. `Inbox::new(fair=true)` rotates ready sources after each event. FIFO is the default. For batch transfers, `mooncallback_post_batch` reports the accepted prefix. On `MOONCALLBACK_FULL`, resume at the first unsent item after space becomes available.

The [async extension](https://github.com/BertRepo/MoonCallback/tree/main/extensions/async) waits for inbox readiness or a `Task` result. On Linux, the [request extension](https://github.com/BertRepo/MoonCallback/tree/main/extensions/request) supports timed requests in either direction. The [C, Rust, Python and Java bindings](https://github.com/BertRepo/MoonCallback/tree/main/bindings) also work without a MoonBit runtime.

For large payloads, use `subscribe_view` to read selected bytes during dispatch. Keep a copy with `copy(offset, len)` before returning. `Inbox::new(cache_bytes=4194304)` allows up to 4 MiB of idle event storage. Caching is off by default.

## Design references

[Node.js ThreadSafeFunction](https://nodejs.org/api/n-api.html#asynchronous-thread-safe-function-calls) ([MIT and third-party notices](https://github.com/nodejs/node/blob/main/LICENSE)) informed reference ownership and shutdown. [libuv async handles](https://docs.libuv.org/en/v1.x/async.html) ([MIT and notices](https://github.com/libuv/libuv/blob/v1.x/LICENSE)) informed wakeup coalescing. Neither runtime is required.

[Apache-2.0](LICENSE)
