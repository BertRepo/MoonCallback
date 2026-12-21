#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "../mooncallback.h"
#ifdef NDEBUG
#undef NDEBUG /* These tests execute API calls inside assertions. */
#endif
#include <assert.h>
#include <stdio.h>
#include <string.h>
extern void *mooncallback_fixture_start(mooncallback_context *, int, int, int);
extern void mooncallback_fixture_join(void *);
#ifdef _WIN32
#include <windows.h>
typedef HANDLE test_thread;
#define THREAD_FN DWORD WINAPI
static test_thread launch(LPTHREAD_START_ROUTINE run, void *arg) {
  HANDLE thread = CreateThread(NULL, 0, run, arg, 0, NULL);
  assert(thread);
  return thread;
}
static void join(test_thread thread) {
  assert(WaitForSingleObject(thread, INFINITE) == WAIT_OBJECT_0);
  assert(CloseHandle(thread));
}
static void delay(void) { Sleep(50); }
#else
#include <pthread.h>
#include <time.h>
typedef pthread_t test_thread;
#define THREAD_FN void *
static test_thread launch(void *(*run)(void *), void *arg) {
  pthread_t thread;
  assert(pthread_create(&thread, NULL, run, arg) == 0);
  return thread;
}
static void join(test_thread thread) {
  assert(pthread_join(thread, NULL) == 0);
}
static void delay(void) {
  struct timespec interval = {0, 50000000L};
  nanosleep(&interval, NULL);
}
#endif

#ifdef _WIN32
typedef HANDLE wait_source;
static wait_source borrow_source(mooncallback_context *q) {
  HANDLE source = mooncallback_wait_handle(q);
  assert(source != NULL);
  return source;
}
static void check_ready(wait_source source, int ready) {
  DWORD expected = ready ? WAIT_OBJECT_0 : WAIT_TIMEOUT;
  assert(WaitForSingleObject(source, 0) == expected);
}
#elif defined(__linux__)
#include <poll.h>
typedef int wait_source;
static wait_source borrow_source(mooncallback_context *q) {
  int source = mooncallback_poll_fd(q);
  assert(source >= 0);
  return source;
}
static void check_ready(wait_source source, int ready) {
  struct pollfd pfd = {source, POLLIN, 0};
  assert(poll(&pfd, 1, 0) == ready);
  assert(pfd.revents == (ready ? POLLIN : 0));
}
#endif

#if defined(_WIN32) || defined(__linux__)
static void test_wait_source(void) {
  mooncallback_context *q = mooncallback_create(2, 2, 1);
  wait_source source;
  mooncallback_event *e;
  assert(q);
  source = borrow_source(q);
  check_ready(source, 0);
  assert(mooncallback_post(q, 1, 1, "a", 1) == MOONCALLBACK_ACCEPTED);
  check_ready(source, 1);
  assert(mooncallback_post(q, 1, 1, "b", 1) == MOONCALLBACK_ACCEPTED);
  e = mooncallback_pop(q);
  assert(e);
  mooncallback_event_free(e);
  check_ready(source, 1);
  e = mooncallback_pop(q);
  assert(e);
  mooncallback_event_free(e);
  check_ready(source, 0);
  mooncallback_close(q);
  check_ready(source, 1);
  check_ready(source, 1);
  assert(mooncallback_wait(q, 0) == -1);
  mooncallback_release(q);

  q = mooncallback_create(1, 1, 1);
  assert(q && mooncallback_post(q, 1, 1, NULL, 0) == MOONCALLBACK_ACCEPTED);
  source = borrow_source(q);
  check_ready(source, 1);
  mooncallback_close(q);
  check_ready(source, 1);
  e = mooncallback_pop(q);
  assert(e);
  mooncallback_event_free(e);
  check_ready(source, 1); /* Last pop must not reset a closed source. */
  assert(mooncallback_wait(q, 0) == -1);
  mooncallback_release(q);
  q = mooncallback_create(1, 1, 1);
  assert(q);
  mooncallback_close(q);
  source = borrow_source(q);
  check_ready(source,
              1); /* Lazy creation must also observe an earlier close. */
  mooncallback_release(q);
  puts("native wait source: level readiness, lazy acquisition and sticky close "
       "passed");
}
#endif

