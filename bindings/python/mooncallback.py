"""Worker notifications for one consuming thread."""
from queue import Full
from threading import current_thread

import _mooncallback as _native

ABI_VERSION = _native.ABI_VERSION


class Closed(RuntimeError):
    """Posting has stopped or the closed queue has been drained."""


class Released(Closed):
    """The queue has been released."""


class Oversize(ValueError):
    """The message cannot fit even in an empty queue."""


class Queue:
    def __init__(self, items=1024, max_bytes=1048576, max_message=65536):
        self._owner = current_thread()
        self._handle = _native.create(items, max_bytes, max_message)

    def _active(self):
        handle = self._handle
        if handle is None:
            raise Released('queue released')
        return handle

    def post(self, id, generation, data):
        """Copy bytes into the FIFO or raise immediately."""
        for value in (id, generation):
            if type(value) is not int or not 0 <= value <= 0xffffffff:
                raise ValueError('id and generation must be unsigned 32-bit integers')
        status = _native.post(self._active(), id, generation, data)
        if status == _native.FULL:
            raise Full('queue full')
        if status == _native.OVERSIZE:
            raise Oversize('message too large')
        if status == _native.CLOSED:
            raise Closed('queue closed')
        if status == _native.NOMEM:
            raise MemoryError()
        if status != _native.ACCEPTED:
            raise RuntimeError(f'post failed with status {status}')

    def get(self, timeout_ms=-1):
        """Return (id, generation, bytes) on the creator thread."""
        if current_thread() is not self._owner:
            raise RuntimeError('only the creating thread may consume events')
        event = _native.get(self._active(), timeout_ms)
        if event is None:
            raise Closed('closed queue drained')
        return event

    def close(self):
        handle = self._handle
        if handle is not None:
            _native.close(handle)

    def release(self):
        self.close()
        # In-flight calls hold their own references to the capsule.
        self._handle = None

    def __enter__(self):
        self._active()
        return self

    def __exit__(self, *exc):
        self.release()
