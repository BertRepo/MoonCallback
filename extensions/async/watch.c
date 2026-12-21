/* One reader per async loop. The pipe carries a single wake byte. Completions
 * stay here until the owner takes them, even if that reader is cancelled. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#define _GNU_SOURCE
#include <errno.h>
#include <pthread.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#endif
#include <stdlib.h>
#include <stdint.h>

typedef struct mooncallback_context mooncallback_context;

int64_t mooncallback_async_key(mooncallback_context *ctx) {
  return (int64_t)(intptr_t)ctx;
}

#ifdef _WIN32
extern void *mooncallback_wait_handle(mooncallback_context *ctx);

struct hub {
  SRWLOCK lock;
  HANDLE pipe, done;
  struct watch *ready;
};

struct watch {
  struct hub *hub;
  struct watch *next, **link;
  PTP_WAIT wait;
  int64_t id;
};

struct hub *mooncallback_async_open(void) {
  struct hub *h = calloc(1, sizeof(*h));
  if (!h) return NULL;
  InitializeSRWLock(&h->lock);
  h->done = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (h->done) return h;
  free(h);
  return NULL;
}

void mooncallback_async_close(struct hub *h) {
  CloseHandle(h->done);
  free(h);
}

static void CALLBACK notify(PTP_CALLBACK_INSTANCE instance, void *arg,
                            PTP_WAIT wait, TP_WAIT_RESULT result) {
  struct watch *w = arg;
  struct hub *h = w->hub;
  (void)instance;
  (void)wait;
  AcquireSRWLockExclusive(&h->lock);
  if (result != WAIT_OBJECT_0) w->id = -w->id;
  w->link = &h->ready;
  w->next = h->ready;
  if (w->next) w->next->link = &w->next;
  h->ready = w;
  if (h->pipe) {
    unsigned char byte = 1;
    DWORD written;
    OVERLAPPED op = {0};
    /* Suppress IOCP delivery for this foreign OVERLAPPED. */
    op.hEvent = (HANDLE)((ULONG_PTR)h->done | 1);
    BOOL ok = WriteFile(h->pipe, &byte, 1, &written, &op);
    if (!ok && GetLastError() == ERROR_IO_PENDING)
      ok = GetOverlappedResult(h->pipe, &op, &written, TRUE);
    if (!ok || written != 1) DisconnectNamedPipe(h->pipe);
    h->pipe = NULL;
  }
  ReleaseSRWLockExclusive(&h->lock);
}

struct watch *mooncallback_async_watch(struct hub *h, mooncallback_context *ctx,
                                       int64_t id) {
  HANDLE ready = mooncallback_wait_handle(ctx);
  if (!ready) return NULL;
  struct watch *w = calloc(1, sizeof(*w));
  if (!w) return NULL;
  w->hub = h;
  w->id = id;
  w->wait = CreateThreadpoolWait(notify, w, NULL);
  if (!w->wait) {
    free(w);
    return NULL;
  }
  SetThreadpoolWait(w->wait, ready, NULL);
  return w;
}

static void unlink_ready(struct watch *w) {
  if (!w->link) return;
  *w->link = w->next;
  if (w->next) w->next->link = w->link;
  w->link = NULL;
}

void mooncallback_async_unwatch(struct hub *h, struct watch *w) {
  SetThreadpoolWait(w->wait, NULL, NULL);
  WaitForThreadpoolWaitCallbacks(w->wait, TRUE);
  CloseThreadpoolWait(w->wait);
  AcquireSRWLockExclusive(&h->lock);
  unlink_ready(w);
  ReleaseSRWLockExclusive(&h->lock);
  free(w);
}

int64_t mooncallback_async_take(struct hub *h, HANDLE pipe) {
  int64_t id = 0;
  AcquireSRWLockExclusive(&h->lock);
  if (h->ready) {
    id = h->ready->id;
    unlink_ready(h->ready);
  } else {
    h->pipe = pipe;
  }
  ReleaseSRWLockExclusive(&h->lock);
  return id;
}

