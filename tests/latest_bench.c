#define _POSIX_C_SOURCE 200809L
#include "../mooncallback.h"
#include <stdlib.h>
#define CHECK(expr) do { if (!(expr)) abort(); } while (0)
#include <stdio.h>
#include <time.h>

static double now_ns(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
  return t.tv_sec * 1e9 + t.tv_nsec;
}

int main(void) {
  const unsigned rounds = 200000;
  for (unsigned n = 256; n <= 4096; n *= 4) {
    mooncallback_context *q = mooncallback_create(n, n * 4, 4);
    CHECK(q);
    for (unsigned i = 0; i < n; ++i)
      CHECK(mooncallback_post_latest(q, i, 1, &i, 4) == MOONCALLBACK_ACCEPTED);
    unsigned seed = 1;
    double start = now_ns();
    for (unsigned i = 0; i < rounds; ++i) {
      seed = seed * 1664525u + 1013904223u;
      unsigned id = (unsigned)(((uint64_t)seed * n) >> 32);
      CHECK(mooncallback_post_latest(q, id, 1, &i, 4) == MOONCALLBACK_ACCEPTED);
    }
    double elapsed = now_ns() - start;
    CHECK(mooncallback_counter(q, 2) == n && mooncallback_counter(q, 4) == rounds);
    printf("%u subscriptions: %.1f ns/update\n", n, elapsed / rounds);
    mooncallback_release(q);
  }
}
