# 构建和测试

在仓库根目录运行以下命令。CI 使用 MoonBit 1.0.0-rc1+3c0520448。只运行 MoonBit 测试需要 Native 工具链和 C 编译器。

```sh
moon test --target native
```

## Linux x86-64

Ubuntu 24.04 需要 Git、GCC、binutils、Bash 和 Python 3。已有 RC1 时将 `MOONCALLBACK_MOON_HOME` 指向安装目录，跳过前两行。安装脚本需要 curl 和 tar。

```sh
bash scripts/install-ci-toolchain.sh
export MOONCALLBACK_MOON_HOME="$PWD/.tools/moon-rc1"
bash scripts/verify-linux.sh
bash scripts/verify-tsan-linux.sh
bash scripts/verify-package-linux.sh
```

- `verify-linux.sh` 检查格式和公开接口，构建模块，运行测试、独立应用及原生压力测试，包括 ASan 和 UBSan。公开接口有意变更时，运行 `moon info --target native` 并检查接口差异。
- `verify-tsan-linux.sh` 单独用 ThreadSanitizer 检查 C 队列和工作线程。
- `verify-package-linux.sh` 检查发布包内容，解压后运行测试，再通过本地工作区编译独立应用。此步骤不访问 Mooncakes 上的发布版本。

按需运行[原生库示例](examples/README.md)。C++ 和 Rust 示例分别需要 G++ 和 Rust 1.75 以上版本。SDL2、GLib、libcurl 示例需要 pkg-config 和对应的开发包 `libsdl2-dev`、`libglib2.0-dev`、`libcurl4-openssl-dev`。

## Windows x64

在 Visual Studio 的 x64 开发者 PowerShell 中设置 `MOON_HOME` 指向 RC1。最后一项还需要 Rust 的 x64 MSVC 工具链。

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/verify-windows.ps1 -MoonHome $env:MOON_HOME
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/verify-native-windows.ps1
powershell.exe -NoProfile -ExecutionPolicy Bypass -File scripts/verify-bindings-windows.ps1 -MoonHome $env:MOON_HOME
```

## 性能测试

```sh
moon run cmd/bench --target native --release
mkdir -p _build
gcc -std=c11 -O2 -pthread mooncallback.c tests/latest_bench.c -o _build/latest-bench
_build/latest-bench
```

第一个程序测量[从原生线程投递到 MoonBit 回调的延迟](docs/BINDINGS.md#测量回调延迟)。第二个程序在单线程中随机更新多个订阅的进度，报告每次更新的平均耗时，不包含消息派发和跨线程唤醒。