static THREAD_FN delayed_post(void *arg) {
  mooncallback_context *q = (mooncallback_context *)arg;
  assert(!mooncallback_is_owner_thread(q));
  delay();
  assert(mooncallback_post(q, 1, 1, "wake", 4) == MOONCALLBACK_ACCEPTED);
  mooncallback_release(q);
  return 0;
}
static THREAD_FN delayed_close(void *arg) {
  mooncallback_context *q = (mooncallback_context *)arg;
  delay();
  mooncallback_close(q);
  mooncallback_release(q);
  return 0;
}
static void test_wait(void) {
  mooncallback_context *q = mooncallback_create(2, 8, 4);
  test_thread thread;
  mooncallback_event *e;
  assert(q);
  mooncallback_retain(q);
  assert(mooncallback_is_owner_thread(q));
  thread = launch(delayed_post, q);
  assert(mooncallback_wait(q, -1) == 1);
  e = mooncallback_pop(q);
  assert(e && mooncallback_event_length(e) == 4 &&
         memcmp(mooncallback_event_data(e), "wake", 4) == 0);
  mooncallback_event_free(e);
  join(thread);
  assert(mooncallback_wait(q, 2) == 0);
  mooncallback_retain(q);
  thread = launch(delayed_close, q);
  assert(mooncallback_wait(q, -1) == -1);
  join(thread);
  assert(mooncallback_wait(q, 0) == -1);
  mooncallback_release(q);
  puts("native wait: delayed post and close wake indefinite wait; finite "
       "timeout passed");
}

static void test_capacity(void) {
  unsigned char copy[4] = {1, 2, 3, 4};
  mooncallback_context *q = mooncallback_create(2, 4, 8);
  mooncallback_event *e;
  assert(q);
  assert(mooncallback_post(q, 0, 0, "12345", 5) == MOONCALLBACK_OVERSIZE);
  assert(mooncallback_post(q, 0, 0, NULL, 1) == MOONCALLBACK_INVALID);
  assert(mooncallback_post(q, 7, 9, copy, 4) == MOONCALLBACK_ACCEPTED);
  memset(copy, 0, 4);
  assert(mooncallback_post(q, 0, 0, "a", 1) == MOONCALLBACK_FULL); /* byte limit only */
  assert(mooncallback_wait(q, 0) == 1);
  e = mooncallback_pop(q);
  assert(e && mooncallback_event_id(e) == 7 && mooncallback_event_generation(e) == 9 &&
         mooncallback_event_length(e) == 4);
  assert(memcmp(mooncallback_event_data(e), "\x01\x02\x03\x04", 4) == 0);
  mooncallback_event_free(e);
  assert(mooncallback_post(q, 0, 0, "a", 1) == MOONCALLBACK_ACCEPTED); /* retry after drain */
  assert(mooncallback_post(q, 1, 0, NULL, 0) == MOONCALLBACK_ACCEPTED);
  assert(mooncallback_post(q, 2, 0, NULL, 0) == MOONCALLBACK_FULL); /* item limit only */
  mooncallback_close(q);
  assert(mooncallback_post(q, 0, 0, NULL, 0) == MOONCALLBACK_CLOSED);
  assert(mooncallback_counter(q, 0) == 3 && mooncallback_counter(q, 1) == 5);
  assert(mooncallback_counter(q, 2) == 2 && mooncallback_counter(q, 3) == 1);
  assert(mooncallback_wait(q, -1) == 1 && mooncallback_wait(q, 0) == 1);
  e = mooncallback_pop(q);
  assert(e && mooncallback_event_length(e) == 1 && mooncallback_event_data(e)[0] == 'a');
  mooncallback_event_free(e);
  assert(mooncallback_wait(q, 0) == 1 && mooncallback_counter(q, 3) == 0);
  e = mooncallback_pop(q);
  assert(e && mooncallback_event_id(e) == 1 && mooncallback_event_length(e) == 0);
  mooncallback_event_free(e);
  assert(mooncallback_wait(q, 0) == -1 && mooncallback_pop(q) == NULL);
  mooncallback_release(q);
  q = mooncallback_create(2, 8, 4);
  assert(q && mooncallback_post(q, 0, 0, "12345", 5) == MOONCALLBACK_OVERSIZE);
  mooncallback_release(q);
  puts("native capacity: oversize, retryable overload and pending before "
       "closed passed");
}

