/* Prepared statements: parameters, bound results, cursors and long data. */
#include "show.h"

static void show_statement(const char *label, MYSQL_STMT *stmt) {
  printf("%s: %u %s \"%s\"\n", label, mysql_stmt_errno(stmt), mysql_stmt_sqlstate(stmt),
         mysql_stmt_error(stmt));
}

static MYSQL_STMT *prepared(MYSQL *m, const char *sql) {
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  CHECK(stmt);
  if (mysql_stmt_prepare(stmt, sql, strlen(sql))) {
    show_statement(sql, stmt);
    exit(1);
  }
  printf("%s: %lu parameters, %u columns\n", sql, mysql_stmt_param_count(stmt),
         mysql_stmt_field_count(stmt));
  return stmt;
}

static void execute(MYSQL_STMT *stmt) {
  if (mysql_stmt_execute(stmt)) {
    show_statement("not executed", stmt);
    exit(1);
  }
}

static void bind(MYSQL_BIND *b, enum enum_field_types type, void *buffer,
                 unsigned long size) {
  b->buffer_type = type;
  b->buffer = buffer;
  b->buffer_length = size;
}

/* Insert every kind of value, then read it back. */
static void values(MYSQL *m) {
  CHECK(!mysql_query(
      m, "CREATE TEMPORARY TABLE kinds (id INT AUTO_INCREMENT PRIMARY KEY, "
         "tiny TINYINT, small SMALLINT UNSIGNED, large BIGINT, real4 FLOAT, "
         "real8 DOUBLE, text VARCHAR(40), day DATE, moment DATETIME(6), "
         "span TIME(3), data BLOB)"));
  MYSQL_STMT *stmt = prepared(m, "INSERT INTO kinds (tiny, small, large, real4, real8, "
                                 "text, day, moment, span, data) VALUES "
                                 "(?, ?, ?, ?, ?, ?, ?, ?, ?, ?)");
  signed char tiny = -5;
  unsigned short small = 65000;
  long long large = -1234567890123;
  float real4 = 1.5f;
  double real8 = 3.25;
  char text[40] = "first text";
  unsigned long length = 5;
  MYSQL_TIME day, moment, span;
  bool is_null = false;
  MYSQL_BIND in[10];
  memset(in, 0, sizeof in);
  memset(&day, 0, sizeof day);
  day.year = 2026;
  day.month = 12;
  day.day = 29;
  moment = span = day;
  moment.hour = 13;
  moment.minute = 14;
  moment.second = 15;
  moment.second_part = 123456;
  memset(&span, 0, sizeof span);
  span.neg = true;
  span.hour = 30;
  span.second_part = 7000;
  bind(&in[0], MYSQL_TYPE_TINY, &tiny, 0);
  bind(&in[1], MYSQL_TYPE_SHORT, &small, 0);
  in[1].is_unsigned = true;
  bind(&in[2], MYSQL_TYPE_LONGLONG, &large, 0);
  bind(&in[3], MYSQL_TYPE_FLOAT, &real4, 0);
  bind(&in[4], MYSQL_TYPE_DOUBLE, &real8, 0);
  bind(&in[5], MYSQL_TYPE_STRING, text, sizeof text);
  in[5].length = &length;
  bind(&in[6], MYSQL_TYPE_DATE, &day, 0);
  bind(&in[7], MYSQL_TYPE_DATETIME, &moment, 0);
  bind(&in[8], MYSQL_TYPE_TIME, &span, 0);
  bind(&in[9], MYSQL_TYPE_BLOB, NULL, 0);
  in[9].is_null = &is_null;
  CHECK(!mysql_stmt_bind_param(stmt, in));
  CHECK(!mysql_stmt_send_long_data(stmt, 9, "long\0", 5));
  CHECK(!mysql_stmt_send_long_data(stmt, 9, "data", 4));
  execute(stmt);
  printf("inserted %d as %d\n", (int)mysql_stmt_affected_rows(stmt),
         (int)mysql_stmt_insert_id(stmt));
  /* The buffers are read again. */
  tiny = 100;
  small = 1;
  large = 9;
  strcpy(text, "second one");
  length = 10;
  is_null = true;
  CHECK(!mysql_stmt_reset(stmt));
  execute(stmt);
  printf("inserted %d as %d\n", (int)mysql_stmt_affected_rows(stmt),
         (int)mysql_stmt_insert_id(stmt));
  CHECK(mysql_stmt_send_long_data(stmt, 20, "x", 1));
  show_statement("long", stmt);
  CHECK(!mysql_stmt_close(stmt));
  show_query(m, "SELECT * FROM kinds ORDER BY id");

  stmt = prepared(m, "SELECT id, tiny, small, large, real4, real8, text, day, moment, "
                     "span, data FROM kinds ORDER BY id");
  int id = 0;
  char data[4] = "";
  unsigned long lengths[11];
  bool nulls[11], errors[11];
  MYSQL_BIND out[11];
  memset(out, 0, sizeof out);
  memset(lengths, 0, sizeof lengths);
  bind(&out[0], MYSQL_TYPE_LONG, &id, 0);
  bind(&out[1], MYSQL_TYPE_TINY, &tiny, 0);
  bind(&out[2], MYSQL_TYPE_SHORT, &small, 0);
  out[2].is_unsigned = true;
  bind(&out[3], MYSQL_TYPE_LONGLONG, &large, 0);
  bind(&out[4], MYSQL_TYPE_FLOAT, &real4, 0);
  bind(&out[5], MYSQL_TYPE_DOUBLE, &real8, 0);
  bind(&out[6], MYSQL_TYPE_STRING, text, sizeof text);
  bind(&out[7], MYSQL_TYPE_DATE, &day, 0);
  bind(&out[8], MYSQL_TYPE_DATETIME, &moment, 0);
  bind(&out[9], MYSQL_TYPE_TIME, &span, 0);
  bind(&out[10], MYSQL_TYPE_BLOB, data, sizeof data);
  for (int i = 0; i < 11; i++) {
    out[i].length = &lengths[i];
    out[i].is_null = &nulls[i];
    out[i].error = &errors[i];
  }
  execute(stmt);
  CHECK(!mysql_stmt_bind_result(stmt, out));
  int status;
  while ((status = mysql_stmt_fetch(stmt)) != MYSQL_NO_DATA) {
    printf("%d: %d %d %u %d %.2f %.2f %.*s %u-%u-%u %u:%u:%u.%lu %d %u.%lu data %lu "
           "null %d "
           "cut %d\n",
           status, id, tiny, small, (int)(large % 1000000), real4, real8,
           (int)lengths[6], text, day.year, day.month, day.day, moment.hour,
           moment.minute, moment.second, moment.second_part, span.neg, span.hour,
           span.second_part, lengths[10], nulls[10], errors[10]);
    if (status == MYSQL_DATA_TRUNCATED) {
      char part[8] = "";
      unsigned long size = 0;
      MYSQL_BIND column;
      memset(&column, 0, sizeof column);
      bind(&column, MYSQL_TYPE_STRING, part, 4);
      column.length = &size;
      CHECK(!mysql_stmt_fetch_column(stmt, &column, 10, 5));
      printf("  part \"%s\" of %lu\n", part, size);
      CHECK(mysql_stmt_fetch_column(stmt, &column, 11, 0));
      show_statement("  column", stmt);
    }
  }
  CHECK(!mysql_stmt_free_result(stmt));
  CHECK(!mysql_stmt_close(stmt));
}

