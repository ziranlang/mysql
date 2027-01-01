/* Rows that the binary log has, compared with what the server itself selects. */
#include "show.h"

#include <inttypes.h>

enum { COLUMNS = 40 };

/* The server ends the connection that reads the log. */
static MYSQL *m, *reader;
static char file[100];

static void query(const char *text) {
  if (mysql_query(m, text)) {
    printf("%s\n%u %s\n", text, mysql_errno(m), mysql_error(m));
    exit(1);
  }
}

static MARIADB_RPL *follow(unsigned int unpack) {
  reader = test_connection(0);
  MARIADB_RPL *rpl = mariadb_rpl_init(reader);
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_SERVER_ID, 77));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_FILENAME, file, strlen(file)));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_START, 4ul));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_UNCOMPRESS, unpack));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_EXTRACT_VALUES, 1));
  CHECK(
      !mariadb_rpl_optionsv(rpl, MARIADB_RPL_FLAGS, MARIADB_RPL_BINLOG_DUMP_NON_BLOCK));
  if (mariadb_rpl_open(rpl)) {
    printf("open: %u %s\n", mariadb_rpl_errno(rpl), mariadb_rpl_error(rpl));
    exit(1);
  }
  return rpl;
}

/* Begin a new file of the log and remember its name. */
static void begin(void) {
  query("FLUSH BINARY LOGS");
  CHECK(!mysql_query(m, "SHOW BINARY LOG STATUS") ||
        !mysql_query(m, "SHOW MASTER STATUS"));
  MYSQL_RES *res = mysql_store_result(m);
  snprintf(file, sizeof file, "%s", mysql_fetch_row(res)[0]);
  mysql_free_result(res);
}

/* Write a value as the server writes it. */
static size_t value_text(const MARIADB_RPL_VALUE *v, char *to, size_t size) {
  const MYSQL_TIME *t = &v->val.tm;
  char part[20] = "";
  switch (v->field_type) {
  case MYSQL_TYPE_TINY:
  case MYSQL_TYPE_SHORT:
  case MYSQL_TYPE_INT24:
  case MYSQL_TYPE_LONG:
  case MYSQL_TYPE_LONGLONG:
  case MYSQL_TYPE_YEAR:
  case MYSQL_TYPE_ENUM:
  case MYSQL_TYPE_SET:
    return (size_t)snprintf(to, size, v->is_signed ? "%" PRId64 : "%" PRIu64,
                            v->val.ll);
  case MYSQL_TYPE_TIMESTAMP2:
  case MYSQL_TYPE_TIMESTAMP:
    return (size_t)snprintf(to, size, "%" PRIu64 ".%06" PRIu64, v->val.ull & 0xffffffff,
                            v->val.ull >> 32);
  case MYSQL_TYPE_FLOAT:
    return (size_t)snprintf(to, size, "%.3f", (double)v->val.f);
  case MYSQL_TYPE_DOUBLE:
    return (size_t)snprintf(to, size, "%.6f", v->val.d);
  case MYSQL_TYPE_DATE:
    CHECK(t->time_type == MYSQL_TIMESTAMP_DATE);
    return (size_t)snprintf(to, size, "%04u-%02u-%02u", t->year, t->month, t->day);
  case MYSQL_TYPE_TIME:
  case MYSQL_TYPE_DATETIME:
    snprintf(part, sizeof part, ".%06lu", t->second_part);
    if (v->field_type == MYSQL_TYPE_TIME) {
      CHECK(t->time_type == MYSQL_TIMESTAMP_TIME);
      return (size_t)snprintf(to, size, "%s%02u:%02u:%02u%s", t->neg ? "-" : "",
                              t->hour, t->minute, t->second, part);
    }
    CHECK(t->time_type == MYSQL_TIMESTAMP_DATETIME);
    return (size_t)snprintf(to, size, "%04u-%02u-%02u %02u:%02u:%02u%s", t->year,
                            t->month, t->day, t->hour, t->minute, t->second, part);
  case MYSQL_TYPE_NEWDECIMAL: {
    /* The client leaves out a zero before the point. */
    bool minus = v->val.str.str[0] == '-';
    const char *digits = v->val.str.str + minus;
    return (size_t)snprintf(to, size, "%s%s%.*s", minus ? "-" : "",
                            *digits == '.' ? "0" : "", (int)v->val.str.length - minus,
                            digits);
  }
  default:
    CHECK(v->val.str.length < size);
    memcpy(to, v->val.str.str, v->val.str.length);
    return v->val.str.length;
  }
}

