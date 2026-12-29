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
#ifdef REFERENCE
  mysql_close(client);
#endif
  return 0;
}
