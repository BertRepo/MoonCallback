# Java / JNI 本地依赖

从仓库根目录运行以下任一命令。使用 JDK 11 或 17，`JAVA_HOME` 指向与 C 编译器架构相同的 JDK。无需 MoonBit、Maven 或联网下载。

```sh
# Linux，安装 GCC 或 Clang
bash bindings/java/verify.sh
```

```bat
rem Windows，使用 x64 Native Tools Command Prompt for VS
bindings\java\verify.cmd
```

脚本用 `javac -h` 生成 JNI 头文件，将根目录 C 实现直接编入动态库，再单独编译并运行 [Consumer.java](test/Consumer.java)。测试启用 `-Xcheck:jni`，覆盖跨线程 FIFO、复制、空消息、容量、停止后排空和 100 轮并发关闭。

## 在其他项目使用

将 `bindings/java/build/lib/` 中的 `mooncallback.jar` 与当前平台的 `libmooncallback_jni.so` 或 `mooncallback_jni.dll` 一起复制到应用的 `lib/`。两者配套更新。以下命令假定应用源码为 `App.java`，Windows 将运行时类路径中的 `:` 改为 `;`。

```sh
javac -cp lib/mooncallback.jar App.java
java "-Djava.library.path=lib" -cp ".:lib/mooncallback.jar" App
```

```java
import mooncallback.Queue;

public class App {
    public static void main(String[] args) throws InterruptedException {
        try (Queue q = new Queue(16, 4096, 256)) {
            Thread worker = new Thread(() -> q.post(7, 9, new byte[]{42}));
            worker.start();
            if (q.waitStatus(5000) == 1) System.out.println(q.pop().data[0]);
            worker.join();
        }
    }
}
```

- 构造参数依次限制消息数、总字节、单条字节，必须为正。`id` 和 `generation` 用 Java `int` 保留无符号 32 位值的位模式。
- 任意线程可 `post`。`ACCEPTED` 返回前已复制数据，`FULL` 可排空后重试，`OVERSIZE` 需缩小消息，`CLOSED` 应停止。`shutdown()` 可从任意线程停止投递并唤醒等待者，积压消息仍可读取。
- 仅创建线程可 `waitStatus`、`pop`、`close`。等待以毫秒计，负值无限等待，返回 `1` 表示可读、`0` 表示超时、`-1` 表示关闭且已空。`pop()` 空时返回 `null`，取出时复制到 Java 数组并释放原生事件。
- 使用 try-with-resources。`close()` 与投递互斥，丢弃剩余消息并释放原生队列，重复调用安全。需要保留消息时先停止生产、调用 `shutdown()` 并排空，再关闭。关闭后的投递返回 `CLOSED`。
