package mooncallback;

import java.util.Objects;

/** A bounded native FIFO. Only post and shutdown may run on other threads. */
public final class Queue implements AutoCloseable {
    static { System.loadLibrary("mooncallback_jni"); }

    // Values follow mooncallback_result in ABI v2.
    public enum Result { ACCEPTED, FULL, OVERSIZE, CLOSED, INVALID, NOMEM, CANCELLED }
    private static final Result[] RESULTS = Result.values();

    public static final class Event {
        public final int id, generation;
        public final byte[] data;

        private Event(int id, int generation, byte[] data) {
            this.id = id;
            this.generation = generation;
            this.data = data;
        }
    }

    private final Thread owner = Thread.currentThread();
    private final int messageLimit;
    private boolean stopped;
    private long handle;

    public Queue(int items, int bytes, int maxMessage) {
        if (items <= 0 || bytes <= 0 || maxMessage <= 0)
            throw new IllegalArgumentException("Limits must be positive");
        messageLimit = Math.min(bytes, maxMessage);
        handle = create(items, bytes, maxMessage);
        if (handle == 0) throw new OutOfMemoryError("mooncallback_create");
    }

    private void checkOwner() {
        if (Thread.currentThread() != owner)
            throw new IllegalStateException("Expected queue owner");
    }

    /** Copies the payload before ACCEPTED. Treat id and generation as unsigned bit patterns. */
    public synchronized Result post(int id, int generation, byte[] data) {
        Objects.requireNonNull(data);
        if (stopped) return Result.CLOSED;
        if (data.length > messageLimit) return Result.OVERSIZE;
        return RESULTS[send(handle, id, generation, data)];
    }

    /** Stop accepting posts, wake waiters and keep pending events readable. */
    public synchronized void shutdown() {
        if (!stopped) {
            stop(handle);
            stopped = true;
        }
    }

    /** Negative waits indefinitely. Returns 1 for ready, 0 for timeout, -1 for closed and empty. */
    public int waitStatus(int timeoutMillis) {
        checkOwner();
        // Only the owner can release. Leave the monitor free for producers while waiting.
        int status = handle == 0 ? -1 : await(handle, timeoutMillis);
        if (status == -2) throw new IllegalStateException("Native wait failed");
        return status;
    }

    /** Returns a Java-owned event or null when empty. */
    public Event pop() {
        checkOwner();
        return handle == 0 ? null : take(handle);
    }

    /** Excludes in-flight posts and discards any remaining events. */
    @Override public synchronized void close() {
        checkOwner();
        if (handle != 0) {
            shutdown();
            release(handle);
            handle = 0;
        }
    }

    private static native long create(int items, int bytes, int maxMessage);
    private static native int send(long handle, int id, int generation, byte[] data);
    private static native int await(long handle, int timeoutMillis);
    private static native Event take(long handle);
    private static native void stop(long handle);
    private static native void release(long handle);
}