enum { PRODUCERS = 4, ATTEMPTS = 100000 };
typedef struct producer {
  mooncallback_context *q;
  uint32_t id;
  unsigned char accepted[ATTEMPTS];
} producer;
static THREAD_FN produce(void *arg) {
  producer *p = (producer *)arg;
  uint32_t i;
  for (i = 0; i < ATTEMPTS; i++) {
    unsigned char bytes[4] = {(unsigned char)i, (unsigned char)(i >> 8),
                              (unsigned char)(i >> 16), (unsigned char)p->id};
    mooncallback_result result = mooncallback_post(p->q, p->id, 10 + p->id, bytes, sizeof(bytes));
    assert(result == MOONCALLBACK_ACCEPTED || result == MOONCALLBACK_FULL);
    p->accepted[i] = (unsigned char)(result == MOONCALLBACK_ACCEPTED);
  }
  mooncallback_release(p->q);
  return 0;
}
static void test_stress(void) {
  static producer producers[PRODUCERS];
  static unsigned char seen[PRODUCERS][ATTEMPTS];
  uint32_t next[PRODUCERS] = {0};
  test_thread workers[PRODUCERS];
  mooncallback_context *q = mooncallback_create(32, 128, 4);
  uint64_t delivered = 0, accepted, rejected;
  uint32_t i;
  assert(q);
  for (i = 0; i < PRODUCERS; i++) {
    producers[i].q = q;
    producers[i].id = i;
    mooncallback_retain(q);
    workers[i] = launch(produce, &producers[i]);
  }
  /* Do not drain until the bounded queue has actually rejected a post. */
  while (mooncallback_counter(q, 1) == 0) {
    assert(mooncallback_counter(q, 2) <= 32);
  }
  assert(mooncallback_counter(q, 2) == 32 && mooncallback_counter(q, 3) == 128);
  for (;;) {
    mooncallback_event *e;
    int done = mooncallback_counter(q, 0) + mooncallback_counter(q, 1) == PRODUCERS * ATTEMPTS;
    if (!done)
      assert(mooncallback_wait(q, 10) >= 0);
    while ((e = mooncallback_pop(q)) != NULL) {
      uint32_t id = mooncallback_event_id(e), seq;
      const unsigned char *bytes = mooncallback_event_data(e);
      assert(id < PRODUCERS && mooncallback_event_generation(e) == 10 + id &&
             mooncallback_event_length(e) == 4);
      assert(bytes[3] == id);
      seq = (uint32_t)bytes[0] | ((uint32_t)bytes[1] << 8) |
            ((uint32_t)bytes[2] << 16);
      assert(seq < ATTEMPTS && seq >= next[id] && !seen[id][seq]);
      next[id] = seq + 1;
      seen[id][seq] = 1;
      delivered++;
      mooncallback_event_free(e);
    }
    if (done)
      break;
  }
  for (i = 0; i < PRODUCERS; i++) {
    join(workers[i]);
    /* Producers write their own results. Only read them after join. */
    assert(memcmp(producers[i].accepted, seen[i], sizeof(seen[i])) == 0);
  }
  accepted = mooncallback_counter(q, 0);
  rejected = mooncallback_counter(q, 1);
  assert(accepted == delivered && rejected > 0 &&
         accepted + rejected == PRODUCERS * ATTEMPTS);
  assert(mooncallback_counter(q, 2) == 0 && mooncallback_counter(q, 3) == 0);
  printf("native stress: attempted=%d accepted=%llu rejected=%llu "
         "delivered=%llu\n",
         PRODUCERS * ATTEMPTS, (unsigned long long)accepted,
         (unsigned long long)rejected, (unsigned long long)delivered);
  mooncallback_release(q);
}
#ifdef __linux__
#include <unistd.h>
enum cancel_op { WAIT_FOREVER, WAIT_TIMED, SIGNAL_POST, SIGNAL_CLOSE, RESET_POP };
static pthread_barrier_t cancel_gate;
static enum cancel_op operation;
static void *cancel_worker(void *arg) {
  mooncallback_context *q = arg;
  /* A barrier is not a cancellation point. Deliver the pending request at
   * the wait, or after the whole readiness transition has completed. */
  pthread_barrier_wait(&cancel_gate);
  switch (operation) {
  case WAIT_FOREVER:
  case WAIT_TIMED:
    (void)mooncallback_wait(q, operation == WAIT_FOREVER ? -1 : 60000);
    assert(0 && "wait returned before cancellation");
    break;
  case SIGNAL_POST:
    assert(mooncallback_post(q, 1, 1, NULL, 0) == MOONCALLBACK_ACCEPTED);
    break;
  case SIGNAL_CLOSE:
    mooncallback_close(q);
    break;
  case RESET_POP:
    mooncallback_event_free(mooncallback_pop(q));
    break;
  }
  pthread_testcancel();
  return NULL;
}
static void test_cancel(void) {
  alarm(15); /* Bound both a stuck join and a lock left held after join. */
  assert(!pthread_barrier_init(&cancel_gate, NULL, 2));
  for (operation = WAIT_FOREVER; operation <= RESET_POP; operation++) {
    mooncallback_context *q = mooncallback_create(1, 1, 1);
    void *status;
    assert(q);
    int fd = borrow_source(q);
    if (operation == RESET_POP)
      assert(mooncallback_post(q, 1, 1, NULL, 0) == MOONCALLBACK_ACCEPTED);
    mooncallback_retain(q);
    pthread_t t = launch(cancel_worker, q);
    assert(!pthread_cancel(t));
    pthread_barrier_wait(&cancel_gate);
    assert(!pthread_join(t, &status) && status == PTHREAD_CANCELED);
    mooncallback_release(q); /* Reclaim the worker reference after cancellation. */
    check_ready(fd, operation == SIGNAL_POST || operation == SIGNAL_CLOSE);
    assert(mooncallback_wait(q, 0) == (operation == SIGNAL_POST ? 1 :
                            operation == SIGNAL_CLOSE ? -1 : 0));
    mooncallback_close(q);
    check_ready(fd, 1);
    mooncallback_release(q);
  }
  assert(!pthread_barrier_destroy(&cancel_gate));
  alarm(0);
  puts("native cancellation: both waits and eventfd post/close/pop passed");
}
#endif

