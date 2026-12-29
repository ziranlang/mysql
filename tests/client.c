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
  return mysql_escape_string(out, input, 0) || out[0];
}
