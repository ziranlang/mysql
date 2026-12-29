/* Commands and results of an open connection. */
#include "show.h"

static void results(MYSQL *m) {
  show_query(
      m, "CREATE TEMPORARY TABLE items (id INT AUTO_INCREMENT PRIMARY KEY, name "
         "VARCHAR(20) DEFAULT 'none', price DECIMAL(8,2), data BLOB, UNIQUE (name))");
  show_query(m, "INSERT INTO items (name, price, data) VALUES ('one', 1.5, x'00ff'), "
                "('two', NULL, ''), ('three', 3, NULL)");
  show_query(m, "SELECT * FROM items ORDER BY id");
  show_query(m, "UPDATE items SET price = 2 WHERE id > 1");
  show_query(m, "SELECT nothing FROM items");

  const char sql[] = "SELECT 'a\0b' AS z, NULL, '' AS nil";
  CHECK(!mysql_real_query(m, sql, sizeof sql - 1));
  printf("%u columns, more: %d\n", mysql_field_count(m), mysql_more_results(m));
  show_result(mysql_store_result(m), true);

  /* Rows that arrive one at a time. */
  CHECK(!mysql_query(m, "SELECT id, name, data FROM items ORDER BY id"));
  MYSQL_RES *res = mysql_use_result(m);
  CHECK(res);
  printf("use: %d rows, end %d\n", (int)mysql_num_rows(res), mysql_eof(res));
  MYSQL_ROW row = mysql_fetch_row(res);
  show_row(res, row);
  if (mysql_query(m, "SELECT 1")) {
    show_error("busy", m);
  }
  show_result(res, false);
  CHECK(!mysql_query(m, "SELECT id FROM items"));
  mysql_free_result(mysql_use_result(m));
  show_query(m, "SELECT COUNT(*) FROM items");
  CHECK(!mysql_query(m, "SELECT id, name FROM items ORDER BY id"));
  res = mysql_use_result(m);
  while (mysql_fetch_row_nonblocking(res, &row) != NET_ASYNC_COMPLETE || row) {
    if (row) {
      show_row(res, row);
    }
  }
  while (mysql_free_result_nonblocking(res) == NET_ASYNC_NOT_READY) {
  }
}

static void many(MYSQL *m) {
  CHECK(!mysql_set_server_option(m, MYSQL_OPTION_MULTI_STATEMENTS_ON));
  CHECK(!mysql_query(m, "SELECT 1 AS a; DO 1; SELECT 'second' AS b UNION SELECT 'x'"));
  int status;
  do {
    MYSQL_RES *res = mysql_store_result(m);
    if (res) {
      show_result(res, false);
    } else {
      printf("  no columns: %u\n", mysql_field_count(m));
    }
    status = mysql_next_result(m);
    printf("next: %d\n", status);
  } while (!status);
  CHECK(!mysql_set_server_option(m, MYSQL_OPTION_MULTI_STATEMENTS_OFF));
  show_query(m, "SELECT 1; SELECT 2");

  const char sql[] = "SELECT 'sent'";
  CHECK(!mysql_send_query(m, sql, sizeof sql - 1));
  CHECK(!mysql_read_query_result(m));
  show_result(mysql_store_result(m), false);
}

static void transactions(MYSQL *m) {
  CHECK(!mysql_autocommit(m, false));
  CHECK(!mysql_query(m, "INSERT INTO shared VALUES (CONNECTION_ID())"));
  CHECK(!mysql_rollback(m));
  show_query(m, "SELECT COUNT(*), @@autocommit FROM shared WHERE n = CONNECTION_ID()");
  CHECK(!mysql_query(m, "INSERT INTO shared VALUES (CONNECTION_ID())"));
  CHECK(!mysql_commit(m));
  CHECK(!mysql_rollback(m));
  show_query(m, "SELECT COUNT(*) FROM shared WHERE n = CONNECTION_ID()");
  CHECK(!mysql_autocommit(m, true));
  show_query(m, "DELETE FROM shared WHERE n = CONNECTION_ID()");
}

