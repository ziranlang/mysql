/* Files that a client sends, and the binary log of the server. */
#include "show.h"

/* ---- LOAD DATA LOCAL ---- */

typedef struct Source {
  const char *text;
  size_t at;
  int closed;
} Source;

static int source_open(void **file, const char *name, void *data) {
  Source *s = data;
  printf("open %s\n", name);
  s->at = 0;
  *file = s;
  return strcmp(name, "refused") == 0;
}

/* Give the rows in small parts. */
static int source_read(void *file, char *buffer, unsigned int size) {
  Source *s = file;
  size_t left = strlen(s->text + s->at);
  size_t part = left < 5 ? left : 5;
  if (!strcmp(s->text, "broken")) {
    return -1;
  }
  CHECK(size > part);
  memcpy(buffer, s->text + s->at, part);
  s->at += part;
  return (int)part;
}

static void source_close(void *file) {
  ((Source *)file)->closed++;
}

static int source_error(void *file, char *buffer, unsigned int size) {
  snprintf(buffer, size, "no rows from \"%s\"", ((Source *)file)->text);
  return 4321;
}

static void load(MYSQL *m, const char *file) {
  char sql[600];
  snprintf(sql, sizeof sql, "LOAD DATA LOCAL INFILE '%s' INTO TABLE loaded", file);
  if (mysql_query(m, sql)) {
    printf("not loaded: %u \"%s\"\n", mysql_errno(m), mysql_error(m));
  } else {
    printf("loaded %d: %s\n", (int)mysql_affected_rows(m), mysql_info(m));
  }
}

static void local_files(void) {
  MYSQL *m = mysql_init(NULL);
  Source source = {"7\tseven\n8\teight\n", 0, 0};
  char path[512];
  CHECK(!mysql_options(m, MYSQL_OPT_LOCAL_INFILE, NULL));
  CHECK(mysql_real_connect(m, NULL, "tester", "", "test", 0, getenv("MYSQL_TEST"), 0));
  CHECK(!mysql_query(m, "CREATE TEMPORARY TABLE loaded (n INT, name VARCHAR(20))"));
  snprintf(path, sizeof path, "%s/rows.txt", getenv("MYSQL_TEST_FILES"));
  load(m, path);
  mysql_set_local_infile_handler(m, source_open, source_read, source_close,
                                 source_error, &source);
  load(m, "from the program");
  load(m, "refused");
  source.text = "broken";
  load(m, "broken");
  printf("closed %d times\n", source.closed);
  mysql_set_local_infile_default(m);
  load(m, path);
  load(m, "/nowhere/rows.txt");
  show_query(m, "SELECT n, name, COUNT(*) FROM loaded GROUP BY n, name ORDER BY n");
  mysql_close(m);
}

/* ---- binary log ---- */

static void all_transactions(MYSQL_RPL *log, unsigned char *packet) {
  printf("asked for %d bytes, argument %s\n", (int)log->gtid_set_encoded_size,
         (const char *)log->gtid_set_arg);
  memset(packet, 0, log->gtid_set_encoded_size);
}

static bool contains(const unsigned char *data, unsigned long size, const char *text) {
  size_t length = strlen(text);
  for (unsigned long i = 0; i + length <= size; i++) {
    if (!memcmp(data + i, text, length)) {
      return true;
    }
  }
  return false;
}

/* Read the log to its end, and look for a statement of this program. The server ends
 * the connection after it. */
static void read_log(MYSQL_RPL *log, const char *mark) {
  MYSQL *m = test_connection(0);
  int events = 0, found = 0;
  /* MariaDB has the older of the two names. */
  CHECK(!mysql_query(m, "SET @source_binlog_checksum = 'NONE', "
                        "@master_binlog_checksum = 'NONE'"));
  if (mysql_binlog_open(m, log)) {
    show_error("log", m);
    exit(1);
  }
  for (;;) {
    if (mysql_binlog_fetch(m, log)) {
      show_error("event", m);
      break;
    }
    if (!log->size) {
      break;
    }
    /* A zero byte, the time, and the type of the event. */
    CHECK(log->size > 19 && log->buffer[0] == 0);
    if (events < 3) {
      printf("event %d\n", log->buffer[5]);
    }
    events++;
    found += contains(log->buffer, log->size, mark);
  }
  mysql_binlog_close(m, log);
  mysql_close(m);
  printf("found %d, more than the start: %d\n", found, events > 3);
}

static void binary_log(void) {
  MYSQL *m = test_connection(0);
  char mark[40], sql[100];
  unsigned char nothing[8] = {0};

  enum { STOP_AT_THE_END = 1 };

  snprintf(mark, sizeof mark, "logged_%lu", mysql_thread_id(m));
  snprintf(sql, sizeof sql, "CREATE TABLE %s (n INT)", mark);
  CHECK(!mysql_query(m, sql));
  snprintf(sql, sizeof sql, "log.000001 and more");
  MYSQL_RPL log = {.file_name_length = 10,
                   .file_name = sql,
                   .start_position = 4,
                   .server_id = 77,
                   .flags = STOP_AT_THE_END};
  read_log(&log, mark);
  char argument[] = "of the program";
  log = (MYSQL_RPL){.file_name = "",
                    .start_position = 4,
                    .server_id = 77,
                    .flags = STOP_AT_THE_END | MYSQL_RPL_GTID,
                    .gtid_set_encoded_size = 8,
                    .fix_gtid_set = all_transactions,
                    .gtid_set_arg = argument};
  read_log(&log, mark);
  log.fix_gtid_set = NULL;
  log.gtid_set_arg = nothing;
  read_log(&log, mark);
  log = (MYSQL_RPL){.file_name = "log.999999", .start_position = 4, .server_id = 77};
  CHECK(!mysql_binlog_open(m, &log));
  CHECK(mysql_binlog_fetch(m, &log));
  show_error("missing", m);
  mysql_binlog_close(m, &log);
  mysql_close(m);
  m = test_connection(0);
  snprintf(sql, sizeof sql, "DROP TABLE %s", mark);
  CHECK(!mysql_query(m, sql));
  mysql_close(m);
}

#ifdef REFERENCE
/* The library has no header with this function. */
char *get_tty_password(const char *);
#endif

static void password(void) {
  char *typed = get_tty_password("Password: ");
  printf("typed %s\n", shown(typed));
#ifndef REFERENCE
  free(typed);
#endif
}

int main(void) {
  local_files();
  binary_log();
  password();
  mysql_server_end();
  printf("done\n");
  return 0;
}
