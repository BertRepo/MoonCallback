#if defined(__linux__) && !defined(_GNU_SOURCE)
#define _GNU_SOURCE
#endif
#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L
#else
#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0600
#endif
#endif
#include "mooncallback.h"
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
typedef CRITICAL_SECTION mutex;
typedef CONDITION_VARIABLE condition;
#define lock EnterCriticalSection
#define unlock LeaveCriticalSection
#else
#include <errno.h>
#include <pthread.h>
#include <time.h>
#ifdef __linux__
#include <sys/eventfd.h>
#include <sys/syscall.h>
#include <unistd.h>
#endif
typedef pthread_mutex_t mutex;
typedef pthread_cond_t condition;
#define lock pthread_mutex_lock
#define unlock pthread_mutex_unlock
#endif
struct nn_event {
  struct nn_event *next, *prev, *bucket_next;
  uint32_t id, generation;
  int latest;
  size_t len;
  /* Payload immediately follows the header in the same allocation. */
};
struct nn_context {
  mutex mu;
  condition changed;
#ifdef _WIN32
  HANDLE ready;
#elif defined(__linux__)
  int ready;
#endif
  size_t refs, items, bytes, max_items, max_bytes, max_message;
  int closed;
  uint64_t accepted, rejected, coalesced;
  nn_event *head, *tail;
  nn_event **progress, *fallback;
  size_t buckets;
};
nn_context *nn_create(size_t items, size_t bytes, size_t max_message) {
  nn_context *q;
  if (!items || !bytes || !max_message)
    return NULL;
  q = (nn_context *)calloc(1, sizeof(*q));
  if (!q)
    return NULL;
#ifdef _WIN32
  if (!InitializeCriticalSectionEx(&q->mu, 0, 0)) {
    free(q);
    return NULL;
  }
  InitializeConditionVariable(&q->changed);
#else
  {
    pthread_condattr_t attr;
    if (pthread_mutex_init(&q->mu, NULL)) {
      free(q);
      return NULL;
    }
    if (pthread_condattr_init(&attr)) {
      pthread_mutex_destroy(&q->mu);
      free(q);
      return NULL;
    }
    if (pthread_condattr_setclock(&attr, CLOCK_MONOTONIC) ||
        pthread_cond_init(&q->changed, &attr)) {
      pthread_condattr_destroy(&attr);
      pthread_mutex_destroy(&q->mu);
      free(q);
      return NULL;
    }
    pthread_condattr_destroy(&attr);
  }
#endif
#ifdef __linux__
  q->ready = -1;
#endif
  q->refs = 1;
  q->max_items = items;
  q->max_bytes = bytes;
  q->max_message = max_message;
  return q;
}
int nn_is_closed(nn_context *q) {
  lock(&q->mu);
  int closed = q->closed;
  unlock(&q->mu);
  return closed;
}
/* Admission and close share a linearization point. Do not hold the lock
 * across foreign startup code: it may immediately post or close. */
int nn_mb_try_retain(nn_context *q) {
  lock(&q->mu);
  int open = !q->closed;
  if (open)
    q->refs++;
  unlock(&q->mu);
  return open;
}
void nn_retain(nn_context *q) {
  lock(&q->mu);
  q->refs++;
  unlock(&q->mu);
}
void nn_release(nn_context *q) {
  int destroy;
  nn_event *e, *next;
  lock(&q->mu);
  destroy = (--q->refs == 0);
  unlock(&q->mu);
  if (!destroy)
    return;
  for (e = q->head; e; e = next) {
    next = e->next;
    free(e);
  }
#ifdef _WIN32
  if (q->ready)
    CloseHandle(q->ready);
  DeleteCriticalSection(&q->mu);
#else
#ifdef __linux__
  if (q->ready >= 0)
    syscall(SYS_close, q->ready);
#endif
  pthread_cond_destroy(&q->changed);
  pthread_mutex_destroy(&q->mu);
#endif
  if (q->progress != &q->fallback)
    free(q->progress);
  free(q);
}
/* Under mu the signal mirrors (head || closed). Only the queue consumes it.
 * A burst requires at most one signal and one reset, even across drains. */
