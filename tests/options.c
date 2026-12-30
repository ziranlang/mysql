#include <mysql.h>
#include <string.h>
#include <stdbool.h>

int main(void) {
  MYSQL storage;
  MYSQL *m = mysql_init(&storage);
  MYSQL *other = mysql_init(NULL);
  if (m != &storage || !other) {
    return 1;
  }
  char name[] = "utf8mb4";
  char *text = NULL;
  if (mysql_options(m, MYSQL_SET_CHARSET_NAME, name)) {
    return 2;
  }
  name[0] = 'x';
  if (mysql_get_option(m, MYSQL_SET_CHARSET_NAME, &text) || !text ||
      strcmp(text, "utf8mb4")) {
    return 3;
  }
  if (mysql_get_option(other, MYSQL_SET_CHARSET_NAME, &text) || text) {
    return 4;
  }
  unsigned int seconds = 13, readback = 0;
  if (mysql_options(other, MYSQL_OPT_READ_TIMEOUT, &seconds) ||
      mysql_get_option(other, MYSQL_OPT_READ_TIMEOUT, &readback) || readback != 13) {
    return 5;
  }
  bool flag = false;
  if (mysql_get_option(m, MYSQL_REPORT_DATA_TRUNCATION, &flag) || !flag) {
    return 6;
  }
  if (mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "app", "zx") ||
      !mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "app", "dup") ||
      mysql_errno(m) != 2060 || strcmp(mysql_sqlstate(m), "HY000")) {
    return 7;
  }
  if (mysql_options(m, MYSQL_OPT_CONNECT_ATTR_DELETE, "app") ||
      mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "app", "again")) {
    return 8;
  }
#ifndef REFERENCE
  /* A program that needs FIPS mode must not go on without it. */
  unsigned int mode = 0;
  if (mysql_options(other, MYSQL_OPT_SSL_FIPS_MODE, &mode)) {
    return 10;
  }
  mode = 1;
  if (!mysql_options(other, MYSQL_OPT_SSL_FIPS_MODE, &mode) ||
      mysql_errno(other) != 2054) {
    return 11;
  }
#endif
  mysql_close(m);
  mysql_close(other);
  if (!mysql_init(&storage) || mysql_errno(&storage)) {
    return 9;
  }
  mysql_close(&storage);
  return 0;
}
