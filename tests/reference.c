#include <mysql.h>
#include <stdio.h>
#include <string.h>

#define mysql_hex_string portable_hex
#define mysql_escape_string portable_escape
#include "../mysql_strings.h"
#undef mysql_hex_string
#undef mysql_escape_string

typedef unsigned long (*encode)(char *, const char *, unsigned long);

static int compare(encode reference, encode portable, const char *input,
                   unsigned long length) {
  char expected[514], actual[514];
  memset(expected, 85, sizeof expected);
  memset(actual, 85, sizeof actual);
  unsigned long n = reference(expected, input, length);
  unsigned long got = portable(actual, input, length);
  return got == n && n <= 2 * length && actual[n] == 0 &&
         !memcmp(expected, actual, sizeof actual);
}

static int check(const char *input, unsigned long length) {
  return compare(mysql_hex_string, portable_hex, input, length) &&
         compare(mysql_escape_string, portable_escape, input, length);
}

int main(void) {
  if (mysql_get_client_version() != 80404) {
    fprintf(stderr, "Expected libmysqlclient 8.4.4, got %s\n", mysql_get_client_info());
    return 1;
  }
  char bytes[256];
  for (int i = 0; i < 256; ++i) {
    bytes[i] = (char)i;
    for (int j = 0; j < 256; ++j) {
      char pair[] = {(char)i, (char)j, 'X'};
      if (!check(pair, 2) || (j == 0 && !check(pair, 1))) {
        fprintf(stderr, "Mismatch at %02x %02x\n", i, j);
        return 1;
      }
    }
  }
  if (!check(bytes, 0) || !check(bytes, sizeof bytes) || !check("é😀", 6)) {
    return 1;
  }
  puts("PASS libmysqlclient 8.4.4, 65795 inputs per function");
  return 0;
}
