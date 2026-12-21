# 接入示例

第一次使用时，从 [C 采样线程](consumer/device.c)和 [MoonBit 回调](consumer/main.mbt)开始。在仓库根目录运行以下命令，Linux 和 Windows 均可使用。

```sh
moon -C examples/consumer run . --target native
```

## 按场景选择示例

Linux 下运行 `bash scripts/verify-example-linux.sh curl` 即可试用文件传输示例。将 `curl` 换成表中其他参数可运行对应示例。所需开发包见[构建和测试](../VERIFICATION.md)。

| 参数 | 示例 | 重点 |
| --- | --- | --- |
| `request` | [双向请求](../extensions/request/README.md) | Linux pthread，限时等待、超时清理和主动关闭 |
| `tasks` | [并行任务](tasks/main.mbt) | 用 `poll` 等待，按完成顺序处理结果，跳过已取消的任务 |
| `async` | [异步等待](async/README.md) | Linux 共享 `epoll` 线程，Windows 使用线程池，取消等待会注销监听 |
| `mixed` | [SDL2 与 GLib](mixed/main.mbt) | 两个来源共享队列，限制突发事件积压，重连时拒收旧消息 |
| `sqlite` | [SQLite 采样记录](sqlite/main.mbt) | 分批查询 257 条记录，向 8 个槽投递，每轮最多派发 3 条 |
| `curl` | [libcurl 文件传输](curl/curl_adapter.c) | 合并进度，队列满时从工作线程取回传输结果。使用本地文件，无需联网 |
| `glib` | [GLib 线程池](glib/glib_adapter.c) | 多个 SHA-256 任务乱序完成时，按任务编号匹配结果 |
| `sdl` | [SDL2 事件监听](sdl/sdl_adapter.c) | 复制事件代码，切换订阅后丢弃旧事件。无需显示器 |
| `cpp` | [C++ 工作线程](cpp/worker.cpp) | 用 `unique_ptr` 管理原生引用，在 C++ 端捕获异常 |
| `rust` | [Rust 工作线程](rust/worker.rs) | 将引用移交给线程，在 `Drop` 中释放 |

Windows 的 C++ 和 Rust 示例请按[接入指南](../docs/BINDINGS.md#跑通最小示例)运行。

[ONNX Runtime 图片识别](onnxruntime/README.md)需要单独下载模型和运行库。可直接运行原生推理示例，也可在网页上切换图片批次，观察取消订阅后如何处理迟到结果。

[推理入库](pipeline/README.md)复用同一个模型，串联 libcurl、ONNX Runtime 和 SQLite。运行 `bash examples/pipeline/proof.sh` 验证正常入库、取消和回滚。

## 接入时容易忽略的细节

- [libcurl 进度回调](https://curl.se/libcurl/c/CURLOPT_XFERINFOFUNCTION.html)返回 1 会中止传输。`MOONCALLBACK_FULL` 的数值也是 1，因此要单独记录投递状态。
- [GLib 提交任务](https://docs.gtk.org/glib/method.ThreadPool.push.html)即使返回失败，任务也可能已经入队。释放上下文前仍需等待线程池退出。
- [SDL 事件监听函数](https://wiki.libsdl.org/SDL2/SDL_AddEventWatch)可能在推送事件的线程上执行。事件中的指针可能在回调结束后失效，应复制需要的数据。