/* Fill a new table, read its rows from the log, and compare each value with the text
 * that the server gives for COLUMNS. */
static void compare(const char *table, const char *create, const char *columns,
                    const char *insert, unsigned int unpack) {
  static char got[70000];
  char text[3000];
  snprintf(text, sizeof text, "CREATE OR REPLACE TABLE %s (%s)", table, create);
  if (!mariadb_connection(m)) {
    snprintf(text, sizeof text, "DROP TABLE IF EXISTS %s", table);
    query(text);
    snprintf(text, sizeof text, "CREATE TABLE %s (%s)", table, create);
  }
  query(text);
  begin();
  snprintf(text, sizeof text, "INSERT INTO %s VALUES %s", table, insert);
  query(text);
  snprintf(text, sizeof text, "SELECT %s FROM %s ORDER BY 1", columns, table);
  query(text);
  MYSQL_RES *res = mysql_store_result(m);
  MARIADB_RPL *rpl = follow(unpack);
  MARIADB_RPL_EVENT *e, *map = NULL;
  int rows = 0, values = 0, types[COLUMNS] = {0};
  unsigned int count = mysql_num_fields(res);
  while ((e = mariadb_rpl_fetch(rpl, NULL))) {
    if (e->event_type == TABLE_MAP_EVENT) {
      mariadb_free_rpl_event(map);
      map = e;
      continue;
    }
    if (zm_has_rows(e->event_type)) {
      MARIADB_RPL_ROW *row = mariadb_rpl_extract_rows(rpl, map, e);
      if (!row) {
        printf("%s: %u %s\n", table, mariadb_rpl_errno(rpl), mariadb_rpl_error(rpl));
        exit(1);
      }
      for (; row; row = row->next, rows++) {
        MYSQL_ROW want = mysql_fetch_row(res);
        unsigned long *sizes = mysql_fetch_lengths(res);
        CHECK(want && row->column_count == count);
        for (unsigned int i = 0; i < count; i++) {
          MARIADB_RPL_VALUE *v = &row->columns[i];
          if (v->is_null || !want[i]) {
            CHECK(v->is_null && !want[i]);
            continue;
          }
          types[i] = v->field_type;
          size_t size = value_text(v, got, sizeof got);
          if (size != sizes[i] || memcmp(got, want[i], size)) {
            printf("%s, row %d, column %d of type %d: %.*s instead of %.*s\n", table,
                   rows, i, v->field_type, (int)(size < 200 ? size : 200), got,
                   (int)(sizes[i] < 200 ? sizes[i] : 200), want[i]);
            exit(1);
          }
          values++;
        }
      }
    }
    mariadb_free_rpl_event(e);
  }
  CHECK(!mariadb_rpl_errno(rpl));
  CHECK(!mysql_fetch_row(res) && rows);
  mysql_free_result(res);
  printf("%s: %d rows, %d values of the types", table, rows, values);
  for (unsigned int i = 0; i < count; i++) {
    printf(" %d", types[i]);
  }
  printf("\n");
  mariadb_free_rpl_event(map);
  mariadb_rpl_close(rpl);
  mysql_close(reader);
}

