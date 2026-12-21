#ifndef MOONCALLBACK_H
#define MOONCALLBACK_H
#define MOONCALLBACK_ABI_VERSION 2
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* ABI v2. No MoonBit headers, heap objects or callbacks cross this boundary.
 * A caller must OWN a context reference before post/retain/wait. Retain before
 * publishing to a worker; release after unregister quiescence or worker join.
 * retain cannot resurrect a released pointer. close does NOT release
 * references. FIFO linearization under mutex; ordinary post input is copied before ACCEPTED
 * returns. Zero-byte messages count against item capacity. Limits must be
 * nonzero. MOONCALLBACK_OVERSIZE means the message cannot fit even in an empty queue.
 * MOONCALLBACK_FULL means draining can make room. mooncallback_post never evicts or retries.
 */
typedef struct mooncallback_context mooncallback_context;
typedef struct mooncallback_event mooncallback_event;
typedef enum mooncallback_result {
  MOONCALLBACK_ACCEPTED = 0,
  MOONCALLBACK_FULL = 1,
  MOONCALLBACK_OVERSIZE = 2,
  MOONCALLBACK_CLOSED = 3,
  MOONCALLBACK_INVALID = 4,
  MOONCALLBACK_NOMEM = 5,
  MOONCALLBACK_CANCELLED = 6 /* Retired subscription. Do not retry. */
} mooncallback_result;
mooncallback_context *mooncallback_create(size_t items, size_t bytes, size_t max_message);
void mooncallback_retain(mooncallback_context *ctx);
void mooncallback_release(mooncallback_context *ctx);
mooncallback_result mooncallback_post(mooncallback_context *ctx, uint32_t id, uint32_t generation,
                  const void *data, size_t len);
/* Allocate an event and fill all len bytes via *data before posting. Only
 * pass owned events returned by event_alloc or pop. ACCEPTED transfers the
 * event to the queue and invalidates caller access. On any other result the
 * caller must retry or call mooncallback_event_free. FIFO only. */
mooncallback_event *mooncallback_event_alloc(size_t len, unsigned char **data);
mooncallback_result mooncallback_post_owned(mooncallback_context *ctx, uint32_t id,
                                          uint32_t generation, mooncallback_event *event);
typedef struct mooncallback_message {
  uint32_t id, generation;
  const void *data;
  size_t len;
} mooncallback_message;
/* FIFO. The accepted prefix is copied under one lock. On error only the
 * first rejected item counts as rejected. On FULL, drain before
 * retrying from messages + *accepted. Never retry a cancelled token.
 * accepted is required, messages may be NULL only for an empty batch. */
mooncallback_result mooncallback_post_batch(mooncallback_context *ctx,
    const mooncallback_message *messages, size_t count, size_t *accepted);
/* For replaceable state only. Move the new sample to the tail, superseding
 * only a pending mooncallback_post_latest with the same id AND generation. On failure
 * keep the old sample. Lookup uses a bounded bucket array under the lock. */
mooncallback_result mooncallback_post_latest(mooncallback_context *ctx, uint32_t id, uint32_t generation,
                         const void *data, size_t len);
/* Like mooncallback_post. Only if full, try replacing this generation's pending
 * progress. Failure leaves it intact. Stop sending progress before final. */
mooncallback_result mooncallback_post_final(mooncallback_context *ctx, uint32_t id, uint32_t generation,
                        const void *data, size_t len);
/* Stop new posts; already queued messages remain readable. */
void mooncallback_close(mooncallback_context *ctx);
/* Snapshot only; a concurrent close can still precede your next post. */
int mooncallback_is_closed(mooncallback_context *ctx);
/* For diagnostics only. The creator thread must remain alive. */
int mooncallback_is_owner_thread(mooncallback_context *ctx);
/* Same as wait, except -2 identifies an OS wait error. */
int mooncallback_wait_status(mooncallback_context *ctx, int timeout_ms);
/* Level-triggered: 1 pending, 0 timeout/wait-system-error, -1 closed+empty.
 * Negative timeout waits indefinitely. Wake-before-wait is safe. */
int mooncallback_wait(mooncallback_context *ctx, int timeout_ms);
/* Optional borrowed readiness object. Level triggered while pending OR closed.
 * Hold a context reference until unregistered. Never read, reset, write or
 * close this object. Unregister on shutdown to avoid spinning. Lazily
 * allocated. */
#ifdef _WIN32
void *
mooncallback_wait_handle(mooncallback_context *ctx); /* WaitForMultipleObjects, NULL on error */
#elif defined(__linux__)
int mooncallback_poll_fd(mooncallback_context *ctx); /* poll(POLLIN), -1 on error */
#endif
/* Single owner only; returned event belongs to caller until mooncallback_event_free. */
mooncallback_event *mooncallback_pop(mooncallback_context *ctx);
/* Returns the number removed. Free each returned event individually. */
size_t mooncallback_pop_batch(mooncallback_context *ctx, mooncallback_event **events,
                              size_t capacity);
uint32_t mooncallback_event_id(mooncallback_event *event);
uint32_t mooncallback_event_generation(mooncallback_event *event);
size_t mooncallback_event_length(mooncallback_event *event);
const unsigned char *mooncallback_event_data(mooncallback_event *event);
void mooncallback_event_free(mooncallback_event *event);
/* Opt in to a queue-local cache. Limit counts idle headers and payload capacity.
 * recycle consumes an owned event and requires a live context reference.
 * event_free remains valid even after the context has been destroyed. */
void mooncallback_set_cache_limit(mooncallback_context *ctx, size_t bytes);
void mooncallback_recycle(mooncallback_context *ctx, mooncallback_event *event);
/* field: 0 accepted, 1 rejected, 2 pending items, 3 pending bytes, 4 coalesced,
 * 5 cached bytes, 6 cache hits */
uint64_t mooncallback_counter(mooncallback_context *ctx, int field);
#ifdef __cplusplus
}
#endif

/* Source migration only. Never enable this in a translation unit that
 * includes nanomsg. Recompile and relink against ABI v2. */
#ifdef MOONCALLBACK_ENABLE_LEGACY_NAMES
#define NN_ABI_VERSION MOONCALLBACK_ABI_VERSION
#define NN_ACCEPTED MOONCALLBACK_ACCEPTED
#define NN_CLOSED MOONCALLBACK_CLOSED
#define NN_FULL MOONCALLBACK_FULL
#define NN_INVALID MOONCALLBACK_INVALID
#define NN_NOMEM MOONCALLBACK_NOMEM
#define NN_OVERSIZE MOONCALLBACK_OVERSIZE
#define nn_close mooncallback_close
#define nn_context mooncallback_context
#define nn_counter mooncallback_counter
#define nn_create mooncallback_create
#define nn_event mooncallback_event
#define nn_event_data mooncallback_event_data
#define nn_event_free mooncallback_event_free
#define nn_event_generation mooncallback_event_generation
#define nn_event_id mooncallback_event_id
#define nn_event_length mooncallback_event_length
#define nn_is_closed mooncallback_is_closed
#define nn_poll_fd mooncallback_poll_fd
#define nn_pop mooncallback_pop
#define nn_post mooncallback_post
#define nn_post_final mooncallback_post_final
#define nn_post_latest mooncallback_post_latest
#define nn_release mooncallback_release
#define nn_result mooncallback_result
#define nn_retain mooncallback_retain
#define nn_wait mooncallback_wait
#define nn_wait_handle mooncallback_wait_handle
#endif
#endif
