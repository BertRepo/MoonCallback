/* A simulated C SDK. Workers only know mooncallback.h and own a lease. */
#include "../mooncallback.h"
#include <stdlib.h>
#ifdef _WIN32
#include <windows.h>
typedef HANDLE thread;
#else
#include <pthread.h>
typedef pthread_t thread;
#endif
typedef struct fixture {
  mooncallback_context *q;
  uint32_t id, generation;
  int count;
  thread worker;
} fixture;
#ifdef _WIN32
static DWORD WINAPI produce(LPVOID arg) {
#else
static void *produce(void *arg) {
#endif
  fixture *f = (fixture *)arg;
  int i;
  unsigned char bytes[4];
  for (i = 0; i < f->count; i++) {
    bytes[0] = i & 255;
    bytes[1] = (i >> 8) & 255;
    bytes[2] = (i >> 16) & 255;
    bytes[3] = (i >> 24) & 255;
    mooncallback_post(f->q, f->id, f->generation, bytes, 4);
  }
  mooncallback_release(f->q);
#ifdef _WIN32
  return 0;
#else
  return NULL;
#endif
}
void *mooncallback_fixture_start(mooncallback_context *q, int id, int generation, int count) {
  fixture *f = (fixture *)malloc(sizeof(*f));
  if (!f)
    return NULL;
  f->q = q;
  f->id = id;
  f->generation = generation;
  f->count = count;
  mooncallback_retain(q);
#ifdef _WIN32
  f->worker = CreateThread(NULL, 0, produce, f, 0, NULL);
  if (!f->worker) {
    mooncallback_release(q);
    free(f);
    return NULL;
  }
#else
  if (pthread_create(&f->worker, NULL, produce, f)) {
    mooncallback_release(q);
    free(f);
    return NULL;
  }
#endif
  return f;
}
void mooncallback_fixture_join(void *p) {
  fixture *f = (fixture *)p;
#ifdef _WIN32
  WaitForSingleObject(f->worker, INFINITE);
  CloseHandle(f->worker);
#else
  pthread_join(f->worker, NULL);
#endif
  free(f);
}
