#ifndef MOONCALLBACK_REQUEST_H
#define MOONCALLBACK_REQUEST_H
#include <stddef.h>
#include <stdint.h>

typedef struct mooncallback_call mooncallback_call;
typedef enum {
  MC_REPLY_OK, MC_REPLY_TIMEOUT, MC_REPLY_CLOSED, MC_REPLY_OWNER,
  MC_REPLY_INVALID, MC_REPLY_TOO_LARGE, MC_REPLY_REJECTED, MC_REPLY_ERROR
} mooncallback_reply;

/* Retain before publishing to a worker, release when done (also on launch
 * failure). One call per handle. Output storage is borrowed until return.
 * On OK, *size is the copied length. Never hold a lock needed by the owner. */
void mooncallback_call_retain(mooncallback_call *call);
void mooncallback_call_release(mooncallback_call *call);
mooncallback_reply mooncallback_call_wait(mooncallback_call *call,
    const void *data, size_t len, void *out, size_t capacity, size_t *size,
    int32_t timeout_ms);
#endif
