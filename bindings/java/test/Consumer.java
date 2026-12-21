import java.util.Arrays;
import java.util.concurrent.CountDownLatch;
import java.util.concurrent.FutureTask;
import java.util.concurrent.TimeUnit;
import mooncallback.Queue;
import static mooncallback.Queue.Result.*;

public final class Consumer {
    private static void check(boolean ok) {
        if (!ok) throw new AssertionError();
    }

    private static void ownerOnly(Runnable action) {
        try {
            action.run();
            throw new AssertionError("Owner check missing");
        } catch (IllegalStateException expected) { }
    }

    private static void delivery() throws Exception {
        Queue.Event saved;
        try (Queue q = new Queue(2, 3, 3)) {
            check(q.waitStatus(0) == 0 && q.pop() == null);
            FutureTask<Void> worker = new FutureTask<>(() -> {
                ownerOnly(q::pop);
                ownerOnly(q::close);
                ownerOnly(() -> q.waitStatus(0));
                byte[] sample = {1, 0, -1};
                check(q.post(7, -1, new byte[4]) == OVERSIZE);
                check(q.post(7, -1, sample) == ACCEPTED);
                sample[0] = 9;
                check(q.post(8, 3, new byte[0]) == ACCEPTED);
                check(q.post(9, 3, new byte[0]) == FULL);
                q.shutdown();
                check(q.post(9, 3, sample) == CLOSED);
                return null;
            });
            new Thread(worker).start();
            check(q.waitStatus(5000) == 1);
            worker.get(5, TimeUnit.SECONDS);
            saved = q.pop();
            check(saved.id == 7 && saved.generation == -1);
            Queue.Event empty = q.pop();
            check(empty.id == 8 && empty.generation == 3 && empty.data.length == 0);
            check(q.pop() == null && q.waitStatus(0) == -1);
        }
        check(Arrays.equals(saved.data, new byte[] {1, 0, -1}));
    }

    private static void limits(int bytes, int maxMessage) {
        byte[] large = new byte[1024 * 1024];
        Queue q = new Queue(1, bytes, maxMessage);
        try (Queue queue = q) {
            check(queue.post(1, 2, new byte[4]) == OVERSIZE);
            check(queue.post(1, 2, large) == OVERSIZE);
            check(queue.post(1, 2, new byte[3]) == ACCEPTED);
            queue.shutdown();
            check(queue.post(1, 2, large) == CLOSED);
        }
        check(q.post(1, 2, large) == CLOSED);
    }

    private static void closeRace() throws Exception {
        Queue q = new Queue(16, 16, 1);
        CountDownLatch started = new CountDownLatch(1);
        FutureTask<Void> worker = new FutureTask<>(() -> {
            byte[] data = {42};
            check(q.post(0, 0, data) == ACCEPTED);
            started.countDown();
            while (q.post(0, 0, data) != CLOSED) Thread.yield();
            return null;
        });
        Thread thread = new Thread(worker);
        thread.setDaemon(true);
        thread.start();
        try {
            check(started.await(5, TimeUnit.SECONDS));
        } finally {
            q.close();
        }
        worker.get(5, TimeUnit.SECONDS);
        q.close();
        check(q.pop() == null && q.waitStatus(0) == -1);
    }

    public static void main(String[] args) throws Exception {
        limits(3, 8);
        limits(8, 3);
        delivery();
        for (int i = 0; i < 100; i++) closeRace();
        System.out.println("Java JNI delivery and 100 close races passed");
    }
}
