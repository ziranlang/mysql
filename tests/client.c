#include <mysql.h>
#include <string.h>

int main(void) {
  char out[32];
  const char input[] = "\0\n\r\032\"'\\\377";
  if (mysql_hex_string(out, input, 8) != 16 || strcmp(out, "000A0D1A22275CFF")) {
    return 1;
  }
  if (mysql_escape_string(out, input, 8) != 15 ||
      strcmp(out, "\\0\\n\\r\\Z\\\"\\'\\\\\377")) {
    return 2;
  }
  if (mysql_escape_string(out, input, 0) || out[0]) {
    return 3;
  }
  MYSQL storage;
  MYSQL *m = mysql_init(&storage);
  if (!m || strcmp(mysql_character_set_name(m), "latin1")) {
    return 4;
  }
  if (mysql_options(m, MYSQL_SET_CHARSET_NAME, "gbk") ||
      strcmp(mysql_character_set_name(m), "latin1")) {
    return 5;
  }
  if (mysql_set_character_set(m, "UTF8MB4")) {
    return 6;
  }
  MY_CHARSET_INFO info;
  mysql_get_character_set_info(m, &info);
  if (info.number != 255 || info.mbminlen != 1 || info.mbmaxlen != 4 ||
      strcmp(info.name, "utf8mb4_0900_ai_ci") || strcmp(info.csname, "utf8mb4")) {
    return 7;
  }
  if (mysql_real_escape_string(m, out, "\360\237\230\200\342'\302", 7) != 10 ||
      memcmp(out, "\360\237\230\200\\\342\\'\\\302", 11)) {
    return 8;
  }
  if (mysql_set_character_set(m, "gbk")) {
    return 9;
  }
  if (mysql_real_escape_string_quote(m, out, "\277'\277\\", 4, '"') != 6 ||
      memcmp(out, "\\\277\\'\277\\", 7)) {
    return 10;
  }
  if (mysql_real_escape_string_quote(m, out, "\277``\0'", 5, '`') != 6 ||
      memcmp(out, "\277```\0'", 7)) {
    return 11;
  }
  if (mysql_set_character_set(m, "utf8") ||
      strcmp(mysql_character_set_name(m), "utf8mb3")) {
    return 12;
  }
  if (mysql_set_character_set(m, "utf16") != 1 || mysql_errno(m) != 2074) {
    return 13;
  }
  if (mysql_options(m, MYSQL_SET_CHARSET_DIR, "custom") ||
      mysql_set_character_set(m, "invalid") != 2019 || mysql_errno(m) != 2019 ||
      strcmp(mysql_error(m),
             "Can't initialize character set invalid (path: custom/)")) {
    return 14;
  }
  if (mysql_set_character_set(m, "latin1")) {
    return 15;
  }
  mysql_get_character_set_info(m, &info);
  if (!info.dir || strcmp(info.dir, "custom") || info.number != 8) {
    return 16;
  }
  if (mysql_get_server_info(m) || mysql_get_host_info(m) || mysql_get_proto_info(m) ||
      mysql_thread_id(m) || mysql_info(m) || mysql_affected_rows(m) ||
      mysql_insert_id(m) || mysql_field_count(m) || mysql_warning_count(m) ||
      mysql_more_results(m)) {
    return 17;
  }
  if (mysql_get_server_version(m) || mysql_errno(m) != 2014 ||
      strcmp(mysql_sqlstate(m), "HY000") ||
      strcmp(mysql_error(m), "Commands out of sync; you can't run this command now")) {
    return 18;
  }
  mysql_close(m);

  /* Exercise the public metadata fields independently of transport and ownership. */
  MYSQL metadata = {0};
  metadata.server_version = "8.4.4-commercial";
  metadata.host_info = "local socket";
  metadata.protocol_version = 10;
  metadata.thread_id = 123456;
  if (mysql_get_server_info(&metadata) != metadata.server_version ||
      mysql_get_server_version(&metadata) != 80404 ||
      mysql_get_host_info(&metadata) != metadata.host_info ||
      mysql_get_proto_info(&metadata) != 10 || mysql_thread_id(&metadata) != 123456) {
    return 19;
  }
  metadata.server_version = "10.12.34";
  metadata.info = "Records: 3";
  metadata.affected_rows = 4294967297ULL;
  metadata.insert_id = 8589934595ULL;
  metadata.field_count = 7;
  metadata.warning_count = 2;
  metadata.server_status = 2;
  if (mysql_get_server_version(&metadata) != 101234 ||
      mysql_info(&metadata) != metadata.info ||
      mysql_affected_rows(&metadata) != 4294967297ULL ||
      mysql_insert_id(&metadata) != 8589934595ULL ||
      mysql_field_count(&metadata) != 7 || mysql_warning_count(&metadata) != 2 ||
      mysql_more_results(&metadata)) {
    return 20;
  }
  metadata.server_status |= SERVER_MORE_RESULTS_EXISTS;
  metadata.affected_rows = (uint64_t)-1;
  if (!mysql_more_results(&metadata) ||
      mysql_affected_rows(&metadata) != (uint64_t)-1) {
    return 21;
  }
  return 0;
}
