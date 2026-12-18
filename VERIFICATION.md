# 构建和测试

使用 MoonBit 1.0.0-rc1+3c0520448 和 moon 0.1.20261126（ccd306a）。以下命令在仓库根目录运行。`moon info` 会刷新接口，检查前应保持生成文件与索引一致。

## Linux x86-64

Ubuntu 24.04 需要 Git、GCC、G++、binutils、Rust 1.75 或更新版本、Python 3、Bash、curl、tar、pkg-config、libsdl2-dev、libglib2.0-dev 与 libcurl4-openssl-dev。已有 RC1 时将 `MOONCALLBACK_MOON_HOME` 指向安装目录，省略前两行。

```sh
bash scripts/install-ci-toolchain.sh
export MOONCALLBACK_MOON_HOME="$PWD/.tools/moon-rc1"
bash scripts/verify-linux.sh
bash scripts/verify-tsan-linux.sh
bash scripts/verify-package-linux.sh
bash scripts/verify-sdl-linux.sh
bash scripts/verify-glib-linux.sh
bash scripts/verify-curl-linux.sh
bash scripts/verify-cpp-linux.sh
bash scripts/verify-rust-linux.sh
bash scripts/verify-tasks-linux.sh
bash scripts/verify-async-linux.sh  # 首次运行需下载 moonbitlang/async
```

安装脚本下载并校验工具链和标准库，放在 `.tools` 中。若中断时提示缺少标准库清单，先确认解压已完成，再重新运行安装。单独验证真实推理需要另行下载模型和 SDK，详见[来源及许可](examples/onnxruntime/README.md)。

```sh
python3 examples/onnxruntime/download.py
bash examples/onnxruntime/proof.sh
```

## Windows x64

使用 Visual Studio 的 x64 开发者 PowerShell，并让 `MOON_HOME` 指向 RC1。跨语言脚本还需要 Rust 的 x64 MSVC 工具链。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/verify-windows.ps1 -MoonHome $env:MOON_HOME
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/verify-native-windows.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/verify-bindings-windows.ps1 -MoonHome $env:MOON_HOME
```

历史构建遇过 MSVC D8050。第一个脚本在子进程设置项目内 `TEMP` 和 `TMP`、`-j 1` 和独立目标目录。Windows 上 `moon version --all` 曾无法取得 `moonrun` 版本，Native 检查单独运行。SDK 示例仅在 Linux 验证。

## 判定结果

- [C++ 和 Rust 示例](docs/BINDINGS.md)均验证源数据被覆盖后仍能交付、取消后复用订阅编号和释放收件箱后的迟到投递。另可用 `moon run cmd/bench --target native --release` 测量从原生线程到 MoonBit 处理函数的吞吐和延迟。
- 根模块 21 项测试，包含取消后复用订阅编号的回归测试。两个线程各投递 5000 条，交付 10000 条，总和 24995000，拒绝、丢弃及积压均为零。独立消费者按序检查 2048 个采样值。
- 原生压力测试固定尝试 400000 次，接受与拒绝数量取决于调度。逐条验证生产者编号、顺序、内容和重复投递，对比接受记录和实际交付集合。另跑 100 轮每轮四线程的关闭与引用释放竞争。Linux 分开运行 ASan/UBSan 和 TSan，诊断覆盖独立 C 队列与线程夹具。
- 另用四个线程各发送 100000 次进度，消费前应剩四个最终值，合并 399996 次。Linux 还会挂起延迟取消请求，分别进入有限等待、无限等待和带 eventfd 的投递、关闭、取出操作。每次线程退出后检查锁、计数和信号。
- 等待对象从空到非空变为就绪，只取走部分消息仍就绪，清空后复位，关闭后始终就绪。覆盖首次获取前已经投递或关闭的情况。
- 包检查要求 zip 清单严格等于 11 项。解压后构建、运行 12 项测试，再由单独应用复制公开头文件、链接模块并接收 2048 条。该检查使用本地 `moon.work`，没有访问已发布的依赖。
- 四项 SDK 的输入、预期与失败条件见[场景记录](examples/README.md)。真实线程夹具、合成用户事件与实际推理分别验证不同的边界。

## 多订阅进度基准

```sh
gcc -std=c11 -O2 -pthread mooncallback.c tests/latest_bench.c -o _build/latest-bench
_build/latest-bench
```

先为每个连续编号写入一条进度，再由单线程按固定伪随机序列更新 20 万次，每次四字节。输出每次更新的平均耗时，不含消费或跨线程唤醒。首次投递进度时按队列容量分配最多 4096 个桶，分配失败退回单链。编号落在同一桶时仍需逐项查找。

这些检查不覆盖 macOS、JS、Wasm、强实时回调、SDK 自身的线程安全或 Windows 原生推理。
