/* Large packets in every kind of compression, TLS versions, fingerprints and timeouts.
 */
#include "show.h"
#include <time.h>

static const char *setting(const char *name) {
  const char *value = getenv(name);
  return value ? value : "";
}

static MYSQL *start(int tls, const char *compression, unsigned int level) {
  MYSQL *m = mysql_init(NULL);
  unsigned int mode = tls ? SSL_MODE_REQUIRED : SSL_MODE_DISABLED;
  unsigned long largest = 40000000;
  bool yes = true;
  CHECK(!mysql_options(m, MYSQL_OPT_SSL_MODE, &mode));
  CHECK(!mysql_options(m, MYSQL_OPT_GET_SERVER_PUBLIC_KEY, &yes));
  CHECK(!mysql_options(m, MYSQL_OPT_MAX_ALLOWED_PACKET, &largest));
  if (compression) {
    CHECK(!mysql_options(m, MYSQL_OPT_COMPRESSION_ALGORITHMS, compression));
    CHECK(!mysql_options(m, MYSQL_OPT_ZSTD_COMPRESSION_LEVEL, &level));
  }
  return m;
}

static bool finish(MYSQL *m) {
  return mysql_real_connect(m, "127.0.0.1", "locked", "correct horse", "test",
                            (unsigned)atoi(setting("MYSQL_TEST_PORT")), NULL,
                            0) != NULL;
}

/* Send a text and get it back. SIZE is the size of the whole packet that carries it. */
static void echo(MYSQL *m, unsigned long size, bool stored) {
  static const char before[] = "SELECT '", after[] = "' AS t";
  /* The first byte of the packet tells the command. */
  unsigned long length = size - 1 - (sizeof before - 1) - (sizeof after - 1);
  char *sql = malloc(size);
  unsigned int state = 12345;
  CHECK(sql);
  memcpy(sql, before, sizeof before - 1);
  char *text = sql + sizeof before - 1;
  for (unsigned long i = 0; i < length; i++) {
    /* Half of the text can be compressed well. */
    if (i / 4096 % 2) {
      state = state * 1103515245u + 12345u;
      text[i] = (char)('!' + 7 + (state >> 16) % 52);
    } else {
      text[i] = 'x';
    }
  }
  memcpy(text + length, after, sizeof after - 1);
  if (mysql_real_query(m, sql, size - 1)) {
    show_error("  large", m);
    free(sql);
    return;
  }
  MYSQL_RES *res = stored ? mysql_store_result(m) : mysql_use_result(m);
  if (!res) {
    show_error("  result", m);
    exit(1);
  }
  MYSQL_ROW row = mysql_fetch_row(res);
  CHECK(row && mysql_fetch_lengths(res)[0] == length);
  printf("  %lu: %s\n", size, memcmp(row[0], text, length) ? "WRONG" : "same");
  CHECK(!mysql_fetch_row(res));
  mysql_free_result(res);
  free(sql);
}

static void compression(int tls, const char *algorithms, unsigned int level) {
  /* One less, exactly, and one more than the first packet can hold. */
  static const unsigned long sizes[] = {60, 16777214, 16777215, 16777216, 20000000};
  MYSQL *m = start(tls, algorithms, level);
  printf("TLS %d, %s %u\n", tls, shown(algorithms), level);
  if (!finish(m)) {
    show_error("  not connected", m);
  } else {
    show_query(m, "SHOW SESSION STATUS LIKE 'Compression'");
    for (size_t i = 0; i < sizeof sizes / sizeof *sizes; i++) {
      echo(m, sizes[i], i % 2 == 0);
    }
  }
  mysql_close(m);
}

static void versions(void) {
  static const char *const all[][3] = {
      {"TLSv1.2", NULL, NULL},
      {"TLSv1.3", NULL, NULL},
      {"TLSv1.2,TLSv1.3", NULL, "TLS_AES_128_GCM_SHA256"},
      {"TLSv1.2", "ECDHE-RSA-AES128-GCM-SHA256", NULL},
      {"TLSv9", NULL, NULL},
      {"TLSv1.2", "NONSENSE", NULL}};
  for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
    MYSQL *m = start(1, NULL, 0);
    CHECK(!mysql_options(m, MYSQL_OPT_TLS_VERSION, all[i][0]));
    if (all[i][1]) {
      CHECK(!mysql_options(m, MYSQL_OPT_SSL_CIPHER, all[i][1]));
    }
    if (all[i][2]) {
      CHECK(!mysql_options(m, MYSQL_OPT_TLS_CIPHERSUITES, all[i][2]));
    }
    if (finish(m)) {
      printf("%s: %s\n", all[i][0], mysql_get_ssl_cipher(m));
    } else {
      show_error(all[i][0], m);
    }
    mysql_close(m);
  }
}

static void identity(void) {
  unsigned int mode = SSL_MODE_VERIFY_IDENTITY;
  char path[512];
  MYSQL *m = start(1, NULL, 0);
  snprintf(path, sizeof path, "%s/ca.pem", setting("MYSQL_TEST_KEYS"));
  CHECK(!mysql_options(m, MYSQL_OPT_SSL_MODE, &mode));
  CHECK(!finish(m));
  show_error("unknown issuer", m);
  CHECK(!mysql_options(m, MYSQL_OPT_SSL_CA, path));
  CHECK(!finish(m));
  show_error("other name", m);
  mode = SSL_MODE_VERIFY_CA;
  CHECK(!mysql_options(m, MYSQL_OPT_SSL_MODE, &mode));
  printf("known issuer: %d\n", finish(m));
  mysql_close(m);
}

static void fingerprint(void) {
  const char *known = getenv("MYSQL_TEST_FINGERPRINT");
  char list[512];
  CHECK(known);
  MYSQL *m = start(1, NULL, 0);
  CHECK(!mysql_options(m, MARIADB_OPT_TLS_PEER_FP, known));
  printf("fingerprint: %d\n", finish(m));
  mysql_close(m);
  snprintf(list, sizeof list, "%s/fingerprints.txt", setting("MYSQL_TEST_FILES"));
  m = start(1, NULL, 0);
  CHECK(!mysql_options(m, MARIADB_OPT_TLS_PEER_FP_LIST, list));
  printf("one of two: %d\n", finish(m));
  mysql_close(m);
}

static void timeouts(void) {
  unsigned int second = 1;
  MYSQL *m = start(1, NULL, 0);
  CHECK(!mysql_options(m, MYSQL_OPT_READ_TIMEOUT, &second));
  CHECK(finish(m));
  time_t begin = time(NULL);
  CHECK(mysql_query(m, "SELECT SLEEP(9)"));
  show_error("slow", m);
  CHECK(mysql_query(m, "SELECT 1"));
  show_error("after", m);
  printf("in time %d\n", time(NULL) - begin < 5);
  mysql_close(m);
}

int main(void) {
  compression(0, NULL, 0);
  compression(1, NULL, 0);
  compression(0, "zlib", 0);
  compression(1, "zstd", 3);
  compression(0, "zstd,zlib", 12);
  compression(0, "unknown", 0);
  versions();
  if (getenv("MYSQL_TEST_KEYS")) {
    identity();
  }
  fingerprint();
  timeouts();
  printf("done\n");
  return 0;
}