static void kinds(unsigned int unpack) {
  compare(
      "whole",
      "a TINYINT, b TINYINT UNSIGNED, c SMALLINT, d SMALLINT UNSIGNED, e MEDIUMINT, "
      "f MEDIUMINT UNSIGNED, g INT, h INT UNSIGNED, i BIGINT, j BIGINT UNSIGNED, k "
      "YEAR",
      "*",
      "(-128, 0, -32768, 0, -8388608, 0, -2147483648, 0, -9223372036854775808, 0, "
      "1901),"
      "(-1, 200, -1, 40000, -1, 16000000, -1, 4000000000, -1, 18446744073709551615, "
      "2155),"
      "(0, 127, NULL, 32767, 0, 1, NULL, 1, 0, 9223372036854775807, 2026),"
      "(127, 255, 32767, 65535, 8388607, 16777215, 2147483647, 4294967295, "
      "9223372036854775807, NULL, NULL)",
      unpack);
  compare("real_numbers",
          "a INT, b FLOAT, c DOUBLE, d FLOAT UNSIGNED, e BIT(1), f BIT(20), g BIT(64)",
          "a, CAST(b AS DECIMAL(20, 3)), CAST(c AS "
          "DECIMAL(30, 6)), "
          "CAST(d AS DECIMAL(20, 3)), e, f, g",
          "(1, 1.5, -2.25, 0.125, b'1', b'10000000000000000001', b'1'),"
          "(2, -1024, 1234567.890625, 4, b'0', b'0', 0xffffffffffffffff), (3, NULL, "
          "NULL, NULL, NULL, NULL, NULL)",
          unpack);
  compare(
      "decimals",
      "a INT, b DECIMAL(5, 5), c DECIMAL(10, 1), d DECIMAL(20, 0), e DECIMAL(65, 30), "
      "f DECIMAL(18, 9), g DECIMAL(3, 2) UNSIGNED, h DECIMAL(38, 20), i DECIMAL(1, 0)",
      "*",
      "(1, 0.12345, -0.1, 0, 0, 0, 0, 0, 0),"
      "(2, -0.00001, 999999999.9, 99999999999999999999, "
      "-99999999999999999999999999999999999.999999999999999999999999999999, "
      "-123456789.987654321, 9.99, -0.00000000000000000001, -9),"
      "(3, 0.1, 1000000000 / 10, -1000000000, 1000000000.000000001, 1.000000001, 0.05, "
      "100000000000000000, 9),"
      "(4, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL)",
      unpack);
  compare(
      "times",
      "a INT, b DATE, c TIME, d TIME(1), e TIME(3), f TIME(6), g DATETIME, h "
      "DATETIME(2), "
      "i DATETIME(5), j TIMESTAMP NULL, k TIMESTAMP(4) NULL, l TIMESTAMP(6) NULL",
      "a, b, CAST(c AS TIME(6)), CAST(d AS TIME(6)), CAST(e AS TIME(6)), f, CAST(g AS "
      "DATETIME(6)), "
      "CAST(h AS DATETIME(6)), CAST(i AS DATETIME(6)), CAST(UNIX_TIMESTAMP(j) AS "
      "DECIMAL(20, 6)), "
      "CAST(UNIX_TIMESTAMP(k) AS DECIMAL(20, 6)), CAST(UNIX_TIMESTAMP(l) AS "
      "DECIMAL(20, 6))",
      "(1, '1000-01-01', '-838:59:59', '-00:00:00.1', '-00:00:01.001', "
      "'-123:04:05.000006', "
      "'9999-12-31 23:59:59', '1000-01-01 00:00:00.01', '2026-12-31 23:59:59.99999', "
      "'2026-12-31 20:00:00', '2001-02-03 04:05:06.7891', '2037-01-01 "
      "00:00:00.999999'),"
      "(2, '2026-12-31', '838:59:59', '00:00:00.9', '12:00:00.120', '00:00:00', "
      "'2024-02-29 12:30:01', '2026-06-07 08:09:10', '2026-06-07 08:09:10.00001', "
      "'1971-01-01 00:00:00', '1971-01-01 00:00:00', '1971-01-01 00:00:00.000001'),"
      "(3, NULL, '-00:00:01', '-12:34:56.7', '-00:00:00.999', '-00:00:00.000001', "
      "NULL, NULL, "
      "NULL, NULL, NULL, NULL)",
      unpack);
  compare(
      "texts",
      "a INT, b VARCHAR(255) CHARACTER SET latin1, c VARCHAR(600), d CHAR(3), e "
      "CHAR(200) CHARACTER SET utf8mb4, "
      "f BINARY(4), g VARBINARY(300), h TINYBLOB, i BLOB, j MEDIUMTEXT, k LONGBLOB, "
      "l ENUM('red', 'blue'), m SET('p', 'q', 'r', 's', 't', 'u', 'v', 'w', 'x')",
      "a, b, c, d, e, TRIM(TRAILING '\\0' FROM f), g, h, i, j, k, l + 0, m + 0",
      "(1, 'hi', REPEAT('long ', 100), 'abc', REPEAT('x', 200), 'ab\\0c', REPEAT('v', "
      "300), 'tiny', "
      "REPEAT('b', 1000), REPEAT('m', 66000), x'00ff00', 'blue', 'p,x'),"
      "(2, '', '', '', '', '', '', '', '', '', '', 'red', ''),"
      "(3, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL, NULL)",
      unpack);
}

