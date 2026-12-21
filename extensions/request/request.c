#define _POSIX_C_SOURCE 200809L
#include "request.h"
#include "../../mooncallback.h"
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <stdlib.h>
#include <time.h>

uint64_t mooncallback_request_now(void) {
  struct timespec t;
  if (clock_gettime(CLOCK_MONOTONIC, &t)) abort();
  return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}

struct mooncallback_call {
  atomic_uint refs;
  mooncallback_context *ctx;
  uint32_t id, gen;
  pthread_mutex_t mutex;
  pthread_cond_t changed;
  uint64_t deadline;
  int status;
  void *out;
  size_t capacity, length;
};

enum { UNUSED = -2, WAITING = -1 };

mooncallback_call *mooncallback_call_new(mooncallback_context *ctx, int32_t id, int32_t gen) {
  mooncallback_call *c = calloc(1, sizeof *c);
  if (!c) return NULL;
  pthread_condattr_t attr;
  if (pthread_mutex_init(&c->mutex, NULL)) goto fail;
  if (pthread_condattr_init(&attr)) goto destroy_mutex;
  int error = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) ||
              pthread_cond_init(&c->changed, &attr);
  pthread_condattr_destroy(&attr);
  if (error) goto destroy_mutex;
  atomic_init(&c->refs, 1);
  mooncallback_retain(ctx);
  c->ctx = ctx;
  c->id = id;
  c->gen = gen;
  c->status = UNUSED;
  return c;
destroy_mutex:
  pthread_mutex_destroy(&c->mutex);
fail:
  free(c);
  return NULL;
}

int32_t mooncallback_call_valid(mooncallback_call *c) { return c != NULL; }

void mooncallback_call_retain(mooncallback_call *c) {
  atomic_fetch_add(&c->refs, 1);
}

void mooncallback_call_release(mooncallback_call *c) {
  if (atomic_fetch_sub(&c->refs, 1) != 1) return;
  mooncallback_release(c->ctx);
  pthread_cond_destroy(&c->changed);
  pthread_mutex_destroy(&c->mutex);
  free(c);
}

void mooncallback_call_close(mooncallback_call *c) {
  pthread_mutex_lock(&c->mutex);
  if (c->status < 0) c->status = MC_REPLY_CLOSED;
  pthread_cond_signal(&c->changed);
  pthread_mutex_unlock(&c->mutex);
  mooncallback_call_release(c);
}

// Both the dispatch check and the copy must observe the same deadline.
static int waiting(mooncallback_call *c) {
  if (c->status == WAITING) {
    if (mooncallback_is_closed(c->ctx)) c->status = MC_REPLY_CLOSED;
    else if (mooncallback_request_now() >= c->deadline) c->status = MC_REPLY_TIMEOUT;
  }
  return c->status == WAITING;
}

int32_t mooncallback_call_pending(mooncallback_call *c) {
  if (!c) return 0;
  pthread_mutex_lock(&c->mutex);
  int pending = waiting(c);
  pthread_mutex_unlock(&c->mutex);
  return pending;
}

void mooncallback_call_reply(mooncallback_call *c, const unsigned char *data, int32_t len) {
  pthread_mutex_lock(&c->mutex);
  if (waiting(c)) {
    if ((size_t)len > c->capacity) c->status = MC_REPLY_TOO_LARGE;
    else {
      if (len) memcpy(c->out, data, len);
      c->length = len;
      c->status = MC_REPLY_OK;
    }
  }
  pthread_cond_signal(&c->changed);
  pthread_mutex_unlock(&c->mutex);
}

// Deferred cancellation reacquires the mutex before unwinding the waiter.
static void cancel_wait(void *arg) {
  mooncallback_call *c = arg;
  if (c->status == WAITING) c->status = MC_REPLY_CLOSED;
  c->out = NULL;
  pthread_mutex_unlock(&c->mutex);
}

mooncallback_reply mooncallback_call_wait(mooncallback_call *c,
    const void *data, size_t len, void *out, size_t capacity, size_t *size,
    int32_t timeout_ms) {
  if (!c || !size || (!out && capacity) || (!data && len) || timeout_ms <= 0)
    return MC_REPLY_INVALID;
  if (mooncallback_is_owner_thread(c->ctx)) return MC_REPLY_OWNER;
  pthread_mutex_lock(&c->mutex);
  if (c->status != UNUSED) {
    int status = c->status;
    pthread_mutex_unlock(&c->mutex);
    return status == MC_REPLY_CLOSED ? MC_REPLY_CLOSED : MC_REPLY_INVALID;
  }
  c->deadline = mooncallback_request_now() + (uint64_t)timeout_ms * 1000000;
  c->out = out;
  c->capacity = capacity;
  mooncallback_result rc = mooncallback_post(c->ctx, c->id, c->gen, data, len);
  c->status = rc == MOONCALLBACK_ACCEPTED ? WAITING :
              rc == MOONCALLBACK_CLOSED ? MC_REPLY_CLOSED : MC_REPLY_REJECTED;
  pthread_cleanup_push(cancel_wait, c);
  while (waiting(c)) {
    // Port.close signals directly. Also notice independent Inbox.close.
    uint64_t wake = mooncallback_request_now() + 20000000;
    if (wake > c->deadline) wake = c->deadline;
    struct timespec t = {wake / 1000000000, wake % 1000000000};
    int err = pthread_cond_timedwait(&c->changed, &c->mutex, &t);
    if (err && err != ETIMEDOUT && c->status == WAITING) c->status = MC_REPLY_ERROR;
  }
  pthread_cleanup_pop(0);
  c->out = NULL;
  *size = c->length;
  int status = c->status;
  pthread_mutex_unlock(&c->mutex);
  return status;
}
