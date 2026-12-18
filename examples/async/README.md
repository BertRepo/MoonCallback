# MoonBit 异步等待（Linux Native）

在仓库根目录运行 `bash scripts/verify-example-linux.sh async`。需要 Linux、支持 pthread 的 C 编译器、GNU timeout 和 MoonBit Native。已使用 MoonBit 1.0.0-rc1 和 `moonbitlang/async@0.22.4` 验证。脚本支持通过 `MOONCALLBACK_MOON_HOME` 或 `MOON_HOME` 指定工具链。首次运行需要可访问 Mooncakes 或已有依赖缓存。

程序先取消一次空队列等待，在原生线程释放上下文后收到确认。随后，等待协程挂起时，另一个协程投递 `ping`。等待协程恢复并调用 `drain()`，断言只派发一次。最后一次等待由关闭空队列唤醒。脚本的外部超时用于检测死锁。

`mooncallback_poll_fd` 返回借用的描述符，不能读取或关闭。官方 `RawFd` 会接管描述符，所以示例用一对非阻塞 Unix 套接字转发就绪通知。每次等待占用一个临时 pthread，它用 `poll(..., -1)` 同时监听队列和取消信号。取消时协程关闭套接字的写方向，并在 `protect_from_cancel` 中异步等待确认。只有 MoonBit 所在线程执行回调。这个一次性桥接适合少量并发等待，大量队列同时等待时应考虑共享监听线程。
