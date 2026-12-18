#ifndef MOONCALLBACK_H
#define MOONCALLBACK_H
#define NN_ABI_VERSION 1
#include <stddef.h>
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
/* ABI v1. No MoonBit headers, heap objects or callbacks cross this boundary.
 * A caller must OWN a context reference before post/retain/wait. Retain before
 * publishing to a worker; release after unregister quiescence or worker join.
 * retain cannot resurrect a released pointer. close does NOT release
 * references. FIFO linearization under mutex; input is copied before ACCEPTED
 * returns. Zero-byte messages count against item capacity. Limits must be
 * nonzero. NN_OVERSIZE means the message cannot fit even in an empty queue.
 * NN_FULL means draining can make room. nn_post never evicts or retries.
 */
typedef struct nn_context nn_context;
typedef struct nn_event nn_event;
typedef enum nn_result {
  NN_ACCEPTED = 0,
  NN_FULL = 1,
  NN_OVERSIZE = 2,
  NN_CLOSED = 3,
  NN_INVALID = 4,
  NN_NOMEM = 5
} nn_result;
nn_context *nn_create(size_t items, size_t bytes, size_t max_message);
void nn_retain(nn_context *ctx);
void nn_release(nn_context *ctx);
nn_result nn_post(nn_context *ctx, uint32_t id, uint32_t generation,
                  const void *data, size_t len);
/* For replaceable state only. Move the new sample to the tail, superseding
 * only a pending nn_post_latest with the same id AND generation. On failure
 * keep the old sample. Lookup uses a bounded bucket array under the lock. */
nn_result nn_post_latest(nn_context *ctx, uint32_t id, uint32_t generation,
                         const void *data, size_t len);
/* Like nn_post. Only if full, try replacing this generation's pending
 * progress. Failure leaves it intact. Stop sending progress before final. */
nn_result nn_post_final(nn_context *ctx, uint32_t id, uint32_t generation,
                        const void *data, size_t len);
/* Stop new posts; already queued messages remain readable. */
void nn_close(nn_context *ctx);
/* Snapshot only; a concurrent close can still precede your next post. */
int nn_is_closed(nn_context *ctx);
/* Level-triggered: 1 pending, 0 timeout/wait-system-error, -1 closed+empty.
 * Negative timeout waits indefinitely. Wake-before-wait is safe. */
int nn_wait(nn_context *ctx, int timeout_ms);
/* Optional borrowed readiness object. Level triggered while pending OR closed.
 * Hold a context reference until unregistered. Never read, reset, write or
 * close this object. Unregister on shutdown to avoid spinning. Lazily
 * allocated. */
#ifdef _WIN32
void *
nn_wait_handle(nn_context *ctx); /* WaitForMultipleObjects, NULL on error */
#elif defined(__linux__)
int nn_poll_fd(nn_context *ctx); /* poll(POLLIN), -1 on error */
#endif
/* Single owner only; returned event belongs to caller until nn_event_free. */
nn_event *nn_pop(nn_context *ctx);
uint32_t nn_event_id(nn_event *event);
uint32_t nn_event_generation(nn_event *event);
size_t nn_event_length(nn_event *event);
const unsigned char *nn_event_data(nn_event *event);
void nn_event_free(nn_event *event);
/* field: 0 accepted, 1 rejected, 2 pending items, 3 pending bytes, 4 coalesced */
uint64_t nn_counter(nn_context *ctx, int field);
#ifdef __cplusplus
}
#endif
#endif
