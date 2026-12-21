# MoonCallback

MoonBit Native 的跨线程回调库。C、C++ 或 Rust 工作线程把数据写入队列，MoonBit 在创建队列的线程上调用 `drain()` 执行回调。接入不同原生库时，可以复用同一套订阅、进度合并和取消机制。

[English](README.en.md) · [接入指南](https://github.com/BertRepo/MoonCallback/blob/main/docs/BINDINGS.md) · [示例](https://github.com/BertRepo/MoonCallback/tree/main/examples) · [构建和测试](https://github.com/BertRepo/MoonCallback/blob/main/VERIFICATION.md)

## 快速开始

需要 MoonBit 1.0.0 RC1 和 C 编译器。已在 Linux x86-64（GCC）和 Windows x64（MSVC）上测试。

```sh
git clone https://github.com/BertRepo/MoonCallback.git
cd MoonCallback
moon -C examples/consumer run . --target native
# independent consumer: 2048 native notifications
```

在自己的应用中使用时，通过本地工作区引入模块，并为原生库编译适配器。配置见[从一个空应用接入](https://github.com/BertRepo/MoonCallback/blob/main/docs/BINDINGS.md#从一个空应用接入)。

## 接收原生线程的消息

[采样示例](https://github.com/BertRepo/MoonCallback/tree/main/examples/consumer)用一个 C 线程依次发送 0 到 2047。每个值占四个字节。下面是 MoonBit 端的接收代码，`sample` 对应 C 函数 `device_sample`。

```mbt
let inbox = @notify.Inbox::new(items=2048).unwrap()
defer ignore(inbox.dispose())
let sub = inbox.subscribe_typed(@notify.decode_u32_le, fn(value) {
  println(value)
  true
}).unwrap()
if inbox.with_producer(sub, sample) != Some(0) {
  abort("sampling failed")
}
while inbox.wait(0) == 1 {
  ignore(inbox.drain(max_events=64))
}
```

示例中的 `sample` 等采样线程退出后才返回。持续运行的应用可以在事件循环中调用 `drain()`，Linux 使用 `mooncallback_poll_fd`，Windows 使用 `mooncallback_wait_handle`。

## 投递和取消

- `mooncallback_post` 在返回成功前复制数据。队列默认最多存 256 条消息、8 MiB 数据，单条上限 1 MiB。队列满时返回 `MOONCALLBACK_FULL`。
- `mooncallback_post_latest` 替换同一订阅尚未处理的进度。`mooncallback_post_final` 发送完成通知，容量不足时可替换该订阅的进度。仍需检查返回值。
- `cancel` 停止派发，`cancel_and_discard` 同时清空积压，之后该代次的投递返回 `MOONCALLBACK_CANCELLED`。停止后台任务仍需调用原生库自己的接口。

多个来源共用一个队列时，可用 `inbox.subscribe_limited(4, handler, max_bytes=65536)` 将一个来源的积压限制在 4 条、64 KiB 以内。默认按入队顺序派发，`Inbox::new(fair=true)` 让有消息的来源轮流派发。运行 `bash scripts/verify-example-linux.sh mixed`，可以看到 SDL2 连续推送事件时，GLib 的空闲回调通知如何进入同一个队列。

## 其他用法

- [异步等待](https://github.com/BertRepo/MoonCallback/tree/main/extensions/async)支持等待队列就绪或单个 `Task` 的结果。核心模块无需安装 `moonbitlang/async`。
- [SQLite 示例](https://github.com/BertRepo/MoonCallback/tree/main/examples/sqlite)演示批量入队只成功一部分时，如何接着发送剩余记录。
- 处理大帧时，`subscribe_view` 可以只读帧头。需要跨回调保存的部分用 `copy(offset, len)` 复制。详见[载荷和缓存](https://github.com/BertRepo/MoonCallback/blob/main/docs/BINDINGS.md#读取大消息)。
- [图片分类](https://github.com/BertRepo/MoonCallback/tree/main/examples/pipeline)用 libcurl 读取张量，ONNX Runtime 异步推理，SQLite 保存结果。
- [双向请求](https://github.com/BertRepo/MoonCallback/tree/main/extensions/request)在 Linux 上演示工作线程与 MoonBit 之间的限时问答。
- [独立使用原生队列](https://github.com/BertRepo/MoonCallback/tree/main/bindings)支持 C、Rust、Python 和 Java。

需要同步返回决定或有硬实时要求的回调不适合通过此队列处理。

[Apache-2.0](LICENSE) · 项目使用 AI 辅助调研、编码、测试和文档整理。
