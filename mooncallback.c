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
struct mooncallback_event {
  struct mooncallback_event *next, *prev, *bucket_next;
  uint32_t id, generation;
  int latest;
  size_t len, capacity;
  /* Payload immediately follows the header in the same allocation. */
};
struct subscription {
  uint32_t generation, retired;
  size_t pending, limit, bytes, byte_limit;
  mooncallback_event *last;
};
struct mooncallback_context {
  struct subscription *slots;
  size_t slot_count;
  mutex mu;
  condition changed;
#ifdef _WIN32
  DWORD owner;
#else
  pthread_t owner;
#endif
#ifdef _WIN32
  HANDLE ready;
#elif defined(__linux__)
  int ready;
#endif
  size_t refs, items, bytes, max_items, max_bytes, max_message;
  int closed, managed;
  int fair;
  uint64_t accepted, rejected, coalesced;
  mooncallback_event *head, *tail;
  mooncallback_event **progress, *fallback;
  size_t buckets;
  mooncallback_event *cache[8];
  size_t cached, cache_limit;
  uint64_t hits;
};
mooncallback_context *mooncallback_create(size_t items, size_t bytes, size_t max_message) {
  mooncallback_context *q;
  if (!items || !bytes || !max_message)
    return NULL;
  q = (mooncallback_context *)calloc(1, sizeof(*q));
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
#ifdef _WIN32
  q->owner = GetCurrentThreadId();
#else
  q->owner = pthread_self();
#endif
  q->refs = 1;
  q->max_items = items;
  q->max_bytes = bytes;
  q->max_message = max_message;
  return q;
}
int mooncallback_is_closed(mooncallback_context *q) {
  lock(&q->mu);
  int closed = q->closed;
  unlock(&q->mu);
  return closed;
}
/* Admission and close share a linearization point. Do not hold the lock
 * across foreign startup code: it may immediately post or close. */
int mooncallback_mb_try_retain(mooncallback_context *q) {
  lock(&q->mu);
  int open = !q->closed;
  if (open)
    q->refs++;
  unlock(&q->mu);
  return open;
}
void mooncallback_retain(mooncallback_context *q) {
  lock(&q->mu);
  q->refs++;
  unlock(&q->mu);
}
/* Keep the original allocation size. A near miss never rounds a live payload up. */
static unsigned size_class(size_t n) {
  unsigned i = 0;
  while (i < 7 && n > ((size_t)64 << (2 * i)))
    i++;
  return i;
}
static void clear_cache(mooncallback_context *q) {
  for (unsigned i = 0; i < 8; i++) {
    while (q->cache[i]) {
      mooncallback_event *e = q->cache[i];
      q->cache[i] = e->next;
      free(e);
    }
  }
  q->cached = 0;
}
void mooncallback_set_cache_limit(mooncallback_context *q, size_t bytes) {
  lock(&q->mu);
  if (bytes < q->cached)
    clear_cache(q);
  q->cache_limit = bytes;
  unlock(&q->mu);
}
static void recycle_locked(mooncallback_context *q, mooncallback_event *e) {
  size_t bytes = sizeof(*e) + e->capacity;
  if (q->closed || bytes > q->cache_limit - q->cached) {
    free(e);
    return;
  }
  unsigned i = size_class(e->capacity);
  e->next = q->cache[i];
  q->cache[i] = e;
  q->cached += bytes;
}
void mooncallback_recycle(mooncallback_context *q, mooncallback_event *e) {
  if (!e) return;
  lock(&q->mu);
  recycle_locked(q, e);
  unlock(&q->mu);
}
static mooncallback_event *allocate_locked(mooncallback_context *q, size_t len) {
  if (q->cached) {
    mooncallback_event **link = &q->cache[size_class(len)];
    for (int probe = 0; *link && probe < 4; probe++, link = &(*link)->next) {
      mooncallback_event *e = *link;
      if (e->capacity >= len && e->capacity - len <= len) {
        *link = e->next;
        q->cached -= sizeof(*e) + e->capacity;
        q->hits++;
        return e;
      }
    }
  }
  mooncallback_event *e = malloc(sizeof(*e) + len);
  if (e) e->capacity = len;
  return e;
}
void mooncallback_release(mooncallback_context *q) {
  int destroy;
  mooncallback_event *e, *next;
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
  clear_cache(q);
  free(q->slots);
  if (q->progress != &q->fallback)
    free(q->progress);
  free(q);
}
/* Under mu the signal mirrors (head || closed). Only the queue consumes it.
 * A burst requires at most one signal and one reset, even across drains. */
