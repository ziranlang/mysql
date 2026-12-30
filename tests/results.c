/* A result that the program fills itself, and the functions that walk through results.
 */
#include "show.h"

static void fields(void) {
  char name[] = "payload", value[] = "a\0b";
  MYSQL_FIELD columns[3] = {{.name = name,
                             .name_length = 7,
                             .def = value,
                             .def_length = 3,
                             .type = MYSQL_TYPE_BLOB},
                            {.name = name, .name_length = 3},
                            {.name = name}};
  MYSQL_RES *res = zx_mysql_buffer_create(3, columns);
  CHECK(res);
  name[0] = value[0] = 'X';
  CHECK(mysql_num_fields(res) == 3);
  CHECK(mysql_result_metadata(res) == RESULTSET_METADATA_FULL);
  MYSQL_FIELD *f = mysql_fetch_fields(res);
  CHECK(!strcmp(f[0].name, "payload") && !memcmp(f[0].def, "a\0b", 4));
  CHECK(!strcmp(f[1].name, "pay") && !f[2].name[0]);
  CHECK(mysql_fetch_field_direct(res, 2) == f + 2 && !mysql_fetch_field_direct(res, 3));
  CHECK(mysql_field_tell(res) == 0 && mysql_fetch_field(res) == f);
  CHECK(mysql_field_seek(res, 2) == 1 && mysql_fetch_field(res) == f + 2);
  CHECK(!mysql_fetch_field(res) && mysql_field_seek(res, 1) == 3);
  CHECK(mysql_fetch_field(res) == f + 1);
  mysql_free_result(res);

  res = zx_mysql_buffer_create(3, NULL);
  CHECK(res && !mysql_fetch_fields(res) && !mysql_fetch_field(res));
  CHECK(!mysql_fetch_field_direct(res, 1));
  CHECK(mysql_result_metadata(res) == RESULTSET_METADATA_NONE);
  CHECK(mysql_free_result_nonblocking(res) == NET_ASYNC_COMPLETE);
  columns[1].name = NULL;
  CHECK(!zx_mysql_buffer_create(3, columns) && !zx_mysql_buffer_create(0, NULL));
  mysql_free_result(NULL);
  CHECK(mysql_free_result_nonblocking(NULL) == NET_ASYNC_COMPLETE);
}

static void rows(void) {
  const char *values[] = {"a\0b", NULL, ""};
  unsigned long sizes[] = {3, 0, 0};
  MYSQL_RES *res = zx_mysql_buffer_create(3, NULL);
  MYSQL_ROW row;
  CHECK(res && !mysql_num_rows(res) && mysql_eof(res) && !mysql_fetch_lengths(res));
  CHECK(mysql_fetch_row_nonblocking(res, &row) == NET_ASYNC_COMPLETE && !row);
  CHECK(!zx_mysql_buffer_append(res, values, sizes));
  MYSQL_ROW_OFFSET start = mysql_row_tell(res);
  CHECK(start && mysql_num_rows(res) == 1);
  sizes[0] = ~0UL;
  CHECK(zx_mysql_buffer_append(res, values, sizes) == 1);
  CHECK(mysql_num_rows(res) == 1 && mysql_row_tell(res) == start);
  values[0] = "second";
  values[2] = NULL;
  sizes[0] = 6;
  CHECK(!zx_mysql_buffer_append(res, values, sizes) && mysql_num_rows(res) == 2);

  row = mysql_fetch_row(res);
  CHECK(row && !memcmp(row[0], "a\0b", 4) && !row[1] && row[2] && !row[2][0]);
  unsigned long *lengths = mysql_fetch_lengths(res);
  CHECK(lengths[0] == 3 && !lengths[1] && !lengths[2]);
  CHECK(mysql_fetch_row_nonblocking(res, &row) == NET_ASYNC_COMPLETE);
  CHECK(row && !strcmp(row[0], "second") && !row[1] && !row[2]);
  CHECK(mysql_fetch_lengths(res)[0] == 6);
  CHECK(!mysql_fetch_row(res) && !mysql_fetch_lengths(res) && !mysql_row_tell(res));

  /* A row at the end of the result comes next. */
  values[0] = "third";
  sizes[0] = 5;
  CHECK(!zx_mysql_buffer_append(res, values, sizes));
  row = mysql_fetch_row(res);
  CHECK(row && !strcmp(row[0], "third") && !mysql_fetch_row(res));
  CHECK(!mysql_row_seek(res, start) && !mysql_fetch_lengths(res));
  CHECK(mysql_fetch_row(res)[0][2] == 'b' && mysql_row_seek(res, start) != start);
  mysql_data_seek(res, 1);
  CHECK(!strcmp(mysql_fetch_row(res)[0], "second"));
  mysql_data_seek(res, (uint64_t)1 << 32);
  CHECK(!mysql_row_tell(res) && !mysql_fetch_row(res));
  mysql_free_result(res);
  CHECK(zx_mysql_buffer_append(NULL, values, sizes));
}

static void many(void) {
  char text[600];
  const char *values[] = {text};
  unsigned long total = 0;
  MYSQL_RES *res = zx_mysql_buffer_create(1, NULL);
  memset(text, 'x', sizeof text);
  for (unsigned long i = 0; i < 2000; i++) {
    unsigned long size = i % sizeof text;
    CHECK(!zx_mysql_buffer_append(res, values, &size));
  }
  for (MYSQL_ROW row; (row = mysql_fetch_row(res));) {
    CHECK(strlen(row[0]) == mysql_fetch_lengths(res)[0]);
    total += mysql_fetch_lengths(res)[0];
  }
  printf("%lu bytes in %lu rows\n", total, (unsigned long)mysql_num_rows(res));
  mysql_free_result(res);
}

int main(void) {
  fields();
  rows();
  many();
  printf("done\n");
  return 0;
}