static void expect_sample(mooncallback_context *q, uint32_t id, uint32_t generation,
                          const char *data) {
  mooncallback_event *e = mooncallback_pop(q);
  assert(e && mooncallback_event_id(e) == id && mooncallback_event_generation(e) == generation);
  assert(mooncallback_event_length(e) == strlen(data));
  assert(!memcmp(mooncallback_event_data(e), data, strlen(data)));
  mooncallback_event_free(e);
}
static void test_latest(void) {
  mooncallback_context *q = mooncallback_create(4, 8, 8);
  char data[] = "last";
  assert(q);
#if defined(_WIN32) || defined(__linux__)
  wait_source source = borrow_source(q);
  check_ready(source, 0);
#endif
  assert(mooncallback_post_latest(q, 1, 1, "a", 1) == MOONCALLBACK_ACCEPTED);
  assert(mooncallback_post(q, 1, 1, "b", 1) == MOONCALLBACK_ACCEPTED);
  assert(mooncallback_post_latest(q, 2, 1, "c", 1) == MOONCALLBACK_ACCEPTED);
  assert(mooncallback_post_latest(q, 1, 2, "d", 1) == MOONCALLBACK_ACCEPTED);
  assert(mooncallback_post_latest(q, 1, 1, data, 4) == MOONCALLBACK_ACCEPTED);
  memset(data, 0, sizeof(data));
  assert(mooncallback_post_latest(q, 1, 1, "123456", 6) == MOONCALLBACK_FULL);
  assert(mooncallback_post_latest(q, 2, 2, NULL, 0) == MOONCALLBACK_FULL);
  assert(mooncallback_counter(q, 0) == 5 && mooncallback_counter(q, 1) == 2);
  assert(mooncallback_counter(q, 2) == 4 && mooncallback_counter(q, 3) == 7);
  assert(mooncallback_counter(q, 4) == 1 && mooncallback_wait(q, 0) == 1);
  expect_sample(q, 1, 1, "b");
  expect_sample(q, 2, 1, "c");
  expect_sample(q, 1, 2, "d");
#if defined(_WIN32) || defined(__linux__)
  check_ready(source, 1);
#endif
  expect_sample(q, 1, 1, "last");
  assert(mooncallback_wait(q, 0) == 0 && mooncallback_counter(q, 3) == 0);
#if defined(_WIN32) || defined(__linux__)
  check_ready(source, 0);
#endif
  mooncallback_close(q);
  assert(mooncallback_post_latest(q, 1, 1, NULL, 0) == MOONCALLBACK_CLOSED);
  mooncallback_release(q);
}

