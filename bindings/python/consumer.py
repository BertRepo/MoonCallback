import sys
import threading
import time
import unittest
from concurrent.futures import ThreadPoolExecutor
from pathlib import Path
from queue import Full

import mooncallback
from mooncallback import Queue, Closed, Oversize, Released


class Consumer(unittest.TestCase):
    def test_install(self):
        self.assertIn(Path(sys.prefix), Path(mooncallback.__file__).parents)
        self.assertEqual(mooncallback.ABI_VERSION, 2)

    def test_interrupt_idle_wait(self):
        import _thread
        with Queue() as q:
            interrupt = threading.Timer(0.05, _thread.interrupt_main)
            interrupt.start()
            try:
                self.assertRaises(KeyboardInterrupt, q.get, -1)
            finally:
                interrupt.join()
            q.post(1, 2, b'live')
            self.assertEqual(q.get(), (1, 2, b'live'))

    def test_concurrent_fifo(self):
        barrier = threading.Barrier(5)
        with Queue(4000, 16000, 4) as q, ThreadPoolExecutor(4) as pool:
            def post(worker):
                barrier.wait(5)
                for i in range(1000):
                    q.post(worker, 0xffffffff, i.to_bytes(4, 'little'))

            jobs = [pool.submit(post, w) for w in range(4)]
            barrier.wait(5)
            counts = [0] * 4
            for _ in range(4000):
                worker, generation, data = q.get(5000)
                self.assertEqual(generation, 0xffffffff)
                self.assertEqual(data, counts[worker].to_bytes(4, 'little'))
                counts[worker] += 1
            for job in jobs:
                job.result()
            self.assertEqual(counts, [1000] * 4)

    def test_close_and_release(self):
        with Queue(2, 3, 3) as q:
            self.assertRaises(TimeoutError, q.get, 0)
            self.assertRaises(Oversize, q.post, 1, 0, b'long')
            q.post(1, 0, b'a\0b')
            self.assertRaises(Full, q.post, 1, 0, b'x')
            q.post(2, 1, b'')
            self.assertRaises(Full, q.post, 1, 0, b'')
            q.close()
            q.close()
            self.assertRaises(Closed, q.post, 1, 0, b'')
            self.assertEqual(q.get(), (1, 0, b'a\0b'))
            self.assertEqual(q.get(), (2, 1, b''))
            self.assertRaises(Closed, q.get)
        q.release()
        self.assertRaises(Released, q.post, 1, 1, b'')
        self.assertRaises(Released, q.get)

    def test_wake(self):
        with ThreadPoolExecutor(1) as pool:
            def delayed(call):
                time.sleep(0.03)
                call()

            for method in ('post', 'close', 'release'):
                with Queue() as q:
                    job = pool.submit(delayed, (lambda: q.post(7, 1, b'ok'))
                                      if method == 'post' else getattr(q, method))
                    if method == 'post':
                        self.assertEqual(q.get(3000), (7, 1, b'ok'))
                    else:
                        self.assertRaises(Closed, q.get, 3000)
                    job.result()

    def test_release_while_posting(self):
        q = Queue(512, 512, 1)
        ready = threading.Barrier(5)

        def produce():
            q.post(0, 1, b'x')
            ready.wait(5)
            while True:
                try:
                    q.post(0, 1, b'x')
                except Full:
                    time.sleep(0)
                except Closed:
                    return

        with ThreadPoolExecutor(4) as pool:
            jobs = [pool.submit(produce) for _ in range(4)]
            try:
                ready.wait(5)
                for _ in range(100):
                    self.assertEqual(q.get(3000), (0, 1, b'x'))
            finally:
                q.release()
            for job in jobs:
                job.result()

    def test_invalid(self):
        self.assertRaises(ValueError, Queue, 0, 1, 1)
        with Queue() as q, ThreadPoolExecutor(1) as pool:
            self.assertRaises(ValueError, q.post, -1, 0, b'')
            self.assertRaises(ValueError, q.post, 0, 2**32, b'')
            self.assertRaises(TypeError, q.post, 1, 1, 'bad')
            self.assertRaises(RuntimeError, pool.submit(q.get, 0).result)


if __name__ == '__main__':
    print(sys.version, flush=True)
    unittest.main(verbosity=2)
