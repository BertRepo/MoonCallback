#include "../../mooncallback.h"
#include <pthread.h>
#include <sqlite3.h>
#include <stdio.h>
#include <time.h>

enum { PAGE = 32 };

/* One device, one private inbox and one joinable reader in this example. */
static pthread_t reader;
static mooncallback_context *queue;
static uint32_t id, generation;
static int partial_batches;

static int stream(sqlite3_stmt *query) {
  int cursor = 0;
  for (;;) {
    mooncallback_message messages[PAGE];
    unsigned char samples[PAGE][4];
    if (sqlite3_bind_int(query, 1, cursor) != SQLITE_OK ||
        sqlite3_bind_int(query, 2, PAGE) != SQLITE_OK)
      return -1;
    size_t count = 0;
    int rc;
    while ((rc = sqlite3_step(query)) == SQLITE_ROW) {
      cursor = sqlite3_column_int(query, 0);
      int mv = sqlite3_column_int(query, 1);
      /* Two little-endian uint16 fields: sequence and millivolts. */
      unsigned char *p = samples[count];
      p[0] = cursor;
      p[1] = cursor >> 8;
      p[2] = mv;
      p[3] = mv >> 8;
      messages[count++] = (mooncallback_message){id, generation, p, 4};
    }
    if (rc != SQLITE_DONE || sqlite3_reset(query) != SQLITE_OK) return -1;
    if (!count) return 0;
    for (size_t offset = 0; offset < count;) {
      size_t accepted;
      mooncallback_result result = mooncallback_post_batch(
          queue, messages + offset, count - offset, &accepted);
      offset += accepted; /* Only retry the suffix, including the rejected row. */
      if (result == MOONCALLBACK_ACCEPTED) break;
      if (result != MOONCALLBACK_FULL) return -1;
      if (accepted) ++partial_batches;
      nanosleep(&(struct timespec){.tv_nsec = 1000000}, NULL);
    }
  }
}

static void *collect(void *unused) {
  (void)unused;
  sqlite3 *db = NULL;
  sqlite3_stmt *query = NULL;
  /* Simulate a device trace with a periodic voltage and a short last page. */
  const char *seed = "CREATE TABLE samples(seq INTEGER PRIMARY KEY, mv INTEGER);"
                     "WITH RECURSIVE device(n) AS (VALUES(1) UNION ALL "
                     "SELECT n+1 FROM device WHERE n<257) "
                     "INSERT INTO samples SELECT n, 3000+n%101 FROM device";
  const char *sql = "SELECT seq,mv FROM samples WHERE seq>? ORDER BY seq LIMIT ?";
  if (sqlite3_open(":memory:", &db) != SQLITE_OK ||
      sqlite3_exec(db, seed, NULL, NULL, NULL) != SQLITE_OK ||
      sqlite3_prepare_v2(db, sql, -1, &query, NULL) != SQLITE_OK ||
      stream(query) != 0) {
    if (sqlite3_errcode(db) != SQLITE_OK)
      fprintf(stderr, "SQLite: %s\n", sqlite3_errmsg(db));
    partial_batches = -1;
  }
  sqlite3_finalize(query);
  if (sqlite3_close(db) != SQLITE_OK) partial_batches = -1;
  mooncallback_close(queue); /* Wake the owner, preserving already accepted rows. */
  mooncallback_release(queue);
  return NULL;
}

int sqlite_samples_start(mooncallback_context *ctx, int sub, int gen) {
  queue = ctx;
  id = sub;
  generation = gen;
  partial_batches = 0;
  mooncallback_retain(ctx);
  int rc = pthread_create(&reader, NULL, collect, NULL);
  if (rc) mooncallback_release(ctx);
  return rc;
}

int sqlite_samples_join(void) {
  return pthread_join(reader, NULL) ? -1 : partial_batches;
}