static void lists(MYSQL *m) {
  show_result(mysql_list_dbs(m, "te%"), false);
  show_result(mysql_list_tables(m, "list%"), true);
  show_result(mysql_list_fields(m, "listed", "t%"), true);
  show_result(mysql_list_fields(m, "missing", NULL), true);
  show_error("list", m);
  MYSQL_RES *res = mysql_list_processes(m);
  CHECK(res);
  bool found = false;
  MYSQL_ROW row;
  while ((row = mysql_fetch_row(res))) {
    if (strtoul(row[0], NULL, 10) == mysql_thread_id(m)) {
      printf("process of %s in %s: %s\n", row[1], row[3], row[7]);
      found = true;
    }
  }
  CHECK(found);
  mysql_free_result(res);
}

static void sessions(MYSQL *m) {
  const char *data;
  size_t length;
  CHECK(!mysql_query(m, "SET SESSION session_track_system_variables = "
                        "'autocommit,sql_mode', session_track_schema = ON"));
  CHECK(!mysql_query(m, "SET SESSION sql_mode = 'ANSI', autocommit = 1"));
  if (!mysql_session_track_get_first(m, SESSION_TRACK_SYSTEM_VARIABLES, &data,
                                     &length)) {
    do {
      printf("changed %.*s\n", (int)length, data);
    } while (!mysql_session_track_get_next(m, SESSION_TRACK_SYSTEM_VARIABLES, &data,
                                           &length));
  }
  CHECK(!mysql_select_db(m, "mysql"));
  CHECK(!mysql_session_track_get_first(m, SESSION_TRACK_SCHEMA, &data, &length));
  printf("database %.*s\n", (int)length, data);
  CHECK(mysql_session_track_get_first(m, SESSION_TRACK_GTIDS, &data, &length));
  CHECK(mysql_select_db(m, "missing"));
  show_error("select", m);
  CHECK(!mysql_reset_connection(m));
  show_query(m, "SELECT DATABASE(), @@sql_mode = 'ANSI', @@autocommit");
}

static void attributes(MYSQL *m) {
  long long number = 42;
  char text[] = "first";
  unsigned long length = 5;
  bool is_null = true;
  const char *names[] = {"number", "text", "nothing"};
  MYSQL_BIND binds[3];
  memset(binds, 0, sizeof binds);
  binds[0].buffer_type = MYSQL_TYPE_LONGLONG;
  binds[0].buffer = &number;
  binds[1].buffer_type = MYSQL_TYPE_STRING;
  binds[1].buffer = text;
  binds[1].length = &length;
  binds[2].buffer_type = MYSQL_TYPE_STRING;
  binds[2].buffer = text;
  binds[2].is_null = &is_null;
  const char sql[] = "SELECT mysql_query_attribute_string('number') AS n, "
                     "mysql_query_attribute_string('text') AS t, "
                     "mysql_query_attribute_string('nothing') AS x";
  CHECK(!mysql_bind_param(m, 3, binds, names));
  memcpy(text, "later", 5);
  length = 4;
  show_query(m, sql);
  show_query(m, sql);
  binds[0].buffer_type = MYSQL_TYPE_SET;
  CHECK(mysql_bind_param(m, 1, binds, names));
  show_error("attribute", m);
}

static void escapes(MYSQL *m) {
  char out[64];
  CHECK(!mysql_set_character_set(m, "gbk"));
  unsigned long size = mysql_real_escape_string(m, out, "\277'a", 3);
  printf("escaped %lu:", size);
  for (unsigned long i = 0; i < size; i++) {
    printf(" %02x", (unsigned char)out[i]);
  }
  MY_CHARSET_INFO info;
  mysql_get_character_set_info(m, &info);
  printf("\n%s %s %u %u %u\n", mysql_character_set_name(m), info.name, info.number,
         info.mbminlen, info.mbmaxlen);
  CHECK(!mysql_set_character_set(m, "utf8mb4"));
  CHECK(!mysql_query(m, "SET sql_mode = 'NO_BACKSLASH_ESCAPES'"));
  printf("quoted %d\n", (int)mysql_real_escape_string(m, out, "it's", 4));
  show_error("escape", m);
  mysql_real_escape_string_quote(m, out, "it's", 4, '\'');
  printf("quoted %s\n", out);
}

int main(void) {
  MYSQL *m = test_connection(0);
  results(m);
  many(m);
  transactions(m);
  lists(m);
  sessions(m);
  attributes(m);
  escapes(m);
  mysql_close(m);
  printf("done\n");
  return 0;
}