#ifdef _WIN32
void *mooncallback_wait_handle(mooncallback_context *q) {
  lock(&q->mu);
  if (!q->ready)
    q->ready = CreateEventW(NULL, TRUE, q->head || q->closed, NULL);
  HANDLE result = q->ready;
  unlock(&q->mu);
  return result;
}
#elif defined(__linux__)
int mooncallback_poll_fd(mooncallback_context *q) {
  lock(&q->mu);
  if (q->ready < 0)
    q->ready = eventfd(q->head || q->closed, EFD_NONBLOCK | EFD_CLOEXEC);
  int result = q->ready;
  unlock(&q->mu);
  return result;
}
#endif
static void set_ready(mooncallback_context *q, int ready) {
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
static void wake(mooncallback_context *q) {
#ifdef _WIN32
  WakeAllConditionVariable(&q->changed);
#else
  pthread_cond_broadcast(&q->changed);
#endif
}
/* Only pending progress is indexed. Allocate once on first use, with a
 * single chain as the fallback if the optional bucket array cannot fit. */
static mooncallback_event **bucket(mooncallback_context *q, uint32_t id) {
  return &q->progress[id % q->buckets];
}
/* Only the MoonBit owner registers slots. Standalone C queues accept any id. */
int mooncallback_mb_register_limits(mooncallback_context *q, int id, int generation, int limit, int bytes) {
  size_t index = (size_t)id;
  lock(&q->mu);
  if (q->closed || index >= SIZE_MAX / sizeof(*q->slots) / 2) {
    unlock(&q->mu);
    return 0;
  }
  if (index >= q->slot_count) {
    size_t count = (index + 1) * 2;
    struct subscription *slots = realloc(q->slots, count * sizeof(*slots));
    if (!slots) {
      unlock(&q->mu);
      return 0;
    }
    memset(slots + q->slot_count, 0, (count - q->slot_count) * sizeof(*slots));
    q->slots = slots;
    q->slot_count = count;
  }
  struct subscription *slot = &q->slots[index];
  if (slot->limit)
    slot->retired = slot->generation;
  slot->generation = (uint32_t)generation;
  slot->limit = (size_t)limit;
  slot->pending = slot->bytes = 0;
  slot->byte_limit = bytes ? (size_t)bytes : q->max_bytes;
  unlock(&q->mu);
  return 1;
}
int mooncallback_mb_register(mooncallback_context *q, int id, int generation, int limit) {
  return mooncallback_mb_register_limits(q, id, generation, limit, 0);
}
static void unlink_event(mooncallback_context *q, mooncallback_event *e) {
  if (e->latest) {
    mooncallback_event **link = bucket(q, e->id);
    while (*link != e)
      link = &(*link)->bucket_next;
    *link = e->bucket_next;
  }
  if (q->fair && q->slots[e->id].last == e)
    q->slots[e->id].last = e->prev && e->prev->id == e->id ? e->prev : NULL;
  if (e->prev)
    e->prev->next = e->next;
  else
    q->head = e->next;
  if (e->next)
    e->next->prev = e->prev;
  else
    q->tail = e->prev;
  if (e->id < q->slot_count && q->slots[e->id].generation == e->generation &&
      q->slots[e->id].limit) {
    q->slots[e->id].pending--;
    q->slots[e->id].bytes -= e->len;
  }
  q->items--;
  q->bytes -= e->len;
}

enum post_mode { FIFO, LATEST, FINAL };
static mooncallback_result enqueue(mooncallback_context *q, uint32_t id, uint32_t generation,
                         const void *data, size_t len, enum post_mode mode,
                          mooncallback_event *owned) {
  mooncallback_event *e, *old = NULL;
  int was_empty = !q->head;
  if (q->closed)
    return MOONCALLBACK_CLOSED;
  struct subscription *slot = id < q->slot_count ? &q->slots[id] : NULL;
  if (q->managed && (!slot || !generation || generation > slot->generation))
    return MOONCALLBACK_INVALID;
  if (slot && slot->retired && generation <= slot->retired)
    return MOONCALLBACK_CANCELLED;
  int limited = slot && slot->limit && generation == slot->generation;
  if (len && !data)
    return MOONCALLBACK_INVALID;
  if (len > q->max_message || len > q->max_bytes || len > SIZE_MAX - sizeof(*e))
    return MOONCALLBACK_OVERSIZE;
  if (limited && len > slot->byte_limit)
    return MOONCALLBACK_OVERSIZE;
  size_t available = limited ? slot->byte_limit - slot->bytes : q->max_bytes;
  int at_limit = limited && (slot->pending >= slot->limit || len > available);
  int full = at_limit || q->items >= q->max_items || len > q->max_bytes - q->bytes;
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
  if ((!old && (at_limit || q->items >= q->max_items)) ||
      (limited && len > available + (old ? old->len : 0)) ||
      len > q->max_bytes - q->bytes + (old ? old->len : 0))
    return MOONCALLBACK_FULL;

  /* Keep the previous sample until the new one fits and exists. */
  e = owned;
  if (!e) {
    e = old && old->len == len ? old : allocate_locked(q, len);
    if (!e)
      return MOONCALLBACK_NOMEM;
    if (len)
      memcpy(e + 1, data, len);
  }
  if (old) {
    unlink_event(q, old);
    if (e != old)
      recycle_locked(q, old);
    q->coalesced++;
  }
  e->id = id;
  e->generation = generation;
  e->len = len;
  e->latest = mode == LATEST;
  /* Fair queues keep each id in one contiguous group. */
  e->prev = q->fair && slot->last ? slot->last : q->tail;
  if (q->fair)
    slot->last = e;
  if (e->latest) {
    mooncallback_event **link = bucket(q, id);
    e->bucket_next = *link;
    *link = e;
  }
  e->next = e->prev ? e->prev->next : NULL;
  if (e->prev)
    e->prev->next = e;
  else
    q->head = e;
  if (e->next)
    e->next->prev = e;
  else
    q->tail = e;
  if (limited) {
    slot->pending++;
    slot->bytes += len;
  }
  q->items++;
  q->bytes += len;
  q->accepted++;
  if (was_empty) {
    set_ready(q, 1);
    wake(q);
  }
  return MOONCALLBACK_ACCEPTED;
}

static mooncallback_result post(mooncallback_context *q, uint32_t id, uint32_t generation,
                      const void *data, size_t len, enum post_mode mode,
                          mooncallback_event *owned) {
  mooncallback_result result;
  lock(&q->mu);
  result = enqueue(q, id, generation, data, len, mode, owned);
  if (result != MOONCALLBACK_ACCEPTED)
    q->rejected++;
  unlock(&q->mu);
  return result;
}

mooncallback_result mooncallback_post(mooncallback_context *q, uint32_t id, uint32_t generation,
                  const void *data, size_t len) {
  return post(q, id, generation, data, len, FIFO, NULL);
}

mooncallback_event *mooncallback_event_alloc(size_t len, unsigned char **data) {
  if (!data || len > SIZE_MAX - sizeof(mooncallback_event))
    return NULL;
  mooncallback_event *e = malloc(sizeof(*e) + len);
  if (e) {
    e->capacity = e->len = len;
    *data = (unsigned char *)(e + 1);
  }
  return e;
}

mooncallback_result mooncallback_post_owned(mooncallback_context *q, uint32_t id,
                                          uint32_t generation, mooncallback_event *e) {
  if (!e)
    return MOONCALLBACK_INVALID;
  return post(q, id, generation, e + 1, e->len, FIFO, e);
}

mooncallback_result mooncallback_post_batch(mooncallback_context *q,
    const mooncallback_message *messages, size_t count, size_t *accepted) {
  mooncallback_result result = MOONCALLBACK_ACCEPTED;
  size_t i;
  if (!accepted)
    return MOONCALLBACK_INVALID;
  if (count && !messages) {
    *accepted = 0;
    return MOONCALLBACK_INVALID;
  }
  lock(&q->mu);
  for (i = 0; i < count; i++) {
    const mooncallback_message *m = &messages[i];
    result = enqueue(q, m->id, m->generation, m->data, m->len, FIFO, NULL);
    if (result != MOONCALLBACK_ACCEPTED) {
      q->rejected++;
      break;
    }
  }
  unlock(&q->mu);
  *accepted = i;
  return result;
}

mooncallback_result mooncallback_post_latest(mooncallback_context *q, uint32_t id, uint32_t generation,
                         const void *data, size_t len) {
  return post(q, id, generation, data, len, LATEST, NULL);
}
mooncallback_result mooncallback_post_final(mooncallback_context *q, uint32_t id, uint32_t generation,
                        const void *data, size_t len) {
  return post(q, id, generation, data, len, FINAL, NULL);
}
void mooncallback_close(mooncallback_context *q) {
  lock(&q->mu);
  if (!q->closed && !q->head)
    set_ready(q, 1);
  q->closed = 1;
  clear_cache(q);
  wake(q);
  unlock(&q->mu);
}
#ifndef _WIN32
static void unlock_waiter(void *arg) { pthread_mutex_unlock((mutex *)arg); }
#endif
int mooncallback_is_owner_thread(mooncallback_context *q) {
#ifdef _WIN32
  return q->owner == GetCurrentThreadId();
#else
  return pthread_equal(q->owner, pthread_self()) != 0;
#endif
}
int mooncallback_wait(mooncallback_context *q, int ms) {
  int status = mooncallback_wait_status(q, ms);
  return status == -2 ? 0 : status;
}
int mooncallback_wait_status(mooncallback_context *q, int ms) {
  volatile int empty = 0;
  int result, indefinite = ms < 0;
#ifdef _WIN32
  ULONGLONG deadline = GetTickCount64() + (ms < 0 ? 0 : (ULONGLONG)ms);
#else
  struct timespec deadline;
  if (clock_gettime(CLOCK_MONOTONIC, &deadline))
    return -2;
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
                                             : (DWORD)(deadline - now))) {
      if (GetLastError() != ERROR_TIMEOUT)
        empty = -2;
      break;
    }
