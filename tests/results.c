#include <mysql.h>
#include <string.h>

int main(void) {
  MYSQL_RES res = {0};
  MYSQL_FIELD fields[3] = {0};
  MYSQL_DATA data = {0};
  MYSQL_ROWS first = {0}, second = {0};
  unsigned long lengths[3] = {9, 9, 9};
  char packed[] = "a\0b\0";
  char other[] = "42";
  char *a[] = {packed, NULL, packed + 4, packed + sizeof packed};
  char *b[] = {NULL, other, NULL, other + sizeof other};
#ifdef REFERENCE
  if (mysql_get_client_version() != 80404) return 1;
  MYSQL *client = mysql_init(NULL);
  if (!client) return 2;
  res.methods = client->methods;
#endif
  res.data = &data;
  res.lengths = lengths;
  if (mysql_num_rows(&res) || mysql_num_fields(&res) || mysql_eof(&res) ||
      mysql_fetch_row(&res) || mysql_fetch_lengths(&res)) return 3;
  res.field_count = 3;
  if (mysql_result_metadata(&res) != RESULTSET_METADATA_NONE ||
      mysql_fetch_fields(&res) || mysql_fetch_field_direct(&res, 1) ||
      mysql_fetch_field(&res) || mysql_field_tell(&res)) return 4;
  fields[0].name = "payload";
  fields[0].type = MYSQL_TYPE_BLOB;
  res.fields = fields;
  res.metadata = RESULTSET_METADATA_FULL;
  if (mysql_num_fields(&res) != 3 || mysql_fetch_fields(&res) != fields ||
      mysql_result_metadata(&res) != RESULTSET_METADATA_FULL ||
      mysql_fetch_field_direct(&res, 3) || mysql_fetch_field_direct(&res, 2) != fields + 2 ||
      mysql_field_tell(&res)) return 5;
  MYSQL_FIELD *field = mysql_fetch_field(&res);
  if (field != fields || field->type != 252 || strcmp(field->name, "payload") ||
      mysql_field_seek(&res, 2) != 1 || mysql_fetch_field(&res) != fields + 2 ||
      mysql_fetch_field(&res) || mysql_field_seek(&res, 17) != 3 ||
      mysql_fetch_field(&res) || mysql_field_seek(&res, 1) != 17) return 6;

  first.data = a;
  first.next = &second;
  second.data = b;
  data.data = &first;
  data.rows = 2;
  data.fields = 3;
  res.row_count = 2;
  res.eof = true;
  mysql_data_seek(&res, 0);
  MYSQL_ROW_OFFSET saved = mysql_row_tell(&res);
  if (mysql_num_rows(&res) != 2 || !mysql_eof(&res) || saved != &first ||
      mysql_fetch_row(&res) != a || mysql_row_tell(&res) != &second ||
      mysql_fetch_lengths(&res) != lengths || lengths[0] != 3 || lengths[1] || lengths[2]) return 7;
  if (mysql_row_seek(&res, saved) != &second || mysql_fetch_lengths(&res) ||
      mysql_fetch_row(&res) != a || mysql_fetch_row(&res) != b || mysql_row_tell(&res) ||
      mysql_fetch_lengths(&res) != lengths || lengths[0] || lengths[1] != 2 || lengths[2]) return 8;
  if (mysql_fetch_row(&res) || mysql_fetch_lengths(&res) || mysql_fetch_row(&res) ||
      mysql_row_seek(&res, saved) || mysql_fetch_row(&res) != a) return 9;
  mysql_data_seek(&res, 1);
  if (mysql_fetch_lengths(&res) || mysql_fetch_row(&res) != b ||
      mysql_field_tell(&res) != 1 || mysql_fetch_field(&res) != fields + 1 ||
      !mysql_fetch_lengths(&res)) return 10;
  mysql_data_seek(&res, (uint64_t)1 << 32);
  if (mysql_row_tell(&res) || mysql_fetch_lengths(&res) || mysql_fetch_row(&res)) return 11;
  MYSQL_ROW row = a;
  if (mysql_fetch_row_nonblocking(&res, &row) != NET_ASYNC_COMPLETE || row) return 12;
  mysql_data_seek(&res, 0);
  if (mysql_fetch_row_nonblocking(&res, &row) != NET_ASYNC_COMPLETE || row != a ||
      mysql_row_tell(&res) != &second || mysql_fetch_lengths(&res)[0] != 3 ||
      mysql_fetch_row(&res) != b) return 13;
  if (mysql_fetch_row_nonblocking(&res, &row) != NET_ASYNC_COMPLETE || row ||
      mysql_fetch_lengths(&res) != lengths || lengths[1] != 2 ||
      mysql_fetch_row(&res) || mysql_fetch_lengths(&res)) return 14;
  mysql_free_result(NULL);
  if (mysql_free_result_nonblocking(NULL) != NET_ASYNC_COMPLETE) return 15;
#ifdef REFERENCE
  mysql_close(client);
#else
  char label[] = "payload";
  fields[0].name = label;
  fields[0].name_length = 7;
  fields[0].def = packed;
  fields[0].def_length = 3;
  MYSQL_RES *owned = zx_mysql_buffer_create(3, fields);
  if (!owned || mysql_num_rows(owned) || mysql_num_fields(owned) != 3 ||
      mysql_result_metadata(owned) != RESULTSET_METADATA_FULL ||
      mysql_fetch_row_nonblocking(owned, &row) != NET_ASYNC_COMPLETE || row) return 16;
  const char *values[] = {packed, NULL, ""};
  unsigned long sizes[] = {3, 0, 0};
  if (zx_mysql_buffer_append(owned, values, sizes)) return 17;
  MYSQL_ROW_OFFSET start = mysql_row_tell(owned);
  sizes[0] = ~0UL;
  if (!zx_mysql_buffer_append(owned, values, sizes) ||
      mysql_num_rows(owned) != 1 || mysql_row_tell(owned) != start) return 27;
  sizes[0] = 3;
  label[0] = 'X';
  packed[0] = 'X';
  field = mysql_fetch_field(owned);
  if (!field || strcmp(field->name, "payload") || memcmp(field->def, "a\0b", 4) ||
      field->type != MYSQL_TYPE_BLOB) return 18;
  values[0] = NULL;
  values[2] = NULL;
  if (zx_mysql_buffer_append(owned, values, sizes) || mysql_num_rows(owned) != 2 ||
      mysql_row_tell(owned) != start) return 19;
  if (mysql_fetch_row_nonblocking(owned, &row) != NET_ASYNC_COMPLETE || !row ||
      memcmp(row[0], "a\0b", 4) || row[1] || !row[2] || row[2][0] ||
      mysql_fetch_lengths(owned)[0] != 3) return 20;
  row = mysql_fetch_row(owned);
  if (!row || row[0] || row[1] || row[2] || mysql_fetch_lengths(owned)[0]) return 21;
  if (mysql_row_seek(owned, start) || !mysql_fetch_row(owned)) return 22;
  mysql_free_result(owned);
  owned = zx_mysql_buffer_create(3, NULL);
  if (!owned || mysql_fetch_fields(owned) ||
      mysql_result_metadata(owned) != RESULTSET_METADATA_NONE ||
      zx_mysql_buffer_append(owned, values, sizes) ||
      mysql_free_result_nonblocking(owned) != NET_ASYNC_COMPLETE) return 23;
  fields[0].name = NULL;
  if (zx_mysql_buffer_create(3, fields) || zx_mysql_buffer_create(0, NULL) ||
      !zx_mysql_buffer_append(&res, values, sizes)) return 24;
  mysql_free_result(&res);
  if (mysql_free_result_nonblocking(&res) != NET_ASYNC_COMPLETE ||
      mysql_fetch_fields(&res) != fields) return 25;
  owned = zx_mysql_buffer_create(1, NULL);
  if (!owned) return 26;
  mysql_free_result(owned);
#endif
  return 0;
}
