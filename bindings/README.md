# 独立使用原生队列

[Python](python/README.md) 提供源码包和本机 wheel，[Java](java/README.md) 使用 JAR 与同平台 JNI 库。它们都可以独立创建队列。需要将 SDK 回调送进 MoonBit 应用时，参见[原生适配器](../docs/BINDINGS.md)。

在仓库根目录执行 `bash bindings/verify.sh`。Linux 需要 CMake 3.15+、C 编译器、Make 和 Rust/Cargo 1.75+。脚本在临时前缀安装静态库，用 CTest 运行独立 C 应用，再离线构建并运行 Rust 应用。退出时清理临时目录。整个过程无需 MoonBit。

## 安装到专用前缀

```sh
prefix="$PWD/bindings/local"
cmake -S bindings/c -B bindings/build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_LIBDIR=lib
cmake --build bindings/build
cmake --install bindings/build --prefix "$prefix"
cmake -S bindings/consumer-c -B bindings/app -DCMAKE_PREFIX_PATH="$prefix"
cmake --build bindings/app
bindings/app/consumer
export MOONCALLBACK_LIB_DIR="$prefix/lib"
cargo run --offline --manifest-path bindings/consumer-rust/Cargo.toml
```

CMake 直接编译仓库根目录的 C 源码。安装后可单独分发整个前缀，应用使用 `find_package(MoonCallback 0.1 CONFIG REQUIRED)` 和 `target_link_libraries(app PRIVATE MoonCallback::mooncallback)`。版本策略为同一 0.1.x 系列且满足最低版本。C 消费端检查 ABI v2。

Rust 应用在 `[dependencies]` 中加 `mooncallback = { path = "../rust", version = "0.1" }`，路径指向绑定目录或本地解包的 crate。构建时需将 `MOONCALLBACK_LIB_DIR` 设为同一目标平台、同一版本 ABI v2 静态库所在目录的绝对路径。crate 不含 C 源码。可用 `cargo package --offline --manifest-path bindings/rust/Cargo.toml` 本地打包，未提交的工作树需加 `--allow-dirty`。执行 `bash bindings/verify.sh /absolute/path/to/mooncallback-0.1.0.crate` 可验证本地可信归档。升级时一并替换安装前缀与绑定并重新链接。尚未验证两个不同发行版本之间的升级。

`Queue` 留在创建线程。每次 `sender()` 持有一个原生引用，可移动给一个工作线程。`post` 在返回成功前复制数据。`close` 停止新投递，`pop` 仍可读取积压。注销回调并等待工作线程退出后释放发送端。`Event` 独立持有弹出的消息，`data()` 的借用随事件结束。各对象通过 `Drop` 释放对应原生资源。手工安装使用专用前缀时，确认无其他文件后可删除该前缀及各构建目录。
