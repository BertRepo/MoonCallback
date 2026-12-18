#define _POSIX_C_SOURCE 200809L
#include "../../mooncallback.h"
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <semaphore.h>
#include <stdlib.h>
#include <time.h>

typedef struct {
  mooncallback_context *ctx;
  uint32_t id, generation;
  int divisor;
  pthread_t thread;
  sem_t gate;
  mooncallback_result status;
} Task;

static void *divide(void *arg) {
  Task *task = arg;
  // Compute concurrently. Only the publication order is gated.
  int d = task->divisor;
  unsigned char result[] = {d == 0, d ? 100 / d : 0};
  struct timespec deadline;
  if (clock_gettime(CLOCK_REALTIME, &deadline)) return NULL;
  deadline.tv_sec += 15;
  while (sem_timedwait(&task->gate, &deadline)) {
    if (errno != EINTR) return NULL;
  }
  task->status = mooncallback_post(task->ctx, task->id, task->generation,
                         result, sizeof result);
  return NULL;
}

Task *mooncallback_tasks_start(mooncallback_context *ctx, int32_t id, int32_t gen, int32_t divisor) {
  Task *task = malloc(sizeof *task);
  if (!task) return NULL;
  *task = (Task){.ctx = ctx, .id = id, .generation = gen,
                 .divisor = divisor, .status = MOONCALLBACK_INVALID};
  if (sem_init(&task->gate, 0, 0)) {
    free(task);
    return NULL;
  }
  mooncallback_retain(ctx);
  if (pthread_create(&task->thread, NULL, divide, task)) {
    mooncallback_release(ctx);
    sem_destroy(&task->gate);
    free(task);
    return NULL;
  }
  return task;
}

int mooncallback_tasks_poll(Task *task) {
  if (!task) return 0;
  struct pollfd fd = {.fd = mooncallback_poll_fd(task->ctx), .events = POLLIN};
  if (fd.fd < 0 || sem_post(&task->gate)) return 0;
  return poll(&fd, 1, 2000) == 1 && fd.revents == POLLIN;
}

int mooncallback_tasks_finish(Task *task) {
  if (!task) return 0;
  sem_post(&task->gate); // Unblock any gated worker on early exit.
  if (pthread_join(task->thread, NULL)) abort();
  int ok = task->status == MOONCALLBACK_ACCEPTED;
  sem_destroy(&task->gate);
  mooncallback_release(task->ctx);
  free(task);
  return ok;
}
