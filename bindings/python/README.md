# MoonCallback for Python

Worker threads send bytes to the thread that created the queue. The wheel includes the C queue and needs no runtime packages or separate MoonCallback installation.

```python
from threading import Thread
from mooncallback import Queue

with Queue() as events:
    worker = Thread(target=events.post, args=(7, 1, b"done"))
    worker.start()
    try:
        print(events.get(timeout_ms=2000))  # (7, 1, b'done')
    finally:
        worker.join()
```

`Queue(items=1024, max_bytes=1048576, max_message=65536)` bounds the event count, total payload bytes and bytes per message. All limits must be positive. `post(id, generation, data)` copies immutable `bytes`, including empty messages. Both numbers are unsigned 32-bit integers. A full queue raises `queue.Full`. `mooncallback.Oversize` means draining cannot make the message fit.

Only the creating thread can call `get()`. Negative timeouts wait indefinitely, zero polls, and an expired wait raises `TimeoutError`. Both posting and waiting release the GIL. An indefinite wait checks Python signals every 100 ms so Ctrl+C can interrupt the main thread.

Any thread can `close()` to wake the consumer and stop new posts. Drain remaining events before leaving `with`. Posting after close and reading a drained closed queue raise `mooncallback.Closed`. `release()` or leaving `with` closes the queue and discards unread events once in-flight calls finish. Later reads and posts raise `mooncallback.Released`. Both shutdown methods are idempotent.

## Build and verify

From the repository root, use a standard GIL build of CPython 3.8+ with development headers, pip and venv. Linux needs a C compiler and pthreads. Windows needs MSVC with the Windows SDK. If setuptools cannot find MSVC, open an x64 Developer Command Prompt and run `set DISTUTILS_USE_SDK=1` there. Build separately for each platform and architecture.

```sh
python -m pip install build "setuptools>=68" wheel
python -m build --no-isolation ./bindings/python --outdir dist
python -m pip install --no-index --find-links dist mooncallback
```

For CI, run the following after installing the build tools. Pass another Python executable to install the same `cp38-abi3` wheel in a second interpreter. Each run uses a fresh virtual environment and an offline install outside the checkout.

```sh
python bindings/python/verify.py
python3.10 bindings/python/verify.py python3.12
```

The build first creates a source archive with the ABI v2 C source, header and Apache license from the repository root. It then builds the wheel from that archive. To rebuild on another machine with the build tools installed, copy the archive there and run `python -m pip wheel --no-index --no-build-isolation --no-deps mooncallback-0.1.0.tar.gz`. CI checks the archived files against the originals and verifies the wheel license before running the consumer tests.
