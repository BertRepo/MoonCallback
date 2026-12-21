#include "../../mooncallback.h"
#include <SDL.h>
#include <glib.h>

typedef struct {
  mooncallback_context *ctx;
  uint32_t id, generation;
} Route;

typedef struct {
  Route sdl, glib;
  Uint32 type;
  int count, watched, full;
  mooncallback_result status;
} Burst;

static int SDLCALL watch(void *data, SDL_Event *event) {
  Burst *b = data;
  if (event->type != b->type) return 1;
  uint32_t code = SDL_SwapLE32((uint32_t)event->user.code);
  Route r = b->sdl;
  b->status = mooncallback_post(r.ctx, r.id, r.generation, &code, sizeof code);
  b->watched++;
  return 1;
}

// Only the owner iterates the default GLib context in this executable.
static int tick_status;

static gboolean tick(gpointer data) {
  Route *r = data;
  tick_status = mooncallback_post(r->ctx, r->id, r->generation, "tick", 4);
  mooncallback_release(r->ctx);
  g_free(r);
  return G_SOURCE_REMOVE;
}

void mixed_schedule(mooncallback_context *ctx, int32_t id, int32_t generation) {
  Route *r = g_new(Route, 1);
  mooncallback_retain(ctx);
  *r = (Route){ctx, id, generation};
  g_idle_add(tick, r);
}

int mixed_iteration(void) {
  tick_status = -1;
  while (tick_status == -1) g_main_context_iteration(NULL, TRUE);
  return tick_status;
}

static int SDLCALL push(void *data) {
  Burst *b = data;
  for (int i = 0; i < b->count; ++i) {
    SDL_Event event = {0};
    event.type = b->type;
    event.user.code = i;
    if (SDL_PushEvent(&event) != 1 || b->watched != i + 1) break;
    if (b->status == MOONCALLBACK_FULL) {
      // Wake GLib only after SDL has exhausted its own quota.
      if (++b->full == 1) {
        mixed_schedule(b->glib.ctx, b->glib.id, b->glib.generation);
      }
    } else if (b->status != MOONCALLBACK_ACCEPTED) {
      break;
    }
  }
  // Also wake the owner on early failure or an unexpectedly unlimited queue.
  if (!b->full) mixed_schedule(b->glib.ctx, b->glib.id, b->glib.generation);
  return b->full;
}

int mixed_burst(mooncallback_context *ctx, int32_t id, int32_t generation,
                int32_t tick_id, int32_t tick_generation, int32_t count) {
  if (SDL_InitSubSystem(SDL_INIT_EVENTS)) return -1;
  Burst b = {.sdl = {ctx, id, generation}, .glib = {ctx, tick_id, tick_generation},
             .type = SDL_RegisterEvents(1), .count = count};
  int full = -1;
  if (b.type != (Uint32)-1) {
    mooncallback_retain(ctx);
    SDL_AddEventWatch(watch, &b);
    SDL_Thread *thread = SDL_CreateThread(push, "sdl-burst", &b);
    if (thread) {
      int result = mixed_iteration();
      SDL_WaitThread(thread, &full);
      SDL_Event event;
      int pumped = 0;
      while (SDL_PollEvent(&event)) if (event.type == b.type) ++pumped;
      if (result != MOONCALLBACK_ACCEPTED || pumped != count) full = -1;
    }
    SDL_DelEventWatch(watch, &b);
    mooncallback_release(ctx);
  }
  SDL_QuitSubSystem(SDL_INIT_EVENTS);
  return full;
}
