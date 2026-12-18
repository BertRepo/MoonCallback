/* An installed consumer can copy the public header next to this stub. */
#if __has_include("mooncallback.h")
#include "mooncallback.h"
#else
#include "../../mooncallback.h"
#endif
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
#else
#include <pthread.h>
#endif

typedef struct {
  mooncallback_context *queue;
  uint32_t id, generation;
  mooncallback_result result;
} batch;

#ifdef _WIN32
static DWORD WINAPI collect(void *arg) {
#else
static void *collect(void *arg) {
#endif
  batch *b = arg;
  for (unsigned i = 0; i < 2048; ++i) {
    unsigned char sample[4] = {(unsigned char)i, (unsigned char)(i >> 8), 0, 0};
    b->result = mooncallback_post(b->queue, b->id, b->generation, sample, sizeof sample);
    if (b->result != MOONCALLBACK_ACCEPTED)
      break;
  }
  mooncallback_release(b->queue);
  return 0;
}

/* Join keeps the stack frame live. The worker owns a separate queue reference. */
int device_sample(mooncallback_context *q, int id, int generation) {
  batch b = {q, (uint32_t)id, (uint32_t)generation, MOONCALLBACK_ACCEPTED};
  mooncallback_retain(q);
#ifdef _WIN32
  HANDLE thread = CreateThread(NULL, 0, collect, &b, 0, NULL);
  if (!thread) {
    mooncallback_release(q);
    return -1;
  }
  if (WaitForSingleObject(thread, INFINITE) != WAIT_OBJECT_0)
    abort();
  CloseHandle(thread);
#else
  pthread_t thread;
  if (pthread_create(&thread, NULL, collect, &b)) {
    mooncallback_release(q);
    return -1;
  }
  if (pthread_join(thread, NULL))
    abort();
#endif
  return b.result;
}
