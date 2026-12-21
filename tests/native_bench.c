// Linux: cc -std=c11 -O2 -pthread tests/native_bench.c mooncallback.c -Wl,--wrap=malloc -o native_bench
// Add -DBATCH=8 to compare batch submission and removal with single-event calls.
#ifndef BATCH
#define BATCH 1
#endif
_Static_assert(BATCH >= 1 && BATCH <= 32, "batch size must be 1..32");
#define _POSIX_C_SOURCE 200809L
#include "../mooncallback.h"
#include <inttypes.h>
#include <pthread.h>
#include <sched.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

#define CHECK(expr) do { if (!(expr)) { fprintf(stderr, "%d: %s\n", __LINE__, #expr); exit(1); } } while (0)

enum { max_producers = 8, max_items = 1024, max_bytes = 16 << 20 };
typedef struct {
  uint64_t sent;
  uint32_t id, seq;
} sample;
typedef struct {
  uint32_t id, count;
  size_t size;
  unsigned char *data;
  uint64_t retries, allocations, allocated_bytes;
} producer;

static mooncallback_context *queue;
static pthread_barrier_t ready;
// Count direct malloc calls on posting threads without a shared atomic counter.
static _Thread_local producer *current;
void *__real_malloc(size_t size);
void *__wrap_malloc(size_t size) {
  void *ptr = __real_malloc(size);
  if (current && ptr) {
    current->allocations++;
    current->allocated_bytes += size;
  }
  return ptr;
}