void mooncallback_async_disarm(struct hub *h) {
  AcquireSRWLockExclusive(&h->lock);
  h->pipe = NULL;
  ReleaseSRWLockExclusive(&h->lock);
}
#else
extern int mooncallback_poll_fd(mooncallback_context *ctx);

struct hub {
  pthread_mutex_t lock;
  pthread_cond_t drained;
  pthread_t thread;
  int poller, stop, pipe, count, closing;
  struct epoll_event events[64];
};

/* Only serial numbers cross the thread boundary. An event already returned
 * by epoll_wait may outlive both its lease and a reuse of the same fd. */
static void *dispatch(void *arg) {
  struct hub *h = arg;
  for (;;) {
    int n = epoll_wait(h->poller, h->events, 64, -1);
    if (n < 0 && errno == EINTR) continue;
    pthread_mutex_lock(&h->lock);
    if (!h->closing) {
      h->count = n;
      if (h->pipe >= 0) {
        unsigned char byte = 1;
        while (write(h->pipe, &byte, 1) < 0 && errno == EINTR) {}
        h->pipe = -1;
      }
      while (h->count && !h->closing)
        pthread_cond_wait(&h->drained, &h->lock);
    }
    int closing = h->closing;
    pthread_mutex_unlock(&h->lock);
    if (closing) return NULL;
  }
}

struct hub *mooncallback_async_open(void) {
  struct hub *h = calloc(1, sizeof(*h));
  if (!h) return NULL;
  h->pipe = -1;
  h->poller = epoll_create1(EPOLL_CLOEXEC);
  if (h->poller < 0) goto fail;
  h->stop = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (h->stop < 0) goto close_poller;
  struct epoll_event ev = {.events = EPOLLIN};
  if (epoll_ctl(h->poller, EPOLL_CTL_ADD, h->stop, &ev) ||
      pthread_mutex_init(&h->lock, NULL)) goto close_stop;
  if (!pthread_cond_init(&h->drained, NULL)) {
    if (!pthread_create(&h->thread, NULL, dispatch, h)) return h;
    pthread_cond_destroy(&h->drained);
  }
  pthread_mutex_destroy(&h->lock);
close_stop:
  close(h->stop);
close_poller:
  close(h->poller);
fail:
  free(h);
  return NULL;
}

void mooncallback_async_close(struct hub *h) {
  pthread_mutex_lock(&h->lock);
  h->closing = 1;
  pthread_cond_signal(&h->drained);
  pthread_mutex_unlock(&h->lock);
  while (eventfd_write(h->stop, 1) < 0 && errno == EINTR) {}
  pthread_join(h->thread, NULL);
  pthread_cond_destroy(&h->drained);
  pthread_mutex_destroy(&h->lock);
  close(h->stop);
  close(h->poller);
  free(h);
}

mooncallback_context *mooncallback_async_watch(struct hub *h,
                                              mooncallback_context *ctx,
                                              int64_t id) {
  int fd = mooncallback_poll_fd(ctx);
  struct epoll_event ev = {.events = EPOLLIN | EPOLLONESHOT, .data.u64 = id};
  if (fd < 0 || epoll_ctl(h->poller, EPOLL_CTL_ADD, fd, &ev)) return NULL;
  return ctx;
}

void mooncallback_async_unwatch(struct hub *h, mooncallback_context *ctx) {
  epoll_ctl(h->poller, EPOLL_CTL_DEL, mooncallback_poll_fd(ctx), NULL);
}

int64_t mooncallback_async_take(struct hub *h, int pipe) {
  int64_t id = 0;
  pthread_mutex_lock(&h->lock);
  if (h->count < 0) {
    id = -1;
  } else if (h->count) {
    struct epoll_event ev = h->events[--h->count];
    id = (int64_t)ev.data.u64;
    if (!(ev.events & EPOLLIN)) id = -id;
    if (!h->count) pthread_cond_signal(&h->drained);
  } else {
    h->pipe = pipe;
  }
  pthread_mutex_unlock(&h->lock);
  return id;
}

void mooncallback_async_disarm(struct hub *h) {
  pthread_mutex_lock(&h->lock);
  h->pipe = -1;
  pthread_mutex_unlock(&h->lock);
}
#endif

int mooncallback_async_failed(void *p) { return !p; }
