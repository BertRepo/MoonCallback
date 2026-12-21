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