static uint64_t ns(clockid_t clock) {
  struct timespec t;
  CHECK(clock_gettime(clock, &t) == 0);
  return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

static void sync_start(void) {
  int r = pthread_barrier_wait(&ready);
  CHECK(r == 0 || r == PTHREAD_BARRIER_SERIAL_THREAD);
}

static void *post_all(void *arg) {
  producer *p = arg;
#if BATCH > 1
  mooncallback_message messages[BATCH];
  for (size_t j = 0; j < BATCH; j++)
    messages[j] = (mooncallback_message){p->id, 1, p->data + j * p->size, p->size};
#endif
  sync_start();
  current = p;
  for (uint32_t seq = 0; seq < p->count;) {
    // A partial batch advances only by the accepted prefix. Retried items get a fresh stamp.
    size_t count = p->count - seq < BATCH ? p->count - seq : BATCH;
    uint64_t sent = ns(CLOCK_MONOTONIC);
    for (size_t j = 0; j < count; j++) {
      sample s = {sent, p->id, seq + (uint32_t)j};
      memcpy(p->data + j * p->size, &s, sizeof s);
    }
#if BATCH == 1
    mooncallback_result r = mooncallback_post(queue, p->id, 1, p->data, p->size);
    size_t accepted = r == MOONCALLBACK_ACCEPTED;
#else
    size_t accepted = 0;
    mooncallback_result r = mooncallback_post_batch(queue, messages, count, &accepted);
#endif
    CHECK(accepted <= count && r == (accepted == count ? MOONCALLBACK_ACCEPTED : MOONCALLBACK_FULL));
    seq += (uint32_t)accepted;
    if (r == MOONCALLBACK_FULL) {
      p->retries++;
      sched_yield();
    }
  }
  current = NULL;
  return NULL;
}

static int compare(const void *a, const void *b) {
  uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
  return (x > y) - (x < y);
}

static void run(unsigned n, size_t size, unsigned total) {
  pthread_t threads[max_producers];
  producer workers[max_producers] = {0};
  unsigned next[max_producers] = {0};
  uint64_t *latency = malloc(total * sizeof *latency);
  queue = mooncallback_create(max_items, max_bytes, size);
  CHECK(queue && latency && size >= sizeof(sample) && total % n == 0);
#ifdef RECYCLE
  mooncallback_set_cache_limit(queue, max_bytes);
#endif
  CHECK(pthread_barrier_init(&ready, NULL, n + 1) == 0);
  for (unsigned i = 0; i < n; i++) {
    producer *p = &workers[i];
    p->id = i;
    p->count = total / n;
    p->size = size;
    p->data = malloc(BATCH * size);
    CHECK(p->data);
    memset(p->data, i + 1, BATCH * size);
    mooncallback_retain(queue);
    CHECK(pthread_create(&threads[i], NULL, post_all, p) == 0);
  }

  uint64_t cpu = ns(CLOCK_PROCESS_CPUTIME_ID), start = ns(CLOCK_MONOTONIC);
  sync_start();
  for (unsigned i = 0; i < total;) {
    mooncallback_event *events[BATCH];
#if BATCH == 1
    events[0] = mooncallback_pop(queue);
    size_t count = events[0] != NULL;
#else
    size_t count = mooncallback_pop_batch(queue, events, BATCH);
#endif
    if (!count) {
      CHECK(mooncallback_wait_status(queue, 10000) == 1);
      continue;
    }
    uint64_t end = ns(CLOCK_MONOTONIC);
    CHECK(count <= BATCH && count <= total - i);
    for (size_t j = 0; j < count; j++) {
      mooncallback_event *e = events[j];
      CHECK(e && mooncallback_event_length(e) == size);
      const unsigned char *data = mooncallback_event_data(e);
      sample s;
      memcpy(&s, data, sizeof s);
      CHECK(s.id < n && s.id == mooncallback_event_id(e) && mooncallback_event_generation(e) == 1);
      CHECK(s.seq == next[s.id] && s.sent >= start && s.sent <= end);
      if (size > sizeof s) CHECK(data[size - 1] == s.id + 1);
      next[s.id]++;
      latency[i++] = end - s.sent;
#ifdef RECYCLE
      mooncallback_recycle(queue, e);
#else
      mooncallback_event_free(e);
#endif
    }
  }
  double seconds = (ns(CLOCK_MONOTONIC) - start) / 1e9;
  double cpu_seconds = (ns(CLOCK_PROCESS_CPUTIME_ID) - cpu) / 1e9;
  struct rusage usage;
  CHECK(getrusage(RUSAGE_SELF, &usage) == 0);
  uint64_t retries = 0, allocations = 0, bytes = 0;
  for (unsigned i = 0; i < n; i++) {
    CHECK(pthread_join(threads[i], NULL) == 0);
    CHECK(next[i] == workers[i].count);
    retries += workers[i].retries;
    allocations += workers[i].allocations;
    bytes += workers[i].allocated_bytes;
    free(workers[i].data);
    mooncallback_release(queue);
  }
  uint64_t rejected = mooncallback_counter(queue, 1);
  CHECK(mooncallback_counter(queue, 0) == total && rejected == retries);
  CHECK(!mooncallback_counter(queue, 2) && !mooncallback_counter(queue, 3));
  mooncallback_release(queue);
  CHECK(pthread_barrier_destroy(&ready) == 0);
  qsort(latency, total, sizeof *latency, compare);
  printf("%u,%d,%zu,%u,%.6f,%.0f,%.3f,%.3f,%.6f,%.1f,%ld,%" PRIu64 ",%" PRIu64 ",%" PRIu64 ",%" PRIu64 "\n",
         n, BATCH, size, total, seconds, total / seconds, latency[total / 2 - 1] / 1e3,
         latency[(total * 99 + 99) / 100 - 1] / 1e3, cpu_seconds, 100 * cpu_seconds / seconds,
         usage.ru_maxrss, allocations, bytes, rejected, retries);
  free(latency);
}

int main(void) {
  const struct { unsigned size, total; } cases[] = {
    {16, 200000}, {4096, 65536}, {65536, 4096}, {1048576, 256}
  };
  puts("producers,batch,payload_B,delivered,seconds,delivered_s,post_to_pop_p50_us,p99_us,"
       "cpu_s,cpu_pct,peak_rss_KiB,post_mallocs,post_malloc_B,rejected,full_retries");
  fflush(stdout);
  // Linux ru_maxrss is a process high-water mark. Isolate each case before starting threads.
  for (size_t i = 0; i < sizeof cases / sizeof *cases; i++) {
    for (unsigned n = 1; n <= max_producers; n *= 2) {
      pid_t pid = fork();
      CHECK(pid >= 0);
      if (!pid) {
        run(n, cases[i].size, cases[i].total);
        return 0;
      }
      int status;
      CHECK(waitpid(pid, &status, 0) == pid && WIFEXITED(status) && WEXITSTATUS(status) == 0);
    }
  }
  return 0;
}
