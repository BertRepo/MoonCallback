# 拾像 · ONNX Runtime 异步图片分类

这个独立 MoonBit 模块通过 `moon.work` 使用 MoonCallback。先用同一份零张量执行两次 SqueezeNet，检查 SDK 回调的线程、数据复制和取消行为。以下命令从仓库根目录执行，无需启动网页或安装 Python 图像处理包。

```sh
python3 examples/onnxruntime/download.py
bash examples/onnxruntime/proof.sh
```

需要 Linux x86-64 或 WSL、MoonBit 1.0.0-rc1、GCC、Bash、tar、coreutils 和 Python 3。工具链默认使用 `MOON_HOME` 或 `$HOME/.moon`，可用 `MOONCALLBACK_MOON_HOME` 指定其他 Linux 安装目录。首次下载需要访问 GitHub。缓存完整时可离线运行。若解包中断，请重新运行下载脚本，确认校验成功后从已校验的 SDK 压缩包重新解包。

`proof.sh` 在 `_build` 下创建独立构建目录和输入文件，结束时清理。每次推理默认超时 240 秒，可通过 `NN_PROOF_TIMEOUT` 调整。非零退出、超时、结果不符或 JSON 损坏都会导致验证失败。成功时最后一行是 `RunAsync: copied result delivered once, cancelled result discarded once`。

| 路径 | accepted | delivered | discarded | ownerHandled |
|---|---:|---:|---:|---|
| 正常 | 1 | 1 | 0 | true |
| 启动前预置停止文件 | 1 | 0 | 1 | false |

两次都要求真实 `RunAsync` 推理成功，回调线程与 owner 不同，`postResult`、`pending` 和 `rejected` 均为 0。正常路径还会验证 top-5 结果和线程信息。预置文件使取消发生在首次派发之前，无需猜测推理耗时。**取消订阅不会中断 SDK 推理。**

## 回调为何可以返回

MoonBit owner 用 `inbox.with_producer` 临时借出 context、订阅 ID 和 generation。C 适配器在 `RunAsync` 前调用 `mooncallback_retain`。同步提交失败时由提交方释放这份引用。提交成功后，ORT 线程只访问 C 数据，检查输出的 1000 个 float 分数，计算 softmax 和 top-5，调用 `mooncallback_post` 后清零源缓冲区并释放引用。拒投也会释放。

名称数组、输入和输出槽、像素及会话都跨异步调用存活。每个进程只处理一张图，owner 等到回调发布完成标志后才调用 `drain`。此时原缓冲区已经清零，handler 仍能读到完整 JSON。C 输出函数用 `pthread_equal` 检查 handler 所在线程。最后 owner 释放 SDK 资源并销毁 inbox。回调诊断和派发摘要分别输出，取消时没有分类结果行。

## 可选的本地网页

[web/](web/) 包含页面、本地服务、Windows 启停脚本及网页验证脚本。网页和原生验证共用本目录的 `download.py` 与 `build.sh`。Linux 用户可在 Python 3.11 或 3.12 虚拟环境中从仓库根目录执行以下命令。

```sh
python3 -m pip install Pillow==11.1.0 numpy==2.3.5
bash examples/onnxruntime/setup.sh
python3 examples/onnxruntime/web/server.py
```

Windows 用户需要支持 `--cd` 的 WSL 和其中的 Linux 工具链。在 `examples/onnxruntime/web/` 下双击 `启动图片识别.cmd` 启动，双击 `停止图片识别.cmd` 关闭。默认使用 WSL 默认发行版和 PATH 中的 `python`，可以设置 `NN_WSL_DISTRO`、`NN_PYTHON` 和 `MOONCALLBACK_MOON_HOME`（Linux 路径）。若无法导入 Pillow 或 NumPy，启动脚本会尝试安装到项目的 `.tools/image-python`。

默认打开 <http://127.0.0.1:4187>，选择 1–32 张图片或试用样图。服务仅监听本机，可按 Ctrl+C 关闭。隔离验收时用 `NN_PORT=0 python3 examples/onnxruntime/web/server.py` 启动，让系统分配端口。Windows 可在 PowerShell 中先设置 `$env:NN_PORT='0'`，再运行 `./examples/onnxruntime/web/start.ps1 -NoBrowser`。

在另一个终端将 `NN_PORT` 设置为启动日志中的实际端口，再从仓库根目录依次运行以下命令。Windows 可将 `python3` 换成 `python`。

```sh
python3 examples/onnxruntime/web/verify.py
python3 examples/onnxruntime/web/verify_shutdown.py
```

`verify.py` 检查损坏图片和跨批次隔离。`verify_shutdown.py` 会主动关闭该实例，在发现首个输入张量后请求关停，检查推理成功、取消生效、源缓冲区清零及张量删除。此时工作进程可能还未启动，不能据此推断请求发生在 SDK 调用期间。单独运行 `examples/onnxruntime/web/stop.ps1` 也需要相同的实际端口。未设置 `NN_PORT` 时所有脚本默认使用 4187。

Python 校正 EXIF 方向、转为 RGB，双线性采样中心区域到 224×224，再按 ImageNet 均值和标准差归一化。原图最多 2400 万像素。临时 float32 张量保存在 `.tools/image-demo/runs` 下，单图结束后删除。进程被强制终止可能留下张量，诊断 JSON 也可能保留，服务停止后可清理。最多同时保留四个运行或收尾中的批次。停止后跳过剩余图片并忽略迟到结果。网页工作进程的 55 秒超时用于故障兜底。

## 下载来源与许可

项目代码采用 Apache-2.0。第三方 SDK、模型、标签和样图由 [下载脚本](download.py) 按固定 URL 获取到 `.tools`，逐项校验 SHA-256，均不随示例源码分发。哈希校验只能确认字节一致。再次分发前请单独核实每项的授权与署名要求。

- [ONNX Runtime 1.20.1 Linux x64 CPU](https://github.com/microsoft/onnxruntime/releases/tag/v1.20.1) 采用 MIT，解包后保留 `LICENSE` 和 `ThirdPartyNotices.txt`。参见 [RunAsync C API](https://onnxruntime.ai/docs/api/c/struct_ort_api.html)。
- [SqueezeNet 1.1-7](https://github.com/onnx/models/blob/c5cae0f1942c8d7727372c7b1f6b485aa39e4421/validated/vision/classification/squeezenet/README.md) 和 [分类标签](https://github.com/onnx/models/blob/c5cae0f1942c8d7727372c7b1f6b485aa39e4421/validated/vision/classification/synset.txt) 取自 ONNX Model Zoo 固定提交。下载的 `MODEL-LICENSE` 是[仓库级 Apache-2.0 文本](https://github.com/onnx/models/blob/c5cae0f1942c8d7727372c7b1f6b485aa39e4421/LICENSE)。模型权重、ImageNet 数据和标签的权利范围需分别核实。
- [Matplotlib v3.10.0 样图](https://github.com/matplotlib/matplotlib/blob/v3.10.0/lib/matplotlib/mpl-data/sample_data/grace_hopper.jpg) 使用 Grace Hopper 的美国海军肖像。[原始照片说明](https://commons.wikimedia.org/wiki/File%3ACommodore_Grace_M._Hopper%2C_USN_%28covered%29.jpg) 标注美国公有领域。第二张样图由浏览器水平翻转生成。模型只输出 ImageNet 类别。
