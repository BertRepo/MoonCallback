# 原生库示例

## 并行任务和异步等待

在 Linux 上运行 `bash scripts/verify-tasks-linux.sh`。[四个工作线程](tasks/tasks.c) 并行计算，用信号量控制投递顺序。主线程在 `poll` 返回后立即[派发结果](tasks/main.mbt)。B 先返回 50，C 返回除零错误，D 取消后才投递，A 最后返回 25。四条消息入队，处理三条，丢弃一条。业务错误能正常解码。

[异步等待示例](async/README.md) 用 `moonbitlang/async` 验证等待期间其他协程仍能运行，以及取消和关闭如何结束等待。每次等待使用一个临时线程。

## 文件传输进度

[libcurl 进度回调](https://curl.se/libcurl/c/CURLOPT_XFERINFOFUNCTION.html)返回 1 会中止传输。队列满时 `MOONCALLBACK_FULL` 恰好也是 1。[适配器](curl/curl_adapter.c) 将投递状态保存在工作线程的记录中，回调返回 0，让传输继续。

在 Linux 上执行 `bash scripts/verify-curl-linux.sh`。工作线程通过 `file://` 读取 1 MiB 临时文件，主线程等它退出才取消息。四字节进度使用 `mooncallback_post_latest`，一字节完成状态使用 `mooncallback_post`。两个槽时应依次收到 1048576 和成功标记。一个槽时只收到最终进度，完成投递失败，仍可从线程返回记录确认传输成功。第三次仍用一个槽，改用 `mooncallback_post_final`，应只收到成功标记。此例不需要网络。

## 图片批次切换

[ONNX Runtime RunAsync](https://github.com/microsoft/onnxruntime/blob/v1.20.1/include/onnxruntime/core/session/onnxruntime_c_api.h#L4397-L4420) 在内部线程池执行回调。用户切换批次后，上一张图可能仍在推理。适配器从 1000 个分数中选出前五项，投递后清空源缓冲区。SDK 输出由调用方按约定释放。

[验证脚本](onnxruntime/proof.sh) 用零张量执行两次真实 CPU 推理。一次完整交付，另一次预置停止标志，首次派发前取消。两次均检查推理成功、线程不同、源已清空及队列已空。取消路径不执行处理函数。此测试不评价图片识别准确率。

## 线程池批量校验

[GLib GThreadPool](https://docs.gtk.org/glib/type_func.ThreadPool.new.html) 计算空串、`abc` 和 `hello` 的 SHA-256。按到达顺序填写结果会把摘要写到别的任务上。[适配器](glib/glib_adapter.c) 让任务 1 先于 0 投递，发送 64 字节十六进制摘要和一字节任务号，返回后释放原字符串。所属线程按编号比对三个已知值。容量降至一条时应成功一条并明确拒绝两条。

[提交任务失败时仍可能入队](https://docs.gtk.org/glib/method.ThreadPool.push.html)，因此失败分支也要解除等待并等线程池退出。

## SDL 事件监听

只需在主线程取得事件时，直接使用 `SDL_PollEvent` 即可。[SDL_AddEventWatch](https://wiki.libsdl.org/SDL2/SDL_AddEventWatch) 的监听函数可能在推送线程运行。把整个事件结构浅拷贝到另一条线程可能保留失效的借用指针。

[示例](sdl/main.mbt) 使用真实 SDL2 事件系统和程序生成的用户事件，只发送 `code`，投递后立即覆盖源值。先让一条事件入队，取消后复用编号，验证旧消息被丢弃。再用 1000 个槽接收 1001 条，确认最后一条被拒绝，前 1000 条逐项有序，总和 499500。示例先等生产线程退出，再处理 SDL 事件和收件箱，不依赖显示器或输入设备。

运行方法及环境见[验证说明](../VERIFICATION.md)。项目使用 AI 辅助调研、编码、测试和文档整理。