/* A result in the client's memory, and moving around in it. */
static void stored(MYSQL *m) {
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  bool longest = true;
  CHECK(!mysql_stmt_attr_set(stmt, STMT_ATTR_UPDATE_MAX_LENGTH, &longest));
  const char sql[] =
      "SELECT 1 AS n, 'a' AS t UNION SELECT 2, 'four' UNION SELECT 3, NULL";
  CHECK(!mysql_stmt_prepare(stmt, sql, sizeof sql - 1));
  MYSQL_RES *meta = mysql_stmt_result_metadata(stmt);
  CHECK(meta);
  show_fields(meta);
  execute(stmt);
  int n = 0;
  char text[8];
  unsigned long length = 0;
  bool is_null = false;
  MYSQL_BIND out[2];
  memset(out, 0, sizeof out);
  bind(&out[0], MYSQL_TYPE_LONG, &n, 0);
  bind(&out[1], MYSQL_TYPE_STRING, text, sizeof text);
  out[1].length = &length;
  out[1].is_null = &is_null;
  CHECK(!mysql_stmt_bind_result(stmt, out));
  CHECK(!mysql_stmt_store_result(stmt));
  printf("stored %d rows, longest %lu\n", (int)mysql_stmt_num_rows(stmt),
         mysql_fetch_field_direct(meta, 1)->max_length);
  mysql_free_result(meta);
  MYSQL_ROW_OFFSET second = NULL;
  for (int i = 0; i < 3; i++) {
    CHECK(!mysql_stmt_fetch(stmt));
    printf("  %d %.*s\n", n, is_null ? 4 : (int)length, is_null ? "null" : text);
    if (n == 1) {
      second = mysql_stmt_row_tell(stmt);
    }
  }
  printf("end: %d\n", mysql_stmt_row_tell(stmt) == NULL);
  mysql_stmt_row_seek(stmt, second);
  CHECK(!mysql_stmt_fetch(stmt) && n == 2);
  mysql_stmt_data_seek(stmt, 2);
  CHECK(!mysql_stmt_fetch(stmt) && n == 3);
  mysql_stmt_data_seek(stmt, 0);
  CHECK(!mysql_stmt_fetch(stmt) && n == 1);
  CHECK(mysql_stmt_row_seek(stmt, NULL) == second);
  CHECK(mysql_stmt_fetch(stmt) == MYSQL_NO_DATA);
  CHECK(!mysql_stmt_close(stmt));
}