/* Columns that only MariaDB has. */
static void own_kinds(void) {
  compare("own_types", "a INT, b INET4, c INET6, d UUID, e VECTOR(2) NOT NULL, f POINT",
          "a, TRIM(TRAILING '\\0' FROM CAST(b AS BINARY(4))), "
          "TRIM(TRAILING '\\0' FROM CAST(c AS BINARY(16))), "
          "TRIM(TRAILING '\\0' FROM CAST(d AS BINARY(16))), e, f",
          "(1, '10.20.30.40', '2001:db8::ff', '01020304-0506-1708-890a-0b0c0d0e0f10', "
          "VEC_FromText('[1, -2]'), POINT(1, 2)),"
          "(2, '10.0.0.0', '2001::', '01020304-0506-1708-890a-0b0c0d0e0000', "
          "x'0000000000000000', NULL),(3, NULL, NULL, NULL, x'0000000000000000', NULL)",
          1);
  compare("packed",
          "a INT, b VARCHAR(500) COMPRESSED, c BLOB COMPRESSED, d TEXT COMPRESSED, e "
          "TINYBLOB COMPRESSED, "
          "f LONGTEXT COMPRESSED",
          "*",
          "(1, 'hi', 'xy', '', 'z', ''), (2, NULL, REPEAT('q', 200), REPEAT('ab', "
          "20000), REPEAT('t', 200), "
          "REPEAT('0123456789', 6600)), (3, REPEAT('w', 500), '', NULL, NULL, NULL)",
          1);
}

/* Events in wrong places fail, each with its reason. */
static void wrong_events(MARIADB_RPL *rpl, MARIADB_RPL_EVENT *map,
                         MARIADB_RPL_EVENT *e) {
  CHECK(!mariadb_rpl_extract_rows(rpl, NULL, e));
  CHECK(!mariadb_rpl_extract_rows(rpl, e, map));
  CHECK(!mariadb_rpl_extract_rows(rpl, map, map) && mariadb_rpl_errno(rpl) == 5021);
  CHECK(strstr(mariadb_rpl_error(rpl), "): Event with wrong event type passed."));
  map->event.table_map.table_id ^= 1;
  CHECK(!mariadb_rpl_extract_rows(rpl, map, e) && mariadb_rpl_errno(rpl) == 5021);
  CHECK(strstr(mariadb_rpl_error(rpl), "): table_id in table_map event differs."));
  map->event.table_map.table_id ^= 1;
  size_t size = e->event.rows.row_data_size;
  for (size_t cut = 1; cut < 4; cut++) {
    e->event.rows.row_data_size = size - cut;
    CHECK(!mariadb_rpl_extract_rows(rpl, map, e) && mariadb_rpl_errno(rpl) == 5021);
  }
  e->event.rows.row_data_size = size;
}

/* Print the rows of every event, to see which columns an event has. */
static void print_rows(unsigned int unpack) {
  MARIADB_RPL *rpl = follow(unpack);
  MARIADB_RPL_EVENT *e, *map = NULL;
  char text[200];
  while ((e = mariadb_rpl_fetch(rpl, NULL))) {
    if (e->event_type == TABLE_MAP_EVENT) {
      CHECK(!mariadb_rpl_extract_rows(rpl, map, e));
      mariadb_free_rpl_event(map);
      map = e;
      continue;
    }
    if (zm_has_rows(e->event_type)) {
      wrong_events(rpl, map, e);
      MARIADB_RPL_ROW *row = mariadb_rpl_extract_rows(rpl, map, e);
      printf("event %d\n", e->event.rows.type);
      for (; row; row = row->next) {
        printf(" ");
        for (uint32_t i = 0; i < row->column_count; i++) {
          MARIADB_RPL_VALUE *v = &row->columns[i];
          size_t size = v->is_null ? 0 : value_text(v, text, sizeof text);
          printf(" %.*s", v->is_null ? 4 : (int)size, v->is_null ? "NULL" : text);
        }
        printf("\n");
      }
    } else if (e->event_type == QUERY_COMPRESSED_EVENT) {
      printf("packed statement: %.*s\n", (int)e->event.query.statement.length,
             unpack ? e->event.query.statement.str : "");
    }
    mariadb_free_rpl_event(e);
  }
  CHECK(!mariadb_rpl_errno(rpl));
  mariadb_free_rpl_event(map);
  mariadb_rpl_close(rpl);
  mysql_close(reader);
}

static void changes(void) {
  begin();
  query("DROP TABLE IF EXISTS changed");
  query("CREATE TABLE changed (id INT PRIMARY KEY, n INT, t VARCHAR(20), d DECIMAL(5, "
        "2))");
  query("INSERT INTO changed VALUES (1, 10, 'one', 1.5), (2, NULL, 'two', -0.25)");
  query("UPDATE changed SET n = n + 1, t = 'new' WHERE id = 1");
  query("UPDATE changed SET d = id");
  query("DELETE FROM changed WHERE id = 2");
  query("SET SESSION binlog_row_image = 'MINIMAL'");
  query("UPDATE changed SET t = 'less' WHERE id = 1");
  query("INSERT INTO changed (id, t) VALUES (3, NULL)");
  query("DELETE FROM changed WHERE id = 3");
  query("SET SESSION binlog_row_image = 'FULL'");
  print_rows(1);
}

