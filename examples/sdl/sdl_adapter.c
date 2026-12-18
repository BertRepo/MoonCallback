#include "../../mooncallback.h"
#include <SDL2/SDL.h>
#include <stdlib.h>

typedef struct {
  mooncallback_context *q;
  uint32_t id, generation, event_type;
  SDL_threadID owner;
  SDL_Thread *thread;
  int count, watched, status;
} session;

static int SDLCALL watch(void *arg, SDL_Event *event) {
  session *s = arg;
  if (event->type != s->event_type) return 1;
  if (SDL_ThreadID() == s->owner) {
    s->status = -1;
    return 1;
  }
  /* Encode only the scalar. SDL_Event can contain borrowed pointers. */
  uint32_t code = SDL_SwapLE32((uint32_t)event->user.code);
  s->status = mooncallback_post(s->q, s->id, s->generation, &code, sizeof code);
  /* Make the overwrite observable even in optimized builds. */
  *(volatile uint32_t *)&code = UINT32_MAX;
  s->watched++;
  return 1;
}

static int SDLCALL worker(void *arg) {
  session *s = arg;
  for (int i = 0; i < s->count; ++i) {
    SDL_Event event = {0};
    event.type = s->event_type;
    event.user.code = i;
    if (SDL_PushEvent(&event) != 1) return -1;
    /* This private event's watch runs synchronously on the pushing thread. */
    if (s->status != MOONCALLBACK_ACCEPTED) return s->status;
    if (s->watched != i + 1) return -1;
  }
  return 0;
}

static void cleanup(session *s) {
  SDL_DelEventWatch(watch, s);
  mooncallback_release(s->q);
  free(s);
  SDL_QuitSubSystem(SDL_INIT_EVENTS);
}

void *mooncallback_sdl_start(mooncallback_context *q, int id, int generation, int count) {
  if (SDL_InitSubSystem(SDL_INIT_EVENTS)) return NULL;
  session *s = calloc(1, sizeof *s);
  if (!s || (s->event_type = SDL_RegisterEvents(1)) == (Uint32)-1) {
    free(s);
    SDL_QuitSubSystem(SDL_INIT_EVENTS);
    return NULL;
  }
  s->q = q;
  s->id = (uint32_t)id;
  s->generation = (uint32_t)generation;
  s->owner = SDL_ThreadID();
  s->count = count;
  mooncallback_retain(q);
  SDL_AddEventWatch(watch, s);
  s->thread = SDL_CreateThread(worker, "mooncallback-sdl", s);
  if (!s->thread) {
    cleanup(s);
    return NULL;
  }
  return s;
}

int mooncallback_sdl_finish(void *arg) {
  session *s = arg;
  int status;
  SDL_WaitThread(s->thread, &status);
  SDL_Event event;
  int pumped = 0;
  while (SDL_PollEvent(&event)) {
    if (event.type == s->event_type) pumped++;
  }
  if (!status && pumped != s->count) status = -1;
  cleanup(s);
  return status;
}
