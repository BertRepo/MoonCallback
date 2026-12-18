#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#endif
#include "../../mooncallback.h"
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
static HANDLE worker;
#define PRODUCE DWORD WINAPI
static uint64_t now_ns(void) {
  LARGE_INTEGER t, f;
  if (!QueryPerformanceFrequency(&f) || !QueryPerformanceCounter(&t)) abort();
  return (t.QuadPart / f.QuadPart) * 1000000000ULL +
         (t.QuadPart % f.QuadPart) * 1000000000ULL / f.QuadPart;
}
#else
#include <pthread.h>
#include <sched.h>
#include <time.h>
static pthread_t worker;
#define PRODUCE void *
static uint64_t now_ns(void) {
  struct timespec ts;
  if (clock_gettime(CLOCK_MONOTONIC, &ts)) abort();
  return (uint64_t)ts.tv_sec * 1000000000 + ts.tv_nsec;
}
#endif

/* One run per process. Only the owner writes latency, only the worker writes full. */
enum { count = 200000 };
typedef struct {
  uint64_t sent;
  uint32_t seq, check;
} sample;
static uint64_t latency[count], full, start;
static uint32_t id, generation;

static PRODUCE produce(void *arg) {
  mooncallback_context *q = arg;
  for (uint32_t i = 0; i < count; i++) {
    sample s = {0, i, 0};
    for (;;) {
      s.sent = now_ns();
      s.check = i ^ (uint32_t)s.sent ^ (uint32_t)(s.sent >> 32);
      mooncallback_result r = mooncallback_post(q, id, generation, &s, sizeof s);
      if (r == MOONCALLBACK_ACCEPTED) break;
      if (r != MOONCALLBACK_FULL) abort();
      full++;
#ifdef _WIN32
      SwitchToThread();
#else
      sched_yield();
#endif
    }
  }
  mooncallback_release(q);
  return 0;
}

int32_t mooncallback_bench_begin(mooncallback_context *q, int32_t slot, int32_t gen) {
  id = slot;
  generation = gen;
  mooncallback_retain(q);
  start = now_ns();
#ifdef _WIN32
  worker = CreateThread(NULL, 0, produce, q, 0, NULL);
  if (worker) return count;
#else
  if (!pthread_create(&worker, NULL, produce, q)) return count;
#endif
  mooncallback_release(q);
  return -1;
}

int32_t mooncallback_bench_record(const unsigned char *data, int32_t len, int32_t seq) {
  uint64_t end = now_ns();
  sample s;
  if (len != (int32_t)sizeof s || seq < 0 || seq >= count) return 0;
  memcpy(&s, data, sizeof s);
  if (s.seq != (uint32_t)seq || s.sent < start || s.sent > end ||
      s.check != (s.seq ^ (uint32_t)s.sent ^ (uint32_t)(s.sent >> 32))) return 0;
  latency[seq] = end - s.sent;
  return 1;
}

static int compare(const void *a, const void *b) {
  uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
  return (x > y) - (x < y);
}

void mooncallback_bench_report(uint64_t retries) {
#ifdef _WIN32
  if (WaitForSingleObject(worker, 5000) != WAIT_OBJECT_0 || !CloseHandle(worker)) abort();
#else
  if (pthread_join(worker, NULL)) abort();
#endif
  double seconds = (now_ns() - start) / 1e9;
  if (retries != full || seconds <= 0) abort();
  qsort(latency, count, sizeof *latency, compare);
  printf("C -> MoonBit delivered=%d full_retries=%" PRIu64 " seconds=%.6f delivered_s=%.0f "
         "post_to_handler_p50_us=%.3f p99_us=%.3f\n", count, full, seconds,
         count / seconds, latency[count / 2 - 1] / 1e3, latency[count * 99 / 100 - 1] / 1e3);
}
