# 原生库接入

## 从一个空应用接入

把解压的库和应用分别放在 `lib` 和 `app`。在 `app/moon.work` 写入 `members = ["../lib", "."]`。在应用的 `moon.mod` 加入 `import { "mooncallback/mooncallback@0.1.0" }`，在 `moon.pkg` 加入以下声明。

```text
import { "mooncallback/mooncallback" @notify }
pkgtype(kind: "executable")
options("native-stub": ["device.c"])
```

把包内 `mooncallback.h` 复制到 `device.c` 旁。只编译自己的适配器，重复编译库里的 C 文件会造成符号冲突。源码中的 `scripts/verify-package-linux.sh` 会创建这套目录，编译并运行独立应用。当前验证使用本地工作区，尚未验证从 Mooncakes 安装。

## 跑通最小示例

在仓库根目录执行。Linux 需要 MoonBit Native RC1、GCC、G++、ar 和支持 2021 edition 的 Rust 1.75 或更新版本。可以只运行所需语言的脚本。

```sh
moon -C examples/consumer run . --target native
bash scripts/verify-example-linux.sh cpp
bash scripts/verify-example-linux.sh rust
```

Windows x64 在 Visual Studio 开发者 PowerShell 里使用 MSVC、Rust 的 `x86_64-pc-windows-msvc` 工具链和 MoonBit RC1。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/verify-bindings-windows.ps1 -MoonHome $env:MOON_HOME
```

脚本只把当前语言的适配器编译成静态库。MoonBit 自己链接队列实现。每次构建使用独立目录，避免外部库变化后继续运行旧程序。Windows 的临时项目位于 `_build`，关闭程序后可清理。

## 谁持有回调数据

`Inbox`、订阅、闭包和 `Lease` 都留在创建它们的线程。`drain` 在错误的线程上会返回 `WrongThread`，原有穷举匹配需补上此分支。此检查只用于诊断，不能跨线程传递 MoonBit 对象。`inbox.with_producer(sub, start)` 检查订阅所属队列、编号、代次和活动状态，随后把 `Context`、编号和代次交给 `start`。返回 `None` 表示没有调用 `start`，`Some` 里的启动结果仍需检查。

C 端在发布上下文给工作线程前调用 `mooncallback_retain`，把三个参数保存在同一份原生状态中。注册失败也要清理。SDK 回调只调用 `mooncallback_post(ctx, id, generation, ptr, len)` 上报数据，返回 `MOONCALLBACK_ACCEPTED` 时复制已完成。只复制结构体会保留其中的指针地址，字符串和变长数组要先编码。回调线程不能持有 MoonBit 对象或执行 MoonBit 引用计数操作。

同一个队列默认按持锁入队的顺序派发。多线程任务可能乱序完成。可以每个任务使用独立订阅，也可以在共享订阅的载荷中携带任务编号。`subscribe_typed` 的解码器返回 `None` 时计入 `decode_errors` 和 `discarded`，处理函数返回 `false` 时计入 `handler_errors` 和 `delivered`。`decode_u32_le` 保留 32 位位模式，返回带符号的 `Int32`。

`subscribe_once` 在第一条匹配消息进入回调前就撤销订阅，解码或处理失败也不会重试。进度消息请使用另一个订阅。`stats().active_subscriptions` 统计仍注册的处理函数数量，不能据此判断原生任务是否已结束。

需要区分消息类型时可用 `decode_tagged`。第一个字节是自定义标签，剩余部分为 `BytesView`，允许空载荷。没有标签的空消息返回 `None`。此格式只在选用该解码器时生效。参见[并行任务](../examples/tasks/main.mbt)。

## 下载进度和完成通知怎么分开

下载线程连续报告 10%、50%、90%。给每个下载任务分配一个订阅，用 `mooncallback_post_latest` 发送进度，队列里只保留 90%。任务结束后停止发送进度，用 `mooncallback_post` 发送完成通知。给两类消息加类型标记，避免解码时混淆。MoonBit 端对应 `try_post_latest` 和 `try_post`。

进度更新在锁内按订阅编号查找索引桶，只替换同一编号和代次的待处理进度，并将新值放到队尾。更新失败保留旧值。普通消息仍逐条排队。`coalesced` 是 `discarded` 中被替换的条数，统计时不要再加一次。若多个线程上报同一任务，最后入队的值可能来自更早的采样，生产方要自行保证顺序。

两个槽可以同时放下一个进度和一条完成通知。只有一个槽时，普通投递可能收到 `MOONCALLBACK_FULL`。若完成结果优先，用 `mooncallback_post_final` 或 `try_post_final`。仅当容量不足时，它才尝试用结果替换同一编号、同一代次的待处理进度。替换后仍放不下则保留原消息，返回 `MOONCALLBACK_FULL`。该接口不会阻止后续进度。C 端应另外保存传输结果，线程退出后仍能查询。libcurl 的进度回调返回 1 会中止传输，不能直接返回队列状态码。源码中运行 `bash scripts/verify-example-linux.sh curl` 可离线重现三种情况。

切换任务时，`cancel` 只撤销订阅。若希望新任务马上使用旧消息占据的容量，调用 `cancel_and_discard`，它会持锁扫描一次并清除该代次的积压。清理后，该编号下这个代次及更早的投递会直接返回 `MOONCALLBACK_CANCELLED`。两种取消方式都需要另行停止 SDK。

## 队列满了怎么办

默认限制为 256 条、总载荷 8 MiB、单条 1 MiB。空消息占一条。限制不含节点、分配器开销及处理函数保留的数据。投递会加锁和分配内存，硬实时音频回调、同步询问 MoonBit 返回值的接口不适用。

| 返回值 | 调用方处理方式 |
| --- | --- |
| `MOONCALLBACK_ACCEPTED` | 可以复用原缓冲区。取消或关闭仍可使消息被丢弃。 |
| `MOONCALLBACK_FULL` | 保留原有队列，拒绝本条。可合并进度，或在仍持有数据时稍后重试。 |
| `MOONCALLBACK_OVERSIZE` | 空队列也装不下。缩小载荷或调整容量。 |
| `MOONCALLBACK_CLOSED` | 停止投递，按 SDK 约定回收资源。 |
| `MOONCALLBACK_CANCELLED` | 停止向旧订阅投递。重连时使用新订阅的编号和代次。 |
| `MOONCALLBACK_INVALID` / `MOONCALLBACK_NOMEM` | 检查载荷指针和订阅参数，或向调用者报告分配失败。 |

完成消息投递失败时，另存结果码供所属线程检查，避免永远等待。MoonBit 的 `try_post` 只供所属线程使用。跨队列订阅返回 `InvalidPayload`，不会进入 C 层的 `rejected` 统计。普通 `cancel` 后，迟到消息仍可能入队，派发时按代次丢弃。每次快照满足 `accepted = pending + delivered + discarded`。

## 共用队列与批量传输

`subscribe_limited(max_pending, handler)` 限制一个订阅的积压条数，参数必须为正。达到配额时，普通投递返回 `Full`，进度和完成通知仍可替换自己的待处理进度。可再传 `max_bytes=65536` 限制该订阅的待处理载荷。超过单个订阅的总预算返回 `Oversize`，替换进度只计算净增量。配额不预留容量。[SDL2 与 GLib](../examples/mixed/main.mbt) 用 5 个槽存放每条 4 字节的事件，把 SDL2 限制在 4 个槽，留一个给 GLib。

`mooncallback_post_batch(ctx, messages, count, &accepted)` 在一次加锁期间按顺序复制消息，遇到第一条失败就停止。只有这一条计入拒绝次数。若 32 条记录只接收了 8 条，返回 `FULL` 后保留剩余数据，等有空间时从 `messages + 8` 继续。参见 [SQLite 读取循环](../examples/sqlite/samples.c)。原生消费者可以用 `mooncallback_pop_batch` 取回多个事件，逐一调用 `mooncallback_event_free`。MoonBit 仍用 `drain()`，以便回调期间的取消和关闭立即影响剩余消息。

如果 SDK 允许指定输出地址，用 `mooncallback_event_alloc(len, &data)` 分配事件，填满 `len` 字节，再调用 `mooncallback_post_owned(ctx, id, generation, event)`。只有 `ACCEPTED` 会移交所有权。成功后不能再访问事件或 `data`，失败后由调用者决定重试或释放。这个 FIFO 接口省去原生入队时的复制，派发成 MoonBit `Bytes` 仍需复制。不能传入 SDK 自己分配的指针。

`Inbox::new(fair=true)` 按来源首次有消息的顺序排队。每取一条，把该来源的其余消息整体移到末尾。即使每次 `drain` 只取一条，新来源也排在已经等待的来源后面。各来源内部保留顺序，进度替换会移到本来源末尾。按消息条数轮转无法保证每个处理函数的执行时间相同。依赖跨来源全局顺序时保留默认设置。

## 读取大消息

当回调只关心帧头时，使用 `inbox.subscribe_view`。`view.length` 是完整长度，`view.get(0)` 读取首字节，`view.copy(0, 16)` 只复制前 16 字节。下标越界、区间无效或回调已经返回时，这两个方法都返回 `None`。视图仅供所属线程在回调期间使用。常规 `subscribe` 提供可长期持有的 `Bytes`。

反复接收大小相近的载荷时，`Inbox::new(cache_bytes=4194304)` 允许队列留存最多 4 MiB 空闲节点，默认关闭。预算包含节点头和已分配载荷容量，另计于排队字节数。缓存按容量分组，最多检查同组前四个节点，复用容量不超过本次长度的两倍。队列关闭时释放缓存。

C 端用 `mooncallback_set_cache_limit(ctx, bytes)` 设置预算。持有有效队列引用时，`mooncallback_recycle(ctx, event)` 归还事件，缓存空间不足时自动释放。队列销毁后仍持有的事件用 `mooncallback_event_free` 释放。每个事件只能归还或释放一次。`mooncallback_counter` 的字段 5 和 6 分别表示缓存字节数和累计命中次数。

## 任务状态

`Task[T, E]` 由队列所属线程管理。`succeed`、`fail`、`cancel`、`timeout` 中首次调用生效，`result()` 保留终态。原生端必须另存未能投递的结果，所属线程查询后再调用 `succeed` 或 `fail`。[任务测试](../task_test.mbt)覆盖了其他订阅占满队列的情况。

用 `Task::new(min_interval_ms=50UL)` 建立任务，在处理函数中调用 `accept_progress(sequence~, now_ms~)`。传入业务序号和单调时钟的毫秒数。限频跳过的更新也会推进序号，任务结束后所有进度都被忽略。多个线程可能乱序上报时，使用普通 FIFO 投递。`post_latest` 只保留最后入队的值，处理函数无法恢复被覆盖的进度。

## 接入已有事件循环

`wait_status(ms)` 返回 `Ready`、`TimedOut`、`QueueClosed` 或 `WaitError`。C 端 `mooncallback_wait_status` 对应 1、0、-1、-2。兼容接口 `wait(ms)` 只等待。1 表示有消息，0 表示超时或等待系统出错，-1 表示关闭且已空。负超时会无限等待。`drain(max_events=256, max_bytes=1048576)` 执行派发。正字节预算允许最后一条越界，保证大消息能前进。丢弃也消耗预算，重入返回 `Reentrant`。

宿主已有等待循环时，用 `acquire_lease()` 保持上下文有效。Linux 将 `mooncallback_poll_fd(ctx)` 注册为 `POLLIN`，Windows 把 `mooncallback_wait_handle(ctx)` 加入 `WaitForMultipleObjects`。创建失败分别返回 -1 和 NULL，可退回 `wait`。队列非空或已关闭时持续就绪，分批处理不会漏掉剩余消息。只观察信号，禁止自行读取、复位或关闭。退出时先移除监听，再释放 lease。

`mooncallback_close` 后无法新增订阅、取得新租约或启动新生产者，已接受的消息仍能用 `drain()` 处理。`with_producer` 在锁内成功取得租约时即获准启动。若此后与关闭并发，启动函数仍可能执行，投递时需处理 `MOONCALLBACK_CLOSED`。若使用 pthread 延迟取消，等待锁由库清理，线程持有的引用仍由宿主负责释放。不支持异步强制取消。

`cancel` 阻止后续派发，底层任务继续运行。解码开始就算进入当前派发，在解码器内 `close()` 仍会完成当前处理。`close()` 取消所有订阅并丢弃积压。注销 SDK 后等所有回调退出，再释放原生状态和引用。所属线程在派发外调用 `dispose()` 释放自己的引用，派发中调用会返回 `false`，需要稍后重试。

| 语言 | 谁负责释放 | 看哪段代码 |
| --- | --- | --- |
| C | 线程退出和创建失败路径分别调用 `mooncallback_release` | [采样适配器](../examples/consumer/device.c) |
| C++17 | `unique_ptr` 携带 `mooncallback_release`，随线程所有权移动。异常在原生侧处理 | [引用封装](../examples/cpp/context.hpp) · [工作线程](../examples/cpp/worker.cpp) · [接收结果](../examples/cpp/main.mbt) |
| Rust | `Context` 持有一个引用，在 `Drop` 中释放。仅允许把该引用移动给线程。可展开的 panic 在 Rust 侧处理 | [引用封装](../examples/rust/context.rs) · [工作线程](../examples/rust/worker.rs) · [接收结果](../examples/rust/main.mbt) |

`finish` 接管示例中的工作线程句柄，每个句柄只能交还一次。示例的负值表示启动或线程错误，不能当作队列状态。投递失败时按[返回值](#队列满了怎么办)处理。

## 原生接口升级

ABI v2 将所有导出函数和类型的前缀从 `nn_` 改为 `mooncallback_`，常量从 `NN_` 改为 `MOONCALLBACK_`。请同时更新头文件、FFI 符号和链接的库，重新编译原生适配器。旧二进制不兼容。原有 MoonBit 投递和订阅方法保持不变。

旧 C/C++ 适配器可以在包含 `mooncallback.h` 前定义 `MOONCALLBACK_ENABLE_LEGACY_NAMES` 以过渡。只对该源文件启用，不能与 nanomsg 头文件混用。默认构建不导出旧符号。

## 测量回调延迟

```sh
moon run cmd/bench --target native --release
```

第一行来自 1024 条 64 KiB 数据的完整性检查，不参与计时。随后一个原生线程连续发送 20 万条 16 字节消息，MoonBit 线程通过 `wait` 和 `drain` 接收。队列上限为 256 条、4096 字节载荷，其他内存开销另计。每条都检查序号、时间戳和校验值。

`delivered_s` 统计每秒派发的消息数，计入线程启动、满队列重试和校验。`full_retries` 是队列满时让出 CPU 再重试的次数。延迟从最后一次成功投递尝试开始，到 MoonBit 处理函数调用计时函数为止。p50 表示一半消息在这段时间内到达，p99 表示 99%。先前重试耗时不计入这两个分位数。