static long semi_status(const char *role, const char *name) {
  char text[100];
  snprintf(text, sizeof text, "SHOW GLOBAL STATUS LIKE 'Rpl_semi_sync_%s_%s'", role,
           name);
  query(text);
  MYSQL_RES *res = mysql_store_result(m);
  MYSQL_ROW row = mysql_fetch_row(res);
  long value = row ? atol(row[1]) : -1;
  mysql_free_result(res);
  return value;
}

/* The server answers a writer only after the reader has the transaction. */
static void semi_sync(void) {
  unsigned int on = 0;
  int failed = 1, events = 0, wait = 0;
  bool mariadb = mariadb_connection(m);
  const char *role = mariadb ? "master" : "source";
  query("DROP TABLE IF EXISTS awaited");
  query("CREATE TABLE awaited (a INT)");
  if (!mariadb && semi_status(role, "clients") < 0) {
    query("INSTALL PLUGIN rpl_semi_sync_source SONAME 'semisync_source.so'");
  }
  query(mariadb ? "SET GLOBAL rpl_semi_sync_master_timeout = 60000"
                : "SET GLOBAL rpl_semi_sync_source_timeout = 60000");
  query(mariadb ? "SET GLOBAL rpl_semi_sync_master_enabled = ON"
                : "SET GLOBAL rpl_semi_sync_source_enabled = ON");
  long before = semi_status(role, "yes_tx");
  begin();
  reader = test_connection(0);
  MARIADB_RPL *rpl = mariadb_rpl_init(reader);
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_SERVER_ID, 78));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_FILENAME, file, strlen(file)));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_START, 4ul));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_SEMI_SYNC, 1));
  CHECK(!mariadb_rpl_get_optionsv(rpl, MARIADB_RPL_SEMI_SYNC, &on) && on == 1);
  CHECK(!mariadb_rpl_open(rpl));
  MARIADB_RPL_EVENT *e = NULL;
  do {
    e = mariadb_rpl_fetch(rpl, e);
    CHECK(e);
  } while (e->event_type != GTID_LIST_EVENT &&
           e->event_type != PREVIOUS_GTIDS_LOG_EVENT);
  CHECK(semi_status(role, "clients") == 1);
  for (int i = 0; i < 3; i++) {
    wait = mysql_query_start(&failed, m, "INSERT INTO awaited VALUES (1), (2)");
    CHECK(wait);
    do {
      e = mariadb_rpl_fetch(rpl, e);
      CHECK(e);
      events++;
    } while (e->event_type != XID_EVENT);
    while (wait) {
      wait = mysql_query_cont(&failed, m, zx_mysql_wait(m, wait));
    }
    CHECK(!failed && mysql_affected_rows(m) == 2);
  }
  printf("semi-synchronous: %ld transactions confirmed, %ld not, %ld readers\n",
         semi_status(role, "yes_tx") - before, semi_status(role, "no_tx"),
         semi_status(role, "clients"));
  CHECK(events >= 12);
  mariadb_free_rpl_event(e);
  mariadb_rpl_close(rpl);
  mysql_close(reader);
  query(mariadb ? "SET GLOBAL rpl_semi_sync_master_enabled = OFF"
                : "SET GLOBAL rpl_semi_sync_source_enabled = OFF");
}

int main(void) {
  CHECK(!mysql_library_init(0, NULL, NULL));
  m = test_connection(0);
  query("SET time_zone = '+00:00'");
  query("SET SESSION binlog_format = 'ROW'");
  query("SET GLOBAL binlog_row_metadata = 'FULL'");
  kinds(0);
  changes();
  if (mariadb_connection(m)) {
    own_kinds();
    query("SET GLOBAL log_bin_compress = ON, GLOBAL log_bin_compress_min_len = 10");
    mysql_close(m);
    m = test_connection(0);
    query("SET time_zone = '+00:00'");
    query("SET SESSION binlog_format = 'ROW'");
    kinds(1);
    changes();
    print_rows(0);
    query("SET GLOBAL log_bin_compress = OFF");
  }
  semi_sync();
  mysql_close(m);
  mysql_library_end();
  return 0;
}
