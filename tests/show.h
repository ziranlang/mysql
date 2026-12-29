/* Print results the same way natively and on ZX. */
#include <mysql.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) check((condition) != 0, #condition, __LINE__)

static inline void check(int ok, const char *text, int line) {
  if (!ok) {
    printf("FAILED line %d: %s\n", line, text);
    exit(1);
  }
}

static inline const char *shown(const char *text) {
  return text ? text : "(none)";
}

static inline void show_error(const char *label, MYSQL *m) {
  printf("%s: %u %s \"%s\"\n", label, mysql_errno(m), mysql_sqlstate(m),
         mysql_error(m));
}

static inline void show_fields(MYSQL_RES *res) {
  MYSQL_FIELD *f;
  mysql_field_seek(res, 0);
  while ((f = mysql_fetch_field(res))) {
    printf("  field %s (%s) of %s.%s.%s type=%d length=%lu longest=%lu flags=%u "
           "decimals=%u charset=%u default=%s\n",
           f->name, shown(f->org_name), shown(f->db), shown(f->table),
           shown(f->org_table), f->type, f->length, f->max_length, f->flags,
           f->decimals, f->charsetnr, shown(f->def));
  }
}

static inline void show_row(MYSQL_RES *res, MYSQL_ROW row) {
  unsigned long *lengths = mysql_fetch_lengths(res);
  for (unsigned int i = 0; i < mysql_num_fields(res); i++) {
    printf(i ? " | " : "  ");
    if (!row[i]) {
      printf("null");
      continue;
    }
    bool text = true;
    for (unsigned long k = 0; k < lengths[i]; k++) {
      text = text && (unsigned char)row[i][k] >= ' ';
    }
    for (unsigned long k = 0; k < lengths[i]; k++) {
      printf(text ? "%c" : "%02x", (unsigned char)row[i][k]);
    }
  }
  printf("\n");
}

/* Print a result and free it. */
static inline void show_result(MYSQL_RES *res, bool fields) {
  MYSQL_ROW row;
  if (!res) {
    printf("  no result\n");
    return;
  }
  if (fields) {
    show_fields(res);
  }
  while ((row = mysql_fetch_row(res))) {
    show_row(res, row);
  }
  printf("  %d rows, %u columns\n", (int)mysql_num_rows(res), mysql_num_fields(res));
  mysql_free_result(res);
}

/* Run a query and print what it returns. */
static inline void show_query(MYSQL *m, const char *sql) {
  printf("%s\n", sql);
  if (mysql_query(m, sql)) {
    show_error("  error", m);
    return;
  }
  MYSQL_RES *res = mysql_store_result(m);
  if (res) {
    show_result(res, false);
  } else {
    printf("  %d changed, id %d, %u warnings, %s\n", (int)mysql_affected_rows(m),
           (int)mysql_insert_id(m), mysql_warning_count(m), shown(mysql_info(m)));
  }
}

/* A connection to the first test server. */
static inline MYSQL *test_connection(unsigned long flags) {
  MYSQL *m = mysql_init(NULL);
  if (!mysql_real_connect(m, NULL, "tester", "", "test", 0, getenv("MYSQL_TEST"),
                          flags)) {
    show_error("no connection", m);
    exit(1);
  }
  return m;
}

/* Wait a little before another try. */
static inline void test_wait(void) {
  MYSQL *m = test_connection(0);
  CHECK(!mysql_query(m, "DO SLEEP(0.01)"));
  mysql_close(m);
}