#ifdef _WIN32
void *nn_wait_handle(nn_context *q) {
  lock(&q->mu);
  if (!q->ready)
    q->ready = CreateEventW(NULL, TRUE, q->head || q->closed, NULL);
  HANDLE result = q->ready;
  unlock(&q->mu);
  return result;
}
#elif defined(__linux__)
int nn_poll_fd(nn_context *q) {
  lock(&q->mu);
  if (q->ready < 0)
    q->ready = eventfd(q->head || q->closed, EFD_NONBLOCK | EFD_CLOEXEC);
  int result = q->ready;
  unlock(&q->mu);
  return result;
}
#endif
static void set_ready(nn_context *q, int ready) {
#ifdef _WIN32
  if (q->ready) {
    if (ready)
      SetEvent(q->ready);
    else
      ResetEvent(q->ready);
  }
#elif defined(__linux__)
  if (q->ready >= 0) {
    /* glibc eventfd_read/write may cancel the thread halfway through a
     * queue mutation. These nonblocking syscalls are not cancellation points. */
    eventfd_t value = 1;
    long rc;
    do {
      rc = syscall(ready ? SYS_write : SYS_read, q->ready, &value, sizeof(value));
    } while (rc < 0 && errno == EINTR);
  }
#else
  (void)q;
  (void)ready;
#endif
}
static void wake(nn_context *q) {
#ifdef _WIN32
  WakeAllConditionVariable(&q->changed);
#else
  pthread_cond_broadcast(&q->changed);
#endif
}
/* Only pending progress is indexed. Allocate once on first use, with a
 * single chain as the fallback if the optional bucket array cannot fit. */
static nn_event **bucket(nn_context *q, uint32_t id) {
  return &q->progress[id % q->buckets];
}
static void unlink_event(nn_context *q, nn_event *e) {
  if (e->latest) {
    nn_event **link = bucket(q, e->id);
    while (*link != e)
      link = &(*link)->bucket_next;
    *link = e->bucket_next;
  }
  if (e->prev)
    e->prev->next = e->next;
  else
    q->head = e->next;
  if (e->next)
    e->next->prev = e->prev;
  else
    q->tail = e->prev;
  q->items--;
  q->bytes -= e->len;
}

enum post_mode { FIFO, LATEST, FINAL };
static nn_result enqueue(nn_context *q, uint32_t id, uint32_t generation,
                         const void *data, size_t len, enum post_mode mode) {
  nn_event *e, *old = NULL;
  int was_empty = !q->head;
  if (q->closed)
    return NN_CLOSED;
  if (len && !data)
    return NN_INVALID;
  if (len > q->max_message || len > q->max_bytes || len > SIZE_MAX - sizeof(*e))
    return NN_OVERSIZE;
  int full = q->items >= q->max_items || len > q->max_bytes - q->bytes;
  if (mode == LATEST && !q->progress) {
    q->buckets = q->max_items < 4096 ? q->max_items : 4096;
    q->progress = calloc(q->buckets, sizeof(*q->progress));
    if (!q->progress) {
      q->progress = &q->fallback;
      q->buckets = 1;
    }
  }
  if (q->progress && (mode == LATEST || (mode == FINAL && full))) {
    for (old = *bucket(q, id); old; old = old->bucket_next)
      if (old->id == id && old->generation == generation)
        break;
  }
  if ((!old && q->items >= q->max_items) ||
      len > q->max_bytes - q->bytes + (old ? old->len : 0))
    return NN_FULL;

  /* Keep the previous sample until the new one fits and exists. */
  e = old && old->len == len ? old : (nn_event *)malloc(sizeof(*e) + len);
  if (!e)
    return NN_NOMEM;
  if (len)
    memcpy(e + 1, data, len);
  if (old) {
    unlink_event(q, old);
    if (e != old)
      free(old);
    q->coalesced++;
  }
  e->next = NULL;
  e->id = id;
  e->generation = generation;
  e->len = len;
  e->latest = mode == LATEST;
  e->prev = q->tail;
  if (e->latest) {
    nn_event **link = bucket(q, id);
    e->bucket_next = *link;
    *link = e;
  }
  if (q->tail)
    q->tail->next = e;
  else
    q->head = e;
  q->tail = e;
  q->items++;
  q->bytes += len;
  q->accepted++;
  if (was_empty) {
    set_ready(q, 1);
    wake(q);
  }
  return NN_ACCEPTED;
}

static nn_result post(nn_context *q, uint32_t id, uint32_t generation,
                      const void *data, size_t len, enum post_mode mode) {
  nn_result result;
  lock(&q->mu);
  result = enqueue(q, id, generation, data, len, mode);
  if (result != NN_ACCEPTED)
    q->rejected++;
  unlock(&q->mu);
  return result;
}

nn_result nn_post(nn_context *q, uint32_t id, uint32_t generation,
                  const void *data, size_t len) {
  return post(q, id, generation, data, len, FIFO);
}

