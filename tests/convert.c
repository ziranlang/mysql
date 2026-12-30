/* Every kind of column in every kind of buffer. */
#include "show.h"

static const struct {
  const char *name;
  enum enum_field_types type;
  bool is_unsigned;
  unsigned long size;
} kinds[] = {{"tiny", MYSQL_TYPE_TINY, false, 1},
             {"unsigned tiny", MYSQL_TYPE_TINY, true, 1},
             {"short", MYSQL_TYPE_SHORT, false, 2},
             {"unsigned short", MYSQL_TYPE_SHORT, true, 2},
             {"long", MYSQL_TYPE_LONG, false, 4},
             {"unsigned long", MYSQL_TYPE_LONG, true, 4},
             {"longlong", MYSQL_TYPE_LONGLONG, false, 8},
             {"unsigned longlong", MYSQL_TYPE_LONGLONG, true, 8},
             {"float", MYSQL_TYPE_FLOAT, false, 4},
             {"double", MYSQL_TYPE_DOUBLE, false, 8},
             {"short text", MYSQL_TYPE_STRING, false, 6},
             {"text", MYSQL_TYPE_STRING, false, 48},
             {"date", MYSQL_TYPE_DATE, false, 0},
             {"time", MYSQL_TYPE_TIME, false, 0},
             {"moment", MYSQL_TYPE_DATETIME, false, 0}};

enum { KINDS = sizeof kinds / sizeof *kinds };

static void show_value(int kind, const void *buffer, unsigned long length) {
  unsigned long size = kinds[kind].size;
  if (kinds[kind].type == MYSQL_TYPE_STRING) {
    printf("%lu \"", length);
    for (unsigned long i = 0; i < length && i < size; i++) {
      unsigned char c = ((const unsigned char *)buffer)[i];
      printf(c < ' ' || c > '~' ? "<%02x>" : "%c", c);
    }
    printf("\"");
  } else if (size) {
    printf("%lu ", length);
    for (unsigned long i = size; i-- > 0;) {
      printf("%02x", ((const unsigned char *)buffer)[i]);
    }
  } else {
    const MYSQL_TIME *t = buffer;
    printf("%s%u-%u-%u %u:%u:%u.%lu type %d", t->neg ? "-" : "", t->year, t->month,
           t->day, t->hour, t->minute, t->second, t->second_part, t->time_type);
  }
}

static void read_as(MYSQL_STMT *stmt, int kind) {
  union {
    MYSQL_TIME time;
    long long number;
    char text[48];
  } values[32];

  unsigned long lengths[32];
  bool nulls[32], errors[32];
  MYSQL_BIND out[32];
  unsigned int count = mysql_stmt_field_count(stmt);
  int status, row = 0;
  CHECK(count <= 32);
  memset(out, 0, sizeof out);
  for (unsigned int i = 0; i < count; i++) {
    out[i].buffer_type = kinds[kind].type;
    out[i].is_unsigned = kinds[kind].is_unsigned;
    out[i].buffer = &values[i];
    out[i].buffer_length = kinds[kind].size;
    out[i].length = &lengths[i];
    out[i].is_null = &nulls[i];
    out[i].error = &errors[i];
  }
  CHECK(!mysql_stmt_execute(stmt));
  CHECK(!mysql_stmt_bind_result(stmt, out));
  while ((status = mysql_stmt_fetch(stmt)) == 0 || status == MYSQL_DATA_TRUNCATED) {
    printf("%s, row %d: %d\n", kinds[kind].name, ++row, status);
    for (unsigned int i = 0; i < count; i++) {
      printf("  %u ", i);
      if (nulls[i]) {
        printf("null");
      } else {
        show_value(kind, &values[i], lengths[i]);
      }
      printf(errors[i] ? " cut\n" : "\n");
    }
  }
  CHECK(status == MYSQL_NO_DATA);
}

int main(void) {
  MYSQL *m = test_connection(0);
  CHECK(!mysql_query(m, "SET sql_mode = ''"));
  CHECK(!mysql_query(
      m,
      "CREATE TEMPORARY TABLE kinds (a TINYINT, b TINYINT(5) UNSIGNED ZEROFILL, "
      "c MEDIUMINT, d BIGINT, e BIGINT UNSIGNED, f FLOAT, g DOUBLE, h DECIMAL(12,3), "
      "i VARCHAR(40), j DATE, k DATETIME(3), l TIME(2), m YEAR, n BIT(12), o BLOB, "
      "p DATETIME, q TIME)"));
  CHECK(!mysql_query(
      m, "INSERT INTO kinds VALUES "
         "(-7, 7, -70000, -9223372036854775808, 18446744073709551615, 0.1, 0.1, 12.5, "
         "'12', '2026-12-29', '2026-12-29 01:02:03.456', '-30:01:02.5', 2026, 258, "
         "'\\0x', '2026-12-29 01:02:03', '01:02:03'), "
         "(127, 255, 8388607, 4294967296, 9223372036854775807, 1.5e10, 1e100, -0.001, "
         "'-12.75abc', '1969-02-03', '1969-02-03', '00:00:00', 1901, 0, '', "
         "'0000-00-00', '838:59:59'), "
         "(0, 0, 0, 0, 0, 3.4e38, -123456789012345678, 100, '2026-12-29 10:11:12.5', "
         "'0000-00-00', '0000-00-00', '10:11:12.99', 0, 1, '300', '2026-12-29', "
         "'-00:00:01'), "
         "(1, 1, 1, 1, 1, -2, 1e15, 99999999.999, ' 42 ', '2026-01-01', "
         "'2026-01-01 00:00:00.001', '24:00:00', 2155, 4095, '10:11:12', "
         "'9999-12-31 23:59:59', '00:00:01'), "
         "(1, 1, 1, 20261229, 20261229101112, 1.17549435e-38, 5e-324, 0, 'text', NULL, "
         "NULL, NULL, NULL, NULL, NULL, NULL, NULL), "
         "(1, 1, 1, 1231, 991231, 16777216, 1e14, 1, '99999999999999999999', "
         "'2026-12-29', '2026-12-29', '01:00:00', 2000, 2, '1e3', '2026-12-29', "
         "'01:00:00'), "
         "(1, 1, 1, -1, 101, 0.000012345, 0.00001, 1, '2026-13-45', NULL, NULL, NULL, "
         "NULL, NULL, '20261229', NULL, NULL), "
         "(1, 1, 1, 9007199254740993, 1000000, 123456.7, 123456789.125, 1, "
         "'10:11', NULL, NULL, NULL, NULL, NULL, '-838:59:59', NULL, NULL)"));
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  const char sql[] = "SELECT * FROM kinds";
  bool yes = true;
  CHECK(!mysql_stmt_attr_set(stmt, STMT_ATTR_UPDATE_MAX_LENGTH, &yes));
  CHECK(!mysql_stmt_prepare(stmt, sql, sizeof sql - 1));
  for (int kind = 0; kind < KINDS; kind++) {
    read_as(stmt, kind);
  }
  CHECK(!mysql_stmt_execute(stmt) && !mysql_stmt_store_result(stmt));
  MYSQL_RES *meta = mysql_stmt_result_metadata(stmt);
  show_fields(meta);
  mysql_free_result(meta);
  CHECK(!mysql_stmt_close(stmt));
  mysql_close(m);
  printf("done\n");
  return 0;
}
