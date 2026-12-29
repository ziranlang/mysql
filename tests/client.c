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
  mysql_close(m);
  return 0;
}