nn_result nn_post_latest(nn_context *q, uint32_t id, uint32_t generation,
                         const void *data, size_t len) {
  return post(q, id, generation, data, len, LATEST);
}
nn_result nn_post_final(nn_context *q, uint32_t id, uint32_t generation,
                        const void *data, size_t len) {
  return post(q, id, generation, data, len, FINAL);
}
void nn_close(nn_context *q) {
  lock(&q->mu);
  if (!q->closed && !q->head)
    set_ready(q, 1);
  q->closed = 1;
  wake(q);
  unlock(&q->mu);
}
#ifndef _WIN32
static void unlock_waiter(void *arg) { pthread_mutex_unlock((mutex *)arg); }
#endif
int nn_wait(nn_context *q, int ms) {
  int result, indefinite = ms < 0;
#ifdef _WIN32
  ULONGLONG deadline = GetTickCount64() + (ms < 0 ? 0 : (ULONGLONG)ms);
#else
  struct timespec deadline;
  if (clock_gettime(CLOCK_MONOTONIC, &deadline))
    return 0;
  if (ms < 0)
    ms = 0;
  deadline.tv_sec += ms / 1000;
  deadline.tv_nsec += (long)(ms % 1000) * 1000000L;
  if (deadline.tv_nsec >= 1000000000L) {
    deadline.tv_sec++;
    deadline.tv_nsec -= 1000000000L;
  }
#endif
  lock(&q->mu);
#ifndef _WIN32
  /* POSIX reacquires mu before cancellation cleanup runs. */
  pthread_cleanup_push(unlock_waiter, &q->mu);
#endif
  while (!q->head && !q->closed) {
#ifdef _WIN32
    ULONGLONG now = GetTickCount64();
    if (!indefinite && now >= deadline)
      break;
    if (!SleepConditionVariableCS(&q->changed, &q->mu,
                                  indefinite ? INFINITE
                                             : (DWORD)(deadline - now)))
      break;
#else
    if (indefinite) {
      if (pthread_cond_wait(&q->changed, &q->mu))
        break;
    } else if (pthread_cond_timedwait(&q->changed, &q->mu, &deadline))
      break;
#endif
  }
#ifndef _WIN32
  pthread_cleanup_pop(0);
#endif
  result = q->head ? 1 : (q->closed ? -1 : 0);
  unlock(&q->mu);
  return result;
}
nn_event *nn_pop(nn_context *q) {
  nn_event *e;
  lock(&q->mu);
  e = q->head;
  if (e) {
    unlink_event(q, e);
    if (!q->head && !q->closed)
      set_ready(q, 0);
  }
  unlock(&q->mu);
  return e;
}
uint32_t nn_event_id(nn_event *e) { return e->id; }
uint32_t nn_event_generation(nn_event *e) { return e->generation; }
size_t nn_event_length(nn_event *e) { return e->len; }
const unsigned char *nn_event_data(nn_event *e) {
  return (unsigned char *)(e + 1);
}
void nn_event_free(nn_event *e) { free(e); }
uint64_t nn_counter(nn_context *q, int field) {
  uint64_t n;
  lock(&q->mu);
  n = field == 0   ? q->accepted
      : field == 1 ? q->rejected
      : field == 4 ? q->coalesced
      : field == 2 ? q->items
                   : q->bytes;
  unlock(&q->mu);
  return n;
}
/* Owner-only scalar FFI helpers avoid exposing platform size_t to MoonBit. */
nn_context *nn_mb_create(int a, int b, int c) {
  return a > 0 && b > 0 && c > 0 ? nn_create(a, b, c) : NULL;
}
int nn_is_null(void *p) { return p == NULL; }
uint64_t nn_mb_discard(nn_context *q, int id, int generation) {
  nn_event *e, *next;
  uint64_t removed = 0;
  lock(&q->mu);
  for (e = q->head; e; e = next) {
    next = e->next;
    if (e->id == (uint32_t)id && e->generation == (uint32_t)generation) {
      unlink_event(q, e);
      free(e);
      removed++;
    }
  }
  if (removed && !q->head && !q->closed)
    set_ready(q, 0);
  unlock(&q->mu);
  return removed;
}
int nn_mb_length(nn_event *e) { return (int)e->len; }
void nn_mb_copy(nn_event *e, unsigned char *dest) {
  if (e->len)
    memcpy(dest, (unsigned char *)(e + 1), e->len);
}
int nn_mb_post(nn_context *q, int id, int generation, const unsigned char *p,
               int n) {
  return nn_post(q, id, generation, p, (size_t)n);
}
int nn_mb_post_latest(nn_context *q, int id, int generation, const unsigned char *p,
                      int n) {
  return nn_post_latest(q, id, generation, p, (size_t)n);
}
int nn_mb_post_final(nn_context *q, int id, int generation, const unsigned char *p,
                     int n) {
  return nn_post_final(q, id, generation, p, (size_t)n);
}
void nn_mb_snapshot5(nn_context *q, uint64_t *out) {
  lock(&q->mu);
  out[0] = q->accepted;
  out[1] = q->rejected;
  out[2] = q->items;
  out[3] = q->bytes;
  out[4] = q->coalesced;
  unlock(&q->mu);
}
