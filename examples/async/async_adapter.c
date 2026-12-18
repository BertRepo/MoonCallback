#include "../../mooncallback.h"
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <sys/socket.h>
#include <unistd.h>

/* RawFd takes ownership and reads. Keep the borrowed eventfd poll-only. */
struct watch {
  mooncallback_context *ctx;
  int ready, peer;
};

static void *watch_once(void *arg) {
  struct watch w = *(struct watch *)arg;
  free(arg);
  struct pollfd fds[] = {{w.ready, POLLIN, 0}, {w.peer, POLLIN, 0}};
  int rc;
  do {
    rc = poll(fds, 2, -1);
  } while (rc < 0 && errno == EINTR);
  mooncallback_release(w.ctx);
  /* A half-close on cancellation wakes poll even on an idle inbox. */
  unsigned char ready = rc > 0 && (fds[0].revents & POLLIN);
  while (send(w.peer, &ready, 1, MSG_NOSIGNAL) < 0 && errno == EINTR) {}
  close(w.peer);
  return NULL;
}

int mooncallback_async_watch(mooncallback_context *ctx) {
  int ready = mooncallback_poll_fd(ctx), pair[2];
  if (ready < 0 || socketpair(AF_UNIX, SOCK_STREAM | SOCK_NONBLOCK | SOCK_CLOEXEC,
                              0, pair) < 0)
    return -1;
  struct watch *w = malloc(sizeof(*w));
  if (w) {
    *w = (struct watch){ctx, ready, pair[1]};
    mooncallback_retain(ctx);
    pthread_t tid;
    if (pthread_create(&tid, NULL, watch_once, w) == 0) {
      pthread_detach(tid);
      return pair[0];
    }
    mooncallback_release(ctx);
    free(w);
  }
  close(pair[0]);
  close(pair[1]);
  return -1;
}

int mooncallback_async_cancel(int fd) { return shutdown(fd, SHUT_WR); }
