#include "../../mooncallback.h"
#include <curl/curl.h>
#include <moonbit.h>
#include <sqlite3.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

struct sink {
  mooncallback_context *ctx;
  uint32_t id, gen;
};

static size_t chunk(char *data, size_t size, size_t count, void *user) {
  struct sink *s = user;
  size_t n = size * count;
  return mooncallback_post(s->ctx, s->id, s->gen, data, n) == MOONCALLBACK_ACCEPTED ? n : 0;
}

int32_t pipeline_transfer(mooncallback_context *ctx, int32_t id, int32_t gen) {
  const char *url = getenv("PIPE_URL");
  if (!url || strncmp(url, "file:///", 8) || curl_global_init(CURL_GLOBAL_DEFAULT)) return 0;
  // Synchronous perform keeps the borrowed producer valid for every write callback.
  struct sink s = {ctx, id, gen};
  CURL *easy = curl_easy_init();
  CURLcode rc = CURLE_FAILED_INIT;
  if (easy) {
    if (!(rc = curl_easy_setopt(easy, CURLOPT_URL, url)) &&
        !(rc = curl_easy_setopt(easy, CURLOPT_WRITEFUNCTION, chunk)) &&
        !(rc = curl_easy_setopt(easy, CURLOPT_WRITEDATA, &s)))
      rc = curl_easy_perform(easy);
    curl_easy_cleanup(easy);
  }
  if (rc) fprintf(stderr, "libcurl: %s\n", curl_easy_strerror(rc));
  curl_global_cleanup();
  return rc == CURLE_OK;
}

// The existing RunAsync adapter accepts a tensor file, one per process.
int32_t pipeline_stage(moonbit_bytes_t bytes, int32_t size) {
  const char *path = getenv("NN_INPUT");
  FILE *f = path ? fopen(path, "wbx") : NULL;
  if (!f) { perror("stage input"); return 0; }
  size_t n = fwrite(bytes, 1, size, f);
  return fclose(f) == 0 && n == (size_t)size;
}

int32_t pipeline_save(moonbit_bytes_t data, int32_t size) {
  const char *path = getenv("PIPE_DB"), *source = getenv("PIPE_SOURCE");
  if (!path || !source) return 0;
  sqlite3 *db = NULL;
  sqlite3_stmt *insert = NULL, *query = NULL;
  const char *schema = "CREATE TABLE IF NOT EXISTS predictions("
      "id INTEGER PRIMARY KEY, source TEXT NOT NULL, top TEXT NOT NULL CHECK(json_array_length(top)=5))";
  const char *sql = "INSERT INTO predictions(source,top) VALUES(?,json_extract(?,'$.top'))";
  const char *select = "SELECT top FROM predictions WHERE id=last_insert_rowid()";
  int ok = sqlite3_open(path, &db) == SQLITE_OK &&
      sqlite3_exec(db, schema, NULL, NULL, NULL) == SQLITE_OK &&
      sqlite3_prepare_v2(db, sql, -1, &insert, NULL) == SQLITE_OK &&
      sqlite3_bind_text(insert, 1, source, -1, SQLITE_TRANSIENT) == SQLITE_OK &&
      sqlite3_bind_text(insert, 2, (const char *)data, size, SQLITE_TRANSIENT) == SQLITE_OK &&
      sqlite3_step(insert) == SQLITE_DONE &&
      sqlite3_prepare_v2(db, select, -1, &query, NULL) == SQLITE_OK &&
      sqlite3_step(query) == SQLITE_ROW;
  const unsigned char *top = ok ? sqlite3_column_text(query, 0) : NULL;
  if (top) printf("{\"top\":%s}\n", top);
  else fprintf(stderr, "SQLite: %s\n", sqlite3_errmsg(db));
  ok = top != NULL;
  sqlite3_finalize(query);
  sqlite3_finalize(insert);
  return sqlite3_close(db) == SQLITE_OK && ok;
}