#else
    int rc = indefinite ? pthread_cond_wait(&q->changed, &q->mu)
                        : pthread_cond_timedwait(&q->changed, &q->mu, &deadline);
    if (rc) {
      if (rc != ETIMEDOUT)
        empty = -2;
      break;
    }
#endif
  }
#ifndef _WIN32
  pthread_cleanup_pop(0);
#endif
  result = q->head ? 1 : (q->closed ? -1 : empty);
  unlock(&q->mu);
  return result;
}
size_t mooncallback_pop_batch(mooncallback_context *q, mooncallback_event **events,
                              size_t capacity) {
  size_t n = 0;
  if (!events || !capacity)
    return 0;
  lock(&q->mu);
  while (n < capacity && q->head) {
    mooncallback_event *e = q->head;
    unlink_event(q, e);
    if (q->fair) {
      mooncallback_event *last = q->slots[e->id].last;
      if (last && last != q->tail) {
        /* Move the rest of this source behind all other ready sources. */
        mooncallback_event *first = q->head;
        q->head = last->next;
        q->head->prev = NULL;
        q->tail->next = first;
        first->prev = q->tail;
        last->next = NULL;
        q->tail = last;
      }
    }
    events[n++] = e;
  }
  if (n && !q->head && !q->closed)
    set_ready(q, 0);
  unlock(&q->mu);
  return n;
}
mooncallback_event *mooncallback_pop(mooncallback_context *q) {
  mooncallback_event *event = NULL;
  mooncallback_pop_batch(q, &event, 1);
  return event;
}
uint32_t mooncallback_event_id(mooncallback_event *e) { return e->id; }
uint32_t mooncallback_event_generation(mooncallback_event *e) { return e->generation; }
size_t mooncallback_event_length(mooncallback_event *e) { return e->len; }
const unsigned char *mooncallback_event_data(mooncallback_event *e) {
  return (unsigned char *)(e + 1);
}
void mooncallback_event_free(mooncallback_event *e) { free(e); }
uint64_t mooncallback_counter(mooncallback_context *q, int field) {
  uint64_t n;
  lock(&q->mu);
  n = field == 0   ? q->accepted
      : field == 1 ? q->rejected
      : field == 5 ? q->cached
      : field == 6 ? q->hits
      : field == 4 ? q->coalesced
      : field == 2 ? q->items
                   : q->bytes;
  unlock(&q->mu);
  return n;
}
/* Owner-only scalar FFI helpers avoid exposing platform size_t to MoonBit. */
mooncallback_context *mooncallback_mb_create(int a, int b, int c) {
  mooncallback_context *q = a > 0 && b > 0 && c > 0 ? mooncallback_create(a, b, c) : NULL;
  if (q)
    q->managed = 1;
  return q;
}
int mooncallback_is_null(void *p) { return p == NULL; }
uint64_t mooncallback_mb_discard(mooncallback_context *q, int id, int generation) {
  mooncallback_event *e, *next;
  uint64_t removed = 0;
  lock(&q->mu);
  /* No producer can insert between retiring the generation and purging it. */
  if ((size_t)id < q->slot_count && q->slots[id].generation == (uint32_t)generation)
    q->slots[id].retired = (uint32_t)generation;
  for (e = q->head; e; e = next) {
    next = e->next;
    if (e->id == (uint32_t)id && e->generation == (uint32_t)generation) {
      unlink_event(q, e);
      recycle_locked(q, e);
      removed++;
    }
  }
  if (removed && !q->head && !q->closed)
    set_ready(q, 0);
  unlock(&q->mu);
  return removed;
}
int mooncallback_mb_length(mooncallback_event *e) { return (int)e->len; }
/* Called only during inbox construction, before publishing the context. */
void mooncallback_mb_fair(mooncallback_context *q) { q->fair = 1; }
void mooncallback_mb_cache(mooncallback_context *q, int bytes) {
  mooncallback_set_cache_limit(q, (size_t)bytes);
}
int mooncallback_mb_byte(mooncallback_event *e, int offset) {
  return mooncallback_event_data(e)[offset];
}
void mooncallback_mb_slice(mooncallback_event *e, int offset, int len, unsigned char *dest) {
  if (len)
    memcpy(dest, mooncallback_event_data(e) + offset, (size_t)len);
}
int mooncallback_mb_post(mooncallback_context *q, int id, int generation, const unsigned char *p,
               int n) {
  return mooncallback_post(q, id, generation, p, (size_t)n);
}
int mooncallback_mb_post_latest(mooncallback_context *q, int id, int generation, const unsigned char *p,
                      int n) {
  return mooncallback_post_latest(q, id, generation, p, (size_t)n);
}
int mooncallback_mb_post_final(mooncallback_context *q, int id, int generation, const unsigned char *p,
                     int n) {
  return mooncallback_post_final(q, id, generation, p, (size_t)n);
}
void mooncallback_mb_snapshot5(mooncallback_context *q, uint64_t *out) {
  lock(&q->mu);
  out[0] = q->accepted;
  out[1] = q->rejected;
  out[2] = q->items;
  out[3] = q->bytes;
  out[4] = q->coalesced;
  unlock(&q->mu);
}