/* Rows that stay on the server until they are fetched. */
static void cursors(MYSQL *m) {
  MYSQL_STMT *stmt =
      prepared(m, "SELECT table_name FROM information_schema.tables WHERE "
                  "table_schema = 'test' ORDER BY 1");
  unsigned long type = CURSOR_TYPE_READ_ONLY, rows = 1, read = 0;
  CHECK(!mysql_stmt_attr_set(stmt, STMT_ATTR_CURSOR_TYPE, &type));
  CHECK(!mysql_stmt_attr_set(stmt, STMT_ATTR_PREFETCH_ROWS, &rows));
  CHECK(!mysql_stmt_attr_get(stmt, STMT_ATTR_CURSOR_TYPE, &read) && read == type);
  char name[32] = "";
  MYSQL_BIND out;
  memset(&out, 0, sizeof out);
  bind(&out, MYSQL_TYPE_STRING, name, sizeof name);
  execute(stmt);
  CHECK(!mysql_stmt_bind_result(stmt, &out));
  while (!mysql_stmt_fetch(stmt)) {
    printf("  table %s\n", name);
    /* The connection is free between two rows. */
    CHECK(!mysql_ping(m));
  }
  CHECK(!mysql_stmt_close(stmt));
}

static void procedures(MYSQL *m) {
  MYSQL_STMT *stmt = prepared(m, "CALL test.pair(?, ?)");
  int n = 21, times = 3;
  MYSQL_BIND in[2];
  memset(in, 0, sizeof in);
  bind(&in[0], MYSQL_TYPE_LONG, &n, 0);
  bind(&in[1], MYSQL_TYPE_LONG, &times, 0);
  CHECK(!mysql_stmt_bind_param(stmt, in));
  execute(stmt);
  int status;
  do {
    int value = 0;
    MYSQL_BIND out;
    memset(&out, 0, sizeof out);
    bind(&out, MYSQL_TYPE_LONG, &value, 0);
    if (mysql_stmt_field_count(stmt)) {
      CHECK(!mysql_stmt_bind_result(stmt, &out));
      while (!mysql_stmt_fetch(stmt)) {
        printf("  value %d\n", value);
      }
    }
    status = mysql_stmt_next_result(stmt);
    printf("  next %d\n", status);
  } while (!status);
  CHECK(!mysql_stmt_close(stmt));
}

static void names(MYSQL *m) {
  MYSQL_STMT *stmt = prepared(m, "SELECT ?, mysql_query_attribute_string('tag')");
  int n = 5;
  char tag[] = "blue";
  const char *list[] = {NULL, "tag"};
  MYSQL_BIND in[2], out[2];
  memset(in, 0, sizeof in);
  memset(out, 0, sizeof out);
  bind(&in[0], MYSQL_TYPE_LONG, &n, 0);
  bind(&in[1], MYSQL_TYPE_STRING, tag, 4);
  CHECK(!mysql_stmt_bind_named_param(stmt, in, 2, list));
  execute(stmt);
  char text[16] = "";
  int value = 0;
  bind(&out[0], MYSQL_TYPE_LONG, &value, 0);
  bind(&out[1], MYSQL_TYPE_STRING, text, sizeof text);
  CHECK(!mysql_stmt_bind_result(stmt, out));
  CHECK(!mysql_stmt_fetch(stmt));
  printf("  %d %s\n", value, text);
  CHECK(!mysql_stmt_free_result(stmt));
  in[0].buffer_type = MYSQL_TYPE_GEOMETRY;
  CHECK(mysql_stmt_bind_named_param(stmt, in, 2, list));
  printf("bind: %u\n", mysql_stmt_errno(stmt));
  CHECK(!mysql_stmt_close(stmt));
}