typedef struct {
  mooncallback_context *q;
  uint32_t id;
} sampler;
static THREAD_FN sample_worker(void *arg) {
  sampler *p = arg;
  uint32_t i;
  for (i = 0; i < ATTEMPTS; i++)
    assert(mooncallback_post_latest(p->q, p->id, 1, &i, sizeof(i)) == MOONCALLBACK_ACCEPTED);
  mooncallback_release(p->q);
  return 0;
}
static void test_latest_stress(void) {
  sampler workers[PRODUCERS];
  test_thread threads[PRODUCERS];
  mooncallback_context *q = mooncallback_create(PRODUCERS, PRODUCERS * 4, 4);
  uint32_t i, seen = 0;
  assert(q);
  for (i = 0; i < PRODUCERS; i++) {
    workers[i].q = q;
    workers[i].id = i;
    mooncallback_retain(q);
    threads[i] = launch(sample_worker, &workers[i]);
  }
  for (i = 0; i < PRODUCERS; i++)
    join(threads[i]);
  assert(mooncallback_counter(q, 0) == PRODUCERS * ATTEMPTS && mooncallback_counter(q, 1) == 0);
  assert(mooncallback_counter(q, 4) == PRODUCERS * (ATTEMPTS - 1));
  for (i = 0; i < PRODUCERS; i++) {
    uint32_t value, id;
    mooncallback_event *e = mooncallback_pop(q);
    assert(e && mooncallback_event_length(e) == sizeof(value));
    id = mooncallback_event_id(e);
    assert(id < PRODUCERS && !(seen & (1u << id)));
    seen |= 1u << id;
    memcpy(&value, mooncallback_event_data(e), sizeof(value));
    assert(value == ATTEMPTS - 1);
    mooncallback_event_free(e);
  }
  assert(mooncallback_wait(q, 0) == 0 && mooncallback_counter(q, 2) == 0);
  mooncallback_release(q);
  printf("native latest: %d updates, %d final samples passed\n",
         PRODUCERS * ATTEMPTS, PRODUCERS);
}

/* A second library can declare AND define this symbol (nanomsg ABI). */
int nn_close(int socket);
int nn_close(int socket) { return socket; }

extern mooncallback_context *mooncallback_mb_create(int, int, int);
extern int mooncallback_mb_register(mooncallback_context *, int, int, int);
extern uint64_t mooncallback_mb_discard(mooncallback_context *, int, int);

static THREAD_FN post_until_cancelled(void *arg) {
  mooncallback_message pair[] = {{0, 1, "a", 1}, {0, 1, "b", 1}};
  for (;;) {
    size_t n;
    mooncallback_result rc = mooncallback_post_batch(arg, pair, 2, &n);
    if (rc == MOONCALLBACK_CANCELLED) {
      assert(n == 0);
      return 0;
    }
    assert(rc == MOONCALLBACK_FULL && n <= 1);
  }
}

static void test_retirement(void) {
  mooncallback_context *q = mooncallback_mb_create(1, 1, 1);
  assert(q && mooncallback_post(q, 0, 1, "x", 1) == MOONCALLBACK_INVALID);
  assert(mooncallback_mb_register(q, 0, 1, 1));
  assert(mooncallback_post(q, 0, 2, "x", 1) == MOONCALLBACK_INVALID);
  test_thread worker = launch(post_until_cancelled, q);
  assert(mooncallback_wait(q, 5000) == 1);
  assert(mooncallback_mb_discard(q, 0, 1) == 1);
  assert(mooncallback_mb_register(q, 0, 2, 1));
  mooncallback_message next = {0, 2, "y", 1};
  assert(mooncallback_post_batch(q, &next, 1, &next.len) == MOONCALLBACK_ACCEPTED);
  join(worker);
  mooncallback_event *e = mooncallback_pop(q);
  assert(e && mooncallback_event_generation(e) == 2 && mooncallback_event_length(e) == 1);
  mooncallback_event_free(e);
  mooncallback_release(q);
}

