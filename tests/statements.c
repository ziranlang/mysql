#include <mysql.h>
#include <stdbool.h>
#include <string.h>

static int diagnostic(MYSQL_STMT *stmt, unsigned int code, const char *message) {
  return mysql_stmt_errno(stmt) == code &&
         !strcmp(mysql_stmt_sqlstate(stmt), code ? "HY000" : "00000") &&
         !strcmp(mysql_stmt_error(stmt), message);
}

static int attributes(MYSQL_STMT *stmt, bool update, unsigned long cursor,
                      unsigned long rows) {
  bool flag = !update;
  unsigned long type = ~cursor, count = ~rows;
  return !mysql_stmt_attr_get(stmt, STMT_ATTR_UPDATE_MAX_LENGTH, &flag) &&
         flag == update && !mysql_stmt_attr_get(stmt, STMT_ATTR_CURSOR_TYPE, &type) &&
         type == cursor &&
         !mysql_stmt_attr_get(stmt, STMT_ATTR_PREFETCH_ROWS, &count) && count == rows;
}

int main(void) {
#ifdef REFERENCE
  if (mysql_get_client_version() != 80404 || MYSQL_VERSION_ID != 80404) {
    return 90;
  }
#endif
  MYSQL *client = mysql_init(NULL);
  if (!client) {
    return 1;
  }
  MYSQL_STMT *first = mysql_stmt_init(client);
  MYSQL_STMT *middle = mysql_stmt_init(client);
  MYSQL_STMT *last = mysql_stmt_init(client);
  if (!first || !middle || !last || !diagnostic(first, 0, "") ||
      !attributes(first, false, 0, 1)) {
    return 2;
  }
  bool flag = true;
  unsigned long cursor = CURSOR_TYPE_READ_ONLY, rows = ~0UL;
  if (mysql_stmt_attr_set(first, STMT_ATTR_UPDATE_MAX_LENGTH, &flag) ||
      mysql_stmt_attr_set(first, STMT_ATTR_CURSOR_TYPE, &cursor) ||
      mysql_stmt_attr_set(first, STMT_ATTR_PREFETCH_ROWS, &rows)) {
    return 3;
  }
  rows = 0;
  cursor = CURSOR_TYPE_SCROLLABLE;
  flag = false;
  if (!mysql_stmt_attr_set(first, STMT_ATTR_PREFETCH_ROWS, NULL) ||
      !attributes(first, true, 1, ~0UL) || !diagnostic(first, 0, "")) {
    return 4;
  }
  if (!mysql_stmt_attr_get(first, (enum enum_stmt_attr_type)99, &rows) || rows ||
      !diagnostic(first, 0, "")) {
    return 5;
  }
  const char *unsupported = "This feature is not implemented yet";
  if (!mysql_stmt_attr_set(first, STMT_ATTR_CURSOR_TYPE, &cursor) ||
      !diagnostic(first, 2054, unsupported) || mysql_stmt_reset(first) ||
      !attributes(first, true, 1, ~0UL) || !diagnostic(first, 2054, unsupported)) {
    return 6;
  }
  if (mysql_stmt_attr_set(first, STMT_ATTR_UPDATE_MAX_LENGTH, NULL) ||
      mysql_stmt_attr_set(first, STMT_ATTR_CURSOR_TYPE, NULL) ||
      mysql_stmt_attr_set(first, STMT_ATTR_PREFETCH_ROWS, &rows) ||
      !attributes(first, false, 0, 0) || !diagnostic(first, 2054, unsupported)) {
    return 7;
  }
  if (!attributes(last, false, 0, 1) || !diagnostic(last, 0, "") ||
      mysql_errno(client)) {
    return 8;
  }
  if (!mysql_stmt_attr_set(middle, (enum enum_stmt_attr_type)99, &rows) ||
      !diagnostic(middle, 2054, unsupported)) {
    return 9;
  }
  if (!mysql_options4(client, MYSQL_OPT_CONNECT_ATTR_ADD, "", "") ||
      !mysql_errno(client) || mysql_stmt_close(middle) || mysql_errno(client)) {
    return 10;
  }
  mysql_close(client);
  const char *detached =
      "Statement closed indirectly because of a preceding mysql_close() call";
  if (!diagnostic(first, 2056, detached) || !diagnostic(last, 2056, detached) ||
      !attributes(first, false, 0, 0)) {
    return 11;
  }
  if (!mysql_stmt_reset(first) ||
      !diagnostic(first, 2013, "Lost connection to MySQL server during query")) {
    return 12;
  }
  if (mysql_stmt_close(last) || mysql_stmt_close(first)) {
    return 13;
  }
  MYSQL storage;
  if (!mysql_init(&storage)) {
    return 14;
  }
  first = mysql_stmt_init(&storage);
  last = mysql_stmt_init(&storage);
  if (!first || !last || mysql_stmt_close(last) || mysql_stmt_close(first)) {
    return 15;
  }
  mysql_close(&storage);
  return 0;
}
