# MoonBit 异步等待

示例使用 [mooncallback/async](../../extensions/async/README.md)。一个协程等待队列就绪，另一个协程投递 `ping`。等待结束后，队列所属线程调用 `drain()`，确认只派发一次。

在仓库根目录运行。已验证 MoonBit Native 1.0.0-rc1 和 `moonbitlang/async@0.22.4`，首次运行需要 Mooncakes 或本地依赖缓存。

Linux 需要支持 pthread 的 C 编译器和 GNU timeout。脚本先跑扩展测试，再运行示例。

```sh
bash scripts/verify-example-linux.sh async
```

Windows 在 Visual Studio x64 开发者 PowerShell 中运行。

```powershell
$env:TEMP = (New-Item -ItemType Directory -Force _build/windows/tmp).FullName
$env:TMP = $env:TEMP
$env:MOON_CC = 'cl.exe'
$env:MOONBIT_NEW_NATIVE = '0'
moon -C examples/async test ../../extensions/async --target native --target-dir _build/windows -j 1
moon -C examples/async run . --target native --target-dir _build/windows -j 1
```

## 查看并发等待的资源占用

在仓库根目录运行 `moon -C examples/async test . --target native --target-dir _build/linux-async -j 1`。Windows 沿用上面的环境，将输出目录改为 `_build/windows`。

测试分别在创建队列前、所有等待挂起时和队列释放后统计进程资源。下表是本机挂起时相对创建前的增量，包含队列自身的就绪信号。Windows 线程池会使句柄数略有波动。

| 等待数 | 队列数 | Linux FD（优化前 → 后） | Windows 句柄（优化前 → 后） |
| ---: | ---: | ---: | ---: |
| 80 | 80 | 322 → 84 | 404 → 163 |
| 80 | 1 | 243 → 5 | 321 → 5 |
| 512 | 512 | 2050 → 516 | 2556 → 1027 |
| 512 | 1 | 1539 → 5 | 2049 → 5 |

旧版在 WSL 默认的 1024 个 FD 限制下无法完成 512 个独立等待，测量时将软限制调到 4096。新版在 600 个 FD 的限制下通过了全部四组测试。
