# 离线图片分类入库

每次处理一张图。Python 复用原图片示例的预处理和标签。libcurl 从本地 `file:///` 读取张量，写回调把数据块投到 Inbox。MoonBit 订阅并拼接这些块，校验长度后通过原 ONNX 适配器启动 SqueezeNet `RunAsync`。结果订阅在 owner 线程把源路径和 top-5 写入 SQLite，再查询本次记录并显示标签。

Linux x86-64 或 WSL 需要 MoonBit 1.0.0-rc1、GCC、Python 3、libcurl 和 SQLite 开发包（含 JSON 函数）。从仓库根目录执行，已准备好原 ONNX 示例的模型和解包 SDK 时可跳过前两行。

```sh
python3 examples/onnxruntime/download.py
bash examples/onnxruntime/build.sh
bash examples/pipeline/proof.sh
```

`proof.sh` 包含构建。它验证 16 KiB 拼包、两种张量的不同预测、外部线程回调、订阅取消，以及标签、文件、长度和数据库错误。写入和回读在同一事务内，测试用触发器改写源路径，确认核对失败后回滚，重开数据库仅有两条正常记录。

图片输入另需原示例的 Pillow 和 NumPy。也可传入已归一化的 `.f32` 文件（小端 float32，形状 `1×3×224×224`），此时只需 Python 标准库。

```sh
python3 examples/pipeline/classify.py .tools/image-demo/grace_hopper.jpg examples/pipeline/_build/photos.db
```

每次成功会追加一行。用 `SELECT source, json_extract(top, '$[0].index') FROM predictions ORDER BY id DESC;` 查询历史首选类别。传入 `--stop 路径` 后，若结果派发前该文件存在，MoonBit 取消订阅并丢弃结果，推理本身仍会完成。
