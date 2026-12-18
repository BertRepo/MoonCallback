#include <glib.h>
#include "../../mooncallback.h"

static const char *const inputs[] = {"", "abc", "hello"};

typedef struct {
  mooncallback_context *ctx;
  uint32_t id, generation;
  GThread *owner;
  GThreadPool *pool;
  GAsyncQueue *gate;
  mooncallback_result results[G_N_ELEMENTS(inputs)];
} Batch;

static void hash(gpointer task, gpointer data) {
  Batch *batch = data;
  guint i = GPOINTER_TO_UINT(task) - 1;
  // Force task 1 to post before task 0, including on a single CPU.
  if (i == 0) g_async_queue_pop(batch->gate);
  if (g_thread_self() != batch->owner) {
    char *hex = g_compute_checksum_for_string(G_CHECKSUM_SHA256, inputs[i], -1);
    // Use the terminator byte as the task index in the binary message.
    hex[64] = (char)i;
    batch->results[i] = mooncallback_post(batch->ctx, batch->id, batch->generation, hex, 65);
    g_free(hex);
  }
  if (i == 1) g_async_queue_push(batch->gate, task);
}

// Join even on partial submission. A failed push may still enqueue its task.
int mooncallback_glib_finish(Batch *batch) {
  if (!batch) return -1;
  if (batch->pool) g_thread_pool_free(batch->pool, FALSE, TRUE);
  g_async_queue_unref(batch->gate);
  mooncallback_release(batch->ctx);
  int full = 0;
  for (guint i = 0; i < G_N_ELEMENTS(inputs); ++i) {
    if (batch->results[i] == MOONCALLBACK_FULL) ++full;
    else if (batch->results[i] != MOONCALLBACK_ACCEPTED) {
      full = -1;
      break;
    }
  }
  g_free(batch);
  return full;
}

Batch *mooncallback_glib_start(mooncallback_context *ctx, int32_t id, int32_t generation) {
  Batch *batch = g_new0(Batch, 1);
  mooncallback_retain(ctx);
  batch->ctx = ctx;
  batch->id = id;
  batch->generation = generation;
  batch->owner = g_thread_self();
  batch->gate = g_async_queue_new();
  GError *error = NULL;
  // An exclusive pool can be returned with an error and too few threads.
  batch->pool = g_thread_pool_new(hash, batch, 2, TRUE, &error);
  if (!batch->pool || error) goto failed;
  for (guint i = 0; i < G_N_ELEMENTS(inputs); ++i) {
    batch->results[i] = MOONCALLBACK_INVALID;
    if (!g_thread_pool_push(batch->pool, GUINT_TO_POINTER(i + 1), &error))
      goto failed;
  }
  return batch;

failed:
  g_clear_error(&error);
  g_async_queue_push(batch->gate, batch);
  mooncallback_glib_finish(batch);
  return NULL;
}
