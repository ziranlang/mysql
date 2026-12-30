/* A server has to read every escaped text back as it was, whatever its bytes are. */
#include "show.h"

enum { BATCH = 128 };

static const char *const names[] = {
    "utf8mb4", "utf8mb3", "latin1", "ascii", "binary", "gbk",     "gb18030", "gb2312",
    "big5",    "sjis",    "cp932",  "euckr", "ujis",   "eucjpms", "cp1251",  "tis620"};

/* Three bytes for each number, where the last one is a quote or a backslash. */
static size_t sample(unsigned number, char *text) {
  text[0] = (char)(number >> 9);
  text[1] = (char)(number >> 1);
  text[2] = number & 1 ? '\'' : '\\';
  return 3;
}

static int differences(MYSQL *m, unsigned first, char quote) {
  static char sql[BATCH * 40];
  char text[3], want[7];
  int used = sprintf(sql, "SELECT "), wrong = 0;
  for (unsigned i = 0; i < BATCH; i++) {
    size_t size = sample(first + i, text);
    used += sprintf(sql + used, "%sHEX(_binary%c", i ? "," : "", quote);
    unsigned long added =
        mysql_real_escape_string_quote(m, sql + used, text, (unsigned long)size, quote);
    CHECK(added <= 2 * size);
    used += (int)added;
    used += sprintf(sql + used, "%c)", quote);
  }
  if (mysql_real_query(m, sql, (unsigned long)used)) {
    printf("  %06x: %u %.60s\n", first, mysql_errno(m), mysql_error(m));
    return 1;
  }
  MYSQL_RES *res = mysql_store_result(m);
  MYSQL_ROW row = mysql_fetch_row(res);
  CHECK(row && mysql_num_fields(res) == BATCH);
  for (unsigned i = 0; i < BATCH; i++) {
    mysql_hex_string(want, text, (unsigned long)sample(first + i, text));
    if (strcmp(want, row[i])) {
      wrong++;
    }
  }
  mysql_free_result(res);
  return wrong;
}

int main(int argc, char **argv) {
  MYSQL *m = test_connection(0);
  /* An odd step still tries every first byte, with other second bytes each time. */
  unsigned step = argc > 1 ? (unsigned)atoi(argv[1]) : 5;
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    int wrong = 0;
    if (mysql_set_character_set(m, names[i])) {
      /* MariaDB does not have all of them. */
      CHECK(mysql_errno(m) == 1115);
      continue;
    }
    for (int mode = 0; mode < 2; mode++) {
      CHECK(!mysql_query(m, mode ? "SET sql_mode = 'NO_BACKSLASH_ESCAPES'"
                                 : "SET sql_mode = ''"));
      for (unsigned first = 0; first < 1u << 17; first += BATCH * step) {
        wrong += differences(m, first, '\'') + differences(m, first, '"');
      }
    }
    printf("%s: %d wrong\n", names[i], wrong);
  }
  mysql_close(m);
  printf("done\n");
  return 0;
}
