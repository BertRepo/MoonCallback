#include <mooncallback.h>
#include <string.h>

#if MOONCALLBACK_ABI_VERSION != 2
#error Expected ABI v2
#endif

int main(void) {
  mooncallback_context *q = mooncallback_create(1, 3, 3);
  if (!q) return 1;
  char sample[] = {1, 0, 2};
  int ok = mooncallback_post(q, 7, 9, sample, sizeof sample) == MOONCALLBACK_ACCEPTED;
  sample[0] = 0;
  ok = ok && mooncallback_post(q, 7, 9, NULL, 0) == MOONCALLBACK_FULL;
  mooncallback_close(q);
  mooncallback_event *event = mooncallback_pop(q);
  ok = ok && event && mooncallback_event_id(event) == 7 &&
       mooncallback_event_generation(event) == 9 && mooncallback_event_length(event) == 3 &&
       memcmp(mooncallback_event_data(event), "\1\0\2", 3) == 0 &&
       mooncallback_wait_status(q, 0) == -1;
  if (event) mooncallback_event_free(event);
  mooncallback_release(q);
  return ok ? 0 : 1;
}
