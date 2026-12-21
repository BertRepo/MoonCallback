#define _POSIX_C_SOURCE 200809L
#include "../../mooncallback.h"
#include "../../extensions/request/request.h"
#include <errno.h>
#include <time.h>
#include <pthread.h>
#include <stdlib.h>

typedef struct {
  pthread_t thread;
  mooncallback_context *ctx;
  int32_t id, gen, input, result;
  mooncallback_call *call;
} Worker;

static void release_call(void *arg) { mooncallback_call_release(arg); }

int32_t example_cancel_thread(Worker *w) {
  void *result;
  if (pthread_cancel(w->thread) || pthread_join(w->thread, &result)) abort();
  free(w);
  return result == PTHREAD_CANCELED;
}

static void *ask(void *arg) {
  Worker *w = arg;
  char reply = 0;
  size_t n = 0;
  pthread_cleanup_push(release_call, w->call);
  w->result = mooncallback_call_wait(w->call, "?", 1, &reply, 1, &n, w->input);
  if (w->result == MC_REPLY_OK ? (n != 1 || reply != '!') : reply != 0) abort();
  pthread_cleanup_pop(1);
  return NULL;
}

Worker *example_ask(mooncallback_call *call, int32_t timeout) {
  size_t n;
  if (mooncallback_call_wait(call, NULL, 0, NULL, 0, &n, 1000) != MC_REPLY_OWNER) abort();
  Worker *w = calloc(1, sizeof *w);
  if (!w) abort();
  mooncallback_call_retain(call);
  w->call = call;
  w->input = timeout;
  if (pthread_create(&w->thread, NULL, ask, w)) abort();
  return w;
}

void example_pause(int32_t ms) {
  struct timespec delay = {ms / 1000, ms % 1000 * 1000000};
  while (nanosleep(&delay, &delay) && errno == EINTR) {}
}

static void *twice(void *arg) {
  Worker *w = arg;
  unsigned char reply = 2u * w->input;
  w->result = mooncallback_post(w->ctx, w->id, w->gen, &reply, 1);
  mooncallback_release(w->ctx);
  return NULL;
}

Worker *example_double(mooncallback_context *ctx, int32_t id, int32_t gen, int32_t n) {
  Worker *w = calloc(1, sizeof *w);
  if (!w) abort();
  mooncallback_retain(ctx);
  w->ctx = ctx;
  w->id = id;
  w->gen = gen;
  w->input = n;
  if (pthread_create(&w->thread, NULL, twice, w)) abort();
  return w;
}

int32_t example_join(Worker *w) {
  if (pthread_join(w->thread, NULL)) abort();
  int32_t result = w->result;
  free(w);
  return result;
}
