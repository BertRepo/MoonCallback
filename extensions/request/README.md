# 双向请求（Linux / pthread）

`mooncallback/request` 是独立的 Native 模块。接入方式见 [工作区](../../examples/request/moon.work)、[MoonBit 示例](../../examples/request/main.mbt) 和 [C worker](../../examples/request/workers.c)。在仓库根运行 `bash scripts/verify-example-linux.sh request`。

## Owner 请求 worker

`send(inbox, timeout_ms, start)` 为每次请求创建一次性订阅，返回 `(Request, worker)`。`start(ctx, id, generation)` 捕获业务参数并立即启动生产者，启动失败返回 `None`。跨线程前 retain 借用的 context，worker 用同一对 id 和 generation 调用 `mooncallback_post` 回复，检查投递结果并 release。只传原生副本。

Owner 持续 drain 并定期调用 `request.result()`。正数毫秒期限按单调时钟计算，到期才 dispatch 的回复也算 `TimedOut`。无消息时由 `result()` 推进超时，等待 inbox 时请设置有限预算。`request.cancel()` 回收排队回复并拒绝该代后续投递。关闭 inbox 后未完成的请求在查询时变为 `Cancelled`。停止和 join 生产者由调用方负责。

## Worker 请求 owner

`serve_once(inbox, handle, start)` 返回 `(Port, worker)`。每个 Port 只接一次请求。`start(call)` 在发布到线程前调用 `mooncallback_call_retain`，启动失败释放引用并返回 `None`。worker 按 [C 接口](request.h) 使用正数毫秒超时和自备输出缓冲，只有 `MC_REPLY_OK` 才读取结果。worker 对自己的引用负责，启用 pthread 延迟取消时用 `pthread_cleanup_push` 注册 release，正常退出也要 release。不支持异步线程取消。

Owner 在 drain 中执行 `handle(Bytes) -> Bytes`，超时后跳过尚未开始的处理，正在执行的处理可以结束，但回复会被丢弃。owner 调用等待接口会收到 `MC_REPLY_OWNER`。worker 等待期间不要持有 owner 需要的锁。退出时 owner 对每个 Port 调用 `port.close()` 唤醒等待者并释放引用，再 join 和 dispose。即使已超时或单独关闭了 inbox，仍须关闭 Port。重复关闭安全。
