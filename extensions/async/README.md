# mooncallback/async

在 MoonBit Native 的异步任务中等待 `Inbox`。模块依赖 `mooncallback/mooncallback` 和 `moonbitlang/async`，支持 Linux 和 Windows。可参考[示例](../../examples/async/README.md)配置本地工作区。

将 `mooncallback/async` 导入为 `@bridge`，在队列所属线程调用 `@bridge.wait(inbox, timeout_ms=1000)`。默认一直等待，传入 `0` 只检查当前状态。

- `Ready` 表示有消息，调用 `inbox.drain()` 派发。多个任务可以同时等待同一队列，消息仍只派发一次。
- `TimedOut` 表示等待超时，`QueueClosed` 表示队列已关闭且没有待处理消息。
- 核心等待失败返回 `WaitError`。监听失败抛出 `WatchError`，管道错误与任务取消向上传播。取消等待会注销监听，保留订阅和消息。

Linux 的并发等待共享一个 `epoll` 线程，最后一个等待注销后线程可退出。Windows 使用系统线程池等待。每个挂起的等待占用一对异步管道和一份队列引用。原生线程只发送就绪信号，不执行 MoonBit 回调。

## 等待一项任务

在另一个协程持续调用 `drain()` 的前提下，使用 `@bridge.wait_result(task)` 等待 `Task` 的首个终态。已结束的任务直接返回结果。一个任务只允许一个待唤醒的回调，重复注册会抛出 `AlreadyWaiting`。取消等待会移除本次回调，任务仍可继续运行。

需要限制等待时间时，用 `@runtime.with_timeout_opt(5000, () => @bridge.wait_result(task))`。返回 `None` 表示本次等待超时。若业务上也要结束任务，再调用 `task.timeout()` 并通知原生库停止。
