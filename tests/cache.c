#include "../mooncallback.h"
#include <assert.h>
#include <string.h>

int main(void) {
  static unsigned char frame[1 << 20];
  const size_t sizes[] = {0, 16, 4096, 65536, sizeof frame, 50000};
  mooncallback_context *q = mooncallback_create(32, 4 << 20, sizeof frame);
  assert(q);
  mooncallback_set_cache_limit(q, 2 << 20);
  for (unsigned i = 0; i < 600; i++) {
    size_t n = sizes[i % 6];
    memset(frame, i, n);
    assert(mooncallback_post(q, i, 1, frame, n) == MOONCALLBACK_ACCEPTED);
    mooncallback_event *e = mooncallback_pop(q);
    assert(e && mooncallback_event_length(e) == n);
    assert(!memcmp(frame, mooncallback_event_data(e), n));
    mooncallback_recycle(q, e);
    assert(mooncallback_counter(q, 5) <= (2u << 20));
  }
  assert(mooncallback_counter(q, 6) > 490);
  mooncallback_set_cache_limit(q, 0);
  assert(!mooncallback_counter(q, 5));
  mooncallback_set_cache_limit(q, sizeof frame);
  assert(!mooncallback_post(q, 0, 1, frame, sizeof frame));
  mooncallback_recycle(q, mooncallback_pop(q));
  assert(!mooncallback_counter(q, 5)); /* header also counts */
  assert(!mooncallback_post(q, 0, 1, frame, 1024));
  mooncallback_recycle(q, mooncallback_pop(q));
  assert(!mooncallback_post(q, 0, 1, frame, 1024));
  mooncallback_event *held = mooncallback_pop(q);
  mooncallback_close(q);
  assert(!mooncallback_counter(q, 5));
  mooncallback_release(q);
  assert(mooncallback_event_length(held) == 1024);
  mooncallback_event_free(held);
}