static void errors(MYSQL *m) {
  MYSQL_STMT *stmt = mysql_stmt_init(m), *fresh = mysql_stmt_init(m);
  CHECK(mysql_stmt_prepare(stmt, "SELECT * FROM missing", 21));
  show_statement("prepare", stmt);
  show_error("  client", m);
  /* The reference asks the server, which has another number for this. */
  CHECK(mysql_stmt_execute(fresh));
  CHECK(!mysql_stmt_prepare(stmt, "SELECT ?", 8));
  CHECK(mysql_stmt_execute(stmt));
  show_statement("no value", stmt);
  CHECK(mysql_stmt_fetch(stmt));
  show_statement("no row", stmt);
  CHECK(!mysql_stmt_param_metadata(stmt));
  CHECK(!mysql_reset_connection(m));
  show_statement("reset", stmt);
  show_statement("reset", fresh);
  CHECK(mysql_stmt_execute(stmt));
  show_statement("after", stmt);
  CHECK(!mysql_stmt_close(stmt));
  CHECK(!mysql_stmt_close(fresh));
  stmt = prepared(m, "SELECT 1");
  mysql_close(m);
  CHECK(mysql_stmt_execute(stmt) && mysql_stmt_errno(stmt));
  CHECK(!mysql_stmt_close(stmt));
}

/* Whether the connection takes a query after a statement went away. */
static void show_free(const char *label, MYSQL *m) {
  if (mysql_query(m, "SELECT 'next'")) {
    printf("%s: %u, more %d\n", label, mysql_errno(m), mysql_more_results(m));
    return;
  }
  mysql_free_result(mysql_store_result(m));
  printf("%s: free, error %u\n", label, mysql_errno(m));
}

/* Close a statement whose results the program did not read. */
static void pending(void) {
  static const char *const labels[] = {"unread",        "one row read", "stored",
                                       "second result", "error later",  "other query"};
  for (int i = 0; i < 6; i++) {
    MYSQL *m = test_connection(CLIENT_MULTI_STATEMENTS);
    MYSQL_STMT *stmt = mysql_stmt_init(m);
    const char *sql = i == 4   ? "CALL failing()"
                      : i == 5 ? "SELECT 1"
                               : "CALL several()";
    mysql_query(m, "DROP PROCEDURE IF EXISTS several");
    mysql_query(m, "DROP PROCEDURE IF EXISTS failing");
    CHECK(!mysql_query(m, "CREATE PROCEDURE several() BEGIN SELECT 1 UNION SELECT 2; "
                          "SELECT 3; SELECT 4; END"));
    CHECK(!mysql_query(m, "CREATE PROCEDURE failing() BEGIN SELECT 1; "
                          "SIGNAL SQLSTATE '45000'; END"));
    CHECK(!mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql)));
    CHECK(!mysql_stmt_execute(stmt));
    if (i == 1) {
      CHECK(!mysql_stmt_fetch(stmt));
    } else if (i == 2 || i == 5) {
      CHECK(!mysql_stmt_store_result(stmt));
    } else if (i == 3) {
      CHECK(!mysql_stmt_free_result(stmt) && !mysql_stmt_next_result(stmt));
    }
    if (i == 5) {
      /* These results are not the ones of the statement. */
      CHECK(!mysql_query(m, "SELECT 5; SELECT 6"));
      mysql_free_result(mysql_store_result(m));
    }
    printf("close %d\n", mysql_stmt_close(stmt));
    if (i == 5) {
      CHECK(!mysql_next_result(m));
      show_result(mysql_store_result(m), false);
    }
    show_free(labels[i], m);
    mysql_close(m);
  }
}

int main(void) {
  MYSQL *m = test_connection(0);
  values(m);
  stored(m);
  cursors(m);
  procedures(m);
  if (!strstr(mysql_get_server_info(m), "MariaDB")) {
    names(m);
  }
  errors(m);
  pending();
  printf("done\n");
  return 0;
}
