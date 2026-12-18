#define _POSIX_C_SOURCE 200809L
#include "../../mooncallback.h"
#include <curl/curl.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

struct transfer {
  mooncallback_context *ctx;
  uint32_t id, gen;
  CURL *easy;
  CURLcode result;
  mooncallback_result completion;
  int progress_failed, prefer_final;
};

static size_t discard(char *data, size_t size, size_t count, void *user) {
  (void)data;
  (void)user;
  return size * count;
}

static int progress(void *user, curl_off_t total, curl_off_t now,
                    curl_off_t upload_total, curl_off_t uploaded) {
  (void)total;
  (void)upload_total;
  (void)uploaded;
  struct transfer *t = user;
  // The local fixture is 1 MiB, so four little-endian bytes suffice.
  unsigned char bytes[4] = {now, now >> 8, now >> 16, now >> 24};
  if (mooncallback_post_latest(t->ctx, t->id, t->gen, bytes, sizeof bytes) != MOONCALLBACK_ACCEPTED)
    t->progress_failed = 1;
  // Returning MOONCALLBACK_FULL (1) here would abort the transfer.
  return 0;
}

static void *worker(void *user) {
  struct transfer *t = user;
  t->result = curl_easy_perform(t->easy);
  unsigned char failed = t->result != CURLE_OK;
  t->completion = (t->prefer_final ? mooncallback_post_final : mooncallback_post)(t->ctx, t->id, t->gen, &failed, sizeof failed);
  mooncallback_release(t->ctx);
  return NULL;
}

int32_t mooncallback_curl_transfer(mooncallback_context *ctx, int32_t id, int32_t gen, int prefer_final) {
  if (curl_global_init(CURL_GLOBAL_DEFAULT) != CURLE_OK) return -1;
  int32_t status = -1;
  FILE *file = tmpfile();
  CURL *easy = curl_easy_init();
  struct transfer t = {.ctx = ctx, .id = id, .gen = gen, .easy = easy, .prefer_final = prefer_final};
  pthread_t thread;
  char url[64];
  if (!easy || !file || ftruncate(fileno(file), 1048576)) goto done;
  snprintf(url, sizeof url, "file:///proc/self/fd/%d", fileno(file));
  if (curl_easy_setopt(easy, CURLOPT_URL, url) ||
      curl_easy_setopt(easy, CURLOPT_NOSIGNAL, 1L) ||
      curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, discard) ||
      curl_easy_setopt(easy, CURLOPT_XFERINFODATA, &t) ||
      curl_easy_setopt(easy, CURLOPT_XFERINFOFUNCTION, progress) ||
      curl_easy_setopt(easy, CURLOPT_NOPROGRESS, 0L)) goto done;
  mooncallback_retain(ctx);
  if (pthread_create(&thread, NULL, worker, &t)) {
    mooncallback_release(ctx);
    goto done;
  }
  if (pthread_join(thread, NULL)) abort();
  // The joined result remains available even if the completion did not fit.
  if (t.result == CURLE_OK && !t.progress_failed) status = t.completion;
done:
  if (easy) curl_easy_cleanup(easy);
  if (file) fclose(file);
  curl_global_cleanup();
  return status;
}