static void test_owned_frame(void) {
  const size_t size = 1920 * 1080 * 3;
  mooncallback_context *q = mooncallback_mb_create(1, (int)size, (int)size);
  assert(q && mooncallback_mb_register(q, 0, 1, 1));
  unsigned char *pixels;
  assert(!mooncallback_event_alloc(SIZE_MAX, &pixels));
  mooncallback_event *frame = mooncallback_event_alloc(size, &pixels);
  assert(frame && pixels);
  memset(pixels, 0x7f, size);
  assert(mooncallback_post(q, 0, 1, NULL, 0) == MOONCALLBACK_ACCEPTED);
  assert(mooncallback_post_owned(q, 0, 1, frame) == MOONCALLBACK_FULL);
  mooncallback_event_free(mooncallback_pop(q));
  assert(mooncallback_post_owned(q, 0, 1, frame) == MOONCALLBACK_ACCEPTED);
  mooncallback_event *received = mooncallback_pop(q);
  assert(received == frame && mooncallback_event_data(received) == pixels);
  assert(mooncallback_event_length(received) == size && pixels[size - 1] == 0x7f);
  assert(mooncallback_post_owned(q, 0, 1, received) == MOONCALLBACK_ACCEPTED);
  assert(mooncallback_mb_discard(q, 0, 1) == 1);
  frame = mooncallback_event_alloc(0, &pixels);
  assert(frame && mooncallback_post_owned(q, 0, 1, frame) == MOONCALLBACK_CANCELLED);
  mooncallback_close(q);
  assert(mooncallback_post_owned(q, 0, 1, frame) == MOONCALLBACK_CLOSED);
  mooncallback_event_free(frame);
  mooncallback_release(q);
}

static void test_batch(void) {
  mooncallback_context *q = mooncallback_create(2, 8, 4);
  mooncallback_message batch[] = {{1, 2, "a", 1}, {2, 3, NULL, 0}, {3, 4, "xyz", 3}};
  mooncallback_event *events[3];
  size_t n = 99;
  assert(q && mooncallback_post_batch(q, NULL, 0, &n) == MOONCALLBACK_ACCEPTED && n == 0);
  assert(mooncallback_post_batch(q, batch, 3, &n) == MOONCALLBACK_FULL && n == 2);
  assert(mooncallback_counter(q, 1) == 1 && mooncallback_wait(q, 0) == 1);
  assert(mooncallback_pop_batch(q, events, 1) == 1);
  assert(mooncallback_event_id(events[0]) == 1 && mooncallback_wait(q, 0) == 1);
  mooncallback_event_free(events[0]);
  assert(mooncallback_post_batch(q, batch + n, 1, &n) == MOONCALLBACK_ACCEPTED && n == 1);
  assert(mooncallback_pop_batch(q, events, 3) == 2);
  assert(mooncallback_event_length(events[0]) == 0 && mooncallback_event_id(events[0]) == 2);
  assert(mooncallback_event_id(events[1]) == 3 && mooncallback_event_generation(events[1]) == 4);
  assert(memcmp(mooncallback_event_data(events[1]), "xyz", 3) == 0);
  mooncallback_event_free(events[0]);
  mooncallback_event_free(events[1]);
  assert(mooncallback_wait(q, 0) == 0);
  batch[1].len = 1;
  assert(mooncallback_post_batch(q, batch, 3, &n) == MOONCALLBACK_INVALID && n == 1);
  mooncallback_close(q);
  assert(mooncallback_post_batch(q, batch, 3, &n) == MOONCALLBACK_CLOSED && n == 0);
  assert(mooncallback_pop_batch(q, events, 3) == 1);
  mooncallback_event_free(events[0]);
  assert(mooncallback_wait(q, 0) == -1);
  mooncallback_release(q);
}

int main(void) {
  int i, round;
  assert(nn_close(42) == 42);
  test_owned_frame();
  test_retirement();
  test_batch();
  test_latest();
  test_latest_stress();
#ifdef __linux__
  test_cancel();
#endif
  test_capacity();
  test_wait();
#if defined(_WIN32) || defined(__linux__)
  test_wait_source();
#endif
  test_stress();
  for (round = 0; round < 100; round++) {
    mooncallback_context *q = mooncallback_create(4, 16, 4);
    void *workers[4];
    assert(q);
    for (i = 0; i < 4; i++) {
      workers[i] = mooncallback_fixture_start(q, i, 1, 1000);
      assert(workers[i]);
    }
    mooncallback_close(q);
    mooncallback_release(q); /* owner gone; each worker retains a native lease */
    for (i = 0; i < 4; i++)
      mooncallback_fixture_join(workers[i]);
  }
  puts("native lifecycle: 100 close/release races x 4 workers passed");
  return 0;
}
