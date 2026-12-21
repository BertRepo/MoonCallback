/* The lease and the private async pipe outlive unregister, including on cancel. */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#else
#define _GNU_SOURCE
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <unistd.h>
#endif
#include <stdlib.h>
#include <stdint.h>

/* The core module may be installed separately. Only borrow its ABI v2 signal. */
typedef struct mooncallback_context mooncallback_context;
#ifdef _WIN32
extern void *mooncallback_wait_handle(mooncallback_context *ctx);
#else
extern int mooncallback_poll_fd(mooncallback_context *ctx);
#endif

#ifdef _WIN32
struct watch {
  PTP_WAIT wait;
  HANDLE pipe, done;
};

static void CALLBACK notify(PTP_CALLBACK_INSTANCE instance, void *arg,
                            PTP_WAIT wait, TP_WAIT_RESULT result) {
  struct watch *w = arg;
  (void)instance;
  (void)wait;
  unsigned char byte = result == WAIT_OBJECT_0;
  DWORD written;
  OVERLAPPED op = {0};
  /* Suppress IOCP delivery for this foreign OVERLAPPED. */
  op.hEvent = (HANDLE)((ULONG_PTR)w->done | 1);
  BOOL ok = WriteFile(w->pipe, &byte, 1, &written, &op);
  if (!ok && GetLastError() == ERROR_IO_PENDING)
    ok = GetOverlappedResult(w->pipe, &op, &written, TRUE);
  if (!ok || written != 1) DisconnectNamedPipe(w->pipe);
}

struct watch *mooncallback_async_watch(mooncallback_context *ctx, HANDLE pipe) {
  HANDLE ready = mooncallback_wait_handle(ctx);
  if (!ready) return NULL;
  struct watch *w = malloc(sizeof(*w));
  if (!w) return NULL;
  w->pipe = pipe;
  w->done = CreateEventW(NULL, TRUE, FALSE, NULL);
  if (w->done) {
    w->wait = CreateThreadpoolWait(notify, w, NULL);
    if (w->wait) {
      SetThreadpoolWait(w->wait, ready, NULL);
      return w;
    }
    CloseHandle(w->done);
  }
  free(w);
  return NULL;
}

void mooncallback_async_unwatch(struct watch *w) {
  SetThreadpoolWait(w->wait, NULL, NULL);
  WaitForThreadpoolWaitCallbacks(w->wait, TRUE);
  CloseThreadpoolWait(w->wait);
  CloseHandle(w->done);
  free(w);
}
#else
struct watch {
  struct watch *next;
  uint64_t id;
  int fd, pipe;
};

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct watch *head;
static uint64_t serial;
static int poller = -1, stop;

static void *dispatch(void *unused) {
  (void)unused;
  for (;;) {
    struct epoll_event ev;
    int rc = epoll_wait(poller, &ev, 1, -1);
    if (rc < 0 && errno == EINTR) continue;
    pthread_mutex_lock(&lock);
    if (rc < 0) {
      /* Fail outstanding reads and let the next registration start afresh. */
      unsigned char error = 0;
      while (head) {
        while (write(head->pipe, &error, 1) < 0 && errno == EINTR) {}
        close(head->fd);
        head->fd = -1;
        head = head->next;
      }
    }
    if (!head) {
      close(stop);
      close(poller);
      poller = -1;
      pthread_mutex_unlock(&lock);
      return NULL;
    }
    if (!ev.data.u64) {
      eventfd_t n;
      while (eventfd_read(stop, &n) < 0 && errno == EINTR) {}
    } else {
      /* An already dequeued event can race with cancellation and fd reuse. */
      for (struct watch *w = head; w; w = w->next) {
        if (w->id != ev.data.u64) continue;
        unsigned char byte = !!(ev.events & EPOLLIN);
        while (write(w->pipe, &byte, 1) < 0 && errno == EINTR) {}
        break;
      }
    }
    pthread_mutex_unlock(&lock);
  }
}

static int start_poller(void) {
  poller = epoll_create1(EPOLL_CLOEXEC);
  if (poller < 0) return -1;
  stop = eventfd(0, EFD_NONBLOCK | EFD_CLOEXEC);
  if (stop >= 0) {
    struct epoll_event ev = {.events = EPOLLIN};
    pthread_t thread;
    if (!epoll_ctl(poller, EPOLL_CTL_ADD, stop, &ev) &&
        !pthread_create(&thread, NULL, dispatch, NULL)) {
      pthread_detach(thread);
      return 0;
    }
    close(stop);
  }
  close(poller);
  poller = -1;
  return -1;
}

static void stop_if_idle(void) {
  if (!head && poller >= 0)
    while (eventfd_write(stop, 1) < 0 && errno == EINTR) {}
}

struct watch *mooncallback_async_watch(mooncallback_context *ctx, int pipe) {
  int ready = mooncallback_poll_fd(ctx);
  if (ready < 0) return NULL;
  struct watch *w = malloc(sizeof(*w));
  if (!w) return NULL;
  /* Separate registrations allow concurrent waits on the same eventfd. */
  w->fd = fcntl(ready, F_DUPFD_CLOEXEC, 0);
  if (w->fd >= 0) {
    pthread_mutex_lock(&lock);
    w->id = ++serial;
    w->pipe = pipe;
    struct epoll_event ev = {.events = EPOLLIN | EPOLLONESHOT, .data.u64 = w->id};
    if ((poller >= 0 || !start_poller()) &&
        !epoll_ctl(poller, EPOLL_CTL_ADD, w->fd, &ev)) {
      w->next = head;
      head = w;
      pthread_mutex_unlock(&lock);
      return w;
    }
    stop_if_idle();
    pthread_mutex_unlock(&lock);
    close(w->fd);
  }
  free(w);
  return NULL;
}

void mooncallback_async_unwatch(struct watch *w) {
  pthread_mutex_lock(&lock);
  if (w->fd >= 0) {
    struct watch **link = &head;
    while (*link != w) link = &(*link)->next;
    *link = w->next;
    epoll_ctl(poller, EPOLL_CTL_DEL, w->fd, NULL);
    close(w->fd);
    stop_if_idle();
  }
  pthread_mutex_unlock(&lock);
  free(w);
}
#endif

int mooncallback_async_failed(struct watch *w) { return !w; }
