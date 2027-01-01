/* What only MariaDB's client has: nonblocking pairs, rows in bulk, and more. */
#include "show.h"

/* How often a nonblocking call had to wait. */
static int waits;

static int wait_for(MYSQL *m, int events) {
  waits++;
  return zx_mysql_wait(m, events);
}

#define FINISH(m, first, next)                                                         \
  for (int events = first; events;) {                                                  \
    int ready = wait_for(m, events);                                                   \
    events = next;                                                                     \
  }

/* Finish a call that cannot end at once, and check that it had to wait. */
#define WAITED(m, first, next)                                                         \
  do {                                                                                 \
    int before = waits;                                                                \
    FINISH(m, first, next);                                                            \
    CHECK(waits > before);                                                             \
  } while (0)

static void run(MYSQL *m, const char *sql) {
  int failed = -1;
  FINISH(m, mysql_query_start(&failed, m, sql), mysql_query_cont(&failed, m, ready));
  if (failed) {
    show_error(sql, m);
    exit(1);
  }
}

/* Connect in a way that makes the client wait for every answer. */
static MYSQL *slow_connection(unsigned long flags) {
  MYSQL *m = mysql_init(NULL);
  CHECK(mysql_real_connect(m, "127.0.0.1", "parser", "correct horse", "test",
                           (unsigned)atoi(getenv("MYSQL_TEST_SLOW")), NULL, flags));
  return m;
}

static void nonblocking(void) {
  MYSQL *m = mysql_init(NULL), *connected = NULL;
  MYSQL_RES *res = NULL;
  MYSQL_ROW row = NULL;
  bool failed = true;
  int status = -1;
  CHECK(!mysql_options(m, MYSQL_OPT_NONBLOCK, 0));
  unsigned int seconds = 20;
  CHECK(!mysql_options(m, MYSQL_OPT_READ_TIMEOUT, &seconds));
  WAITED(m,
         mysql_real_connect_start(&connected, m, "127.0.0.1", "parser", "correct horse",
                                  "test", (unsigned)atoi(getenv("MYSQL_TEST_SLOW")),
                                  NULL, CLIENT_MULTI_STATEMENTS),
         mysql_real_connect_cont(&connected, m, ready));
  if (connected != m) {
    show_error("nonblocking", m);
    exit(1);
  }
  run(m, "SELECT SLEEP(0.05), 'one' UNION SELECT 2, REPEAT('x', 30)");
  FINISH(m, mysql_store_result_start(&res, m), mysql_store_result_cont(&res, m, ready));
  show_result(res, false);
  run(m, "SELECT seq FROM seq_1_to_20000; SELECT 'next'");
  res = mysql_use_result(m);
  unsigned long sum = 0;
  for (;;) {
    FINISH(m, mysql_fetch_row_start(&row, res), mysql_fetch_row_cont(&row, res, ready));
    if (!row) {
      break;
    }
    sum += strtoul(row[0], NULL, 10);
  }
  printf("sum %lu\n", sum);
  FINISH(m, mysql_free_result_start(res), mysql_free_result_cont(res, ready));
  FINISH(m, mysql_next_result_start(&status, m),
         mysql_next_result_cont(&status, m, ready));
  CHECK(status == 0);
  res = mysql_store_result(m);
  show_result(res, false);

  run(m, "CREATE TEMPORARY TABLE pairs (id INT PRIMARY KEY, name VARCHAR(20))");
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  const char insert[] = "INSERT INTO pairs VALUES (?, ?)";
  int id = 7;
  char name[21] = "";
  MYSQL_BIND in[2], out[2];
  memset(in, 0, sizeof in);
  in[0].buffer_type = MYSQL_TYPE_LONG;
  in[0].buffer = &id;
  in[1].buffer_type = MYSQL_TYPE_STRING;
  WAITED(m, mysql_stmt_prepare_start(&status, stmt, insert, sizeof insert - 1),
         mysql_stmt_prepare_cont(&status, stmt, ready));
  CHECK(!status && !mysql_stmt_bind_param(stmt, in));
  FINISH(m, mysql_stmt_send_long_data_start(&failed, stmt, 1, "seven", 5),
         mysql_stmt_send_long_data_cont(&failed, stmt, ready));
  CHECK(!failed);
  WAITED(m, mysql_stmt_execute_start(&status, stmt),
         mysql_stmt_execute_cont(&status, stmt, ready));
  CHECK(!status);
  WAITED(m, mysql_stmt_reset_start(&failed, stmt),
         mysql_stmt_reset_cont(&failed, stmt, ready));
  CHECK(!failed);
  const char select[] = "SELECT id, name FROM pairs";
  WAITED(m, mysql_stmt_prepare_start(&status, stmt, select, sizeof select - 1),
         mysql_stmt_prepare_cont(&status, stmt, ready));
  WAITED(m, mysql_stmt_execute_start(&status, stmt),
         mysql_stmt_execute_cont(&status, stmt, ready));
  memcpy(out, in, sizeof out);
  out[1].buffer = name;
  out[1].buffer_length = sizeof name;
  CHECK(!status && !mysql_stmt_bind_result(stmt, out));
  id = 0;
  FINISH(m, mysql_stmt_store_result_start(&status, stmt),
         mysql_stmt_store_result_cont(&status, stmt, ready));
  CHECK(!status);
  FINISH(m, mysql_stmt_fetch_start(&status, stmt),
         mysql_stmt_fetch_cont(&status, stmt, ready));
  printf("fetched %d: %d %s\n", status, id, name);
  FINISH(m, mysql_stmt_free_result_start(&failed, stmt),
         mysql_stmt_free_result_cont(&failed, stmt, ready));
  FINISH(m, mysql_stmt_close_start(&failed, stmt),
         mysql_stmt_close_cont(&failed, stmt, ready));
  CHECK(!failed);

  WAITED(m, mysql_ping_start(&status, m), mysql_ping_cont(&status, m, ready));
  CHECK(!status);
  WAITED(m, mysql_select_db_start(&status, m, "information_schema"),
         mysql_select_db_cont(&status, m, ready));
  CHECK(!status);
  WAITED(m, mysql_list_tables_start(&res, m, "SCHEMATA"),
         mysql_list_tables_cont(&res, m, ready));
  show_result(res, false);
  WAITED(m, mysql_list_fields_start(&res, m, "SCHEMATA", "SCH%"),
         mysql_list_fields_cont(&res, m, ready));
  CHECK(res);
  printf("fields %u, first %s\n", mysql_num_fields(res), mysql_fetch_field(res)->name);
  mysql_free_result(res);
  WAITED(m, mysql_set_character_set_start(&status, m, "latin1"),
         mysql_set_character_set_cont(&status, m, ready));
  CHECK(!status && !strcmp(mysql_character_set_name(m), "latin1"));
  WAITED(m, mysql_autocommit_start(&failed, m, false),
         mysql_autocommit_cont(&failed, m, ready));
  CHECK(!failed);
  WAITED(m, mysql_commit_start(&failed, m), mysql_commit_cont(&failed, m, ready));
  CHECK(!failed);
  WAITED(m, mysql_rollback_start(&failed, m), mysql_rollback_cont(&failed, m, ready));
  CHECK(!failed);
  WAITED(m, mysql_change_user_start(&failed, m, "signer", "correct horse", "test"),
         mysql_change_user_cont(&failed, m, ready));
  CHECK(!failed);
  run(m, "SELECT CURRENT_USER(), @@autocommit");
  FINISH(m, mysql_store_result_start(&res, m), mysql_store_result_cont(&res, m, ready));
  show_result(res, false);

  /* Without an answer in time, the call ends with an error. */
  seconds = 1;
  CHECK(!mysql_options(m, MYSQL_OPT_READ_TIMEOUT, &seconds));
  FINISH(m, mysql_query_start(&status, m, "SELECT SLEEP(9)"),
         mysql_query_cont(&status, m, ready));
  show_error("late", m);
  CHECK(status);
  printf("waited %d\n", waits > 10);
  CHECK(!mysql_close_start(m));
}

/* Rows that the server sends one at a time, because each fills its buffer. */
#define SLOWLY "SELECT seq, SLEEP(0.2), REPEAT('x', 40000) FROM seq_1_to_4"

static void slow_results(MYSQL *m) {
  MYSQL_RES *res = NULL;
  MYSQL_ROW row = NULL;
  bool failed = true;
  int status = -1;
  run(m, SLOWLY);
  WAITED(m, mysql_store_result_start(&res, m), mysql_store_result_cont(&res, m, ready));
  printf("slow rows %lu\n", (unsigned long)mysql_num_rows(res));
  mysql_free_result(res);

  run(m, SLOWLY);
  res = mysql_use_result(m);
  CHECK(mysql_fetch_row(res));
  WAITED(m, mysql_fetch_row_start(&row, res), mysql_fetch_row_cont(&row, res, ready));
  printf("row %s with %lu bytes\n", row[0], mysql_fetch_lengths(res)[2]);
  WAITED(m, mysql_free_result_start(res), mysql_free_result_cont(res, ready));

  run(m, "SELECT 1; SELECT SLEEP(0.4)");
  mysql_free_result(mysql_store_result(m));
  WAITED(m, mysql_next_result_start(&status, m),
         mysql_next_result_cont(&status, m, ready));
  CHECK(!status);
  mysql_free_result(mysql_store_result(m));

  /* Much more than the socket takes at once. */
  enum { LARGE = 20000000 };

  char *sql = malloc(LARGE + 32);
  CHECK(sql);
  int used = sprintf(sql, "SELECT SLEEP(0.4), LENGTH('");
  memset(sql + used, 'y', LARGE);
  strcpy(sql + used + LARGE, "')");
  WAITED(m, mysql_send_query_start(&status, m, sql, strlen(sql)),
         mysql_send_query_cont(&status, m, ready));
  CHECK(!status);
  WAITED(m, mysql_read_query_result_start(&failed, m),
         mysql_read_query_result_cont(&failed, m, ready));
  CHECK(!failed);
  show_result(mysql_store_result(m), false);

  MYSQL_STMT *stmt = mysql_stmt_init(m);
  const char size[] = "SELECT LENGTH(?)";
  MYSQL_BIND in = {.buffer_type = MYSQL_TYPE_BLOB},
             out = {.buffer_type = MYSQL_TYPE_LONG};
  int length = 0;
  out.buffer = &length;
  CHECK(!mysql_stmt_prepare(stmt, size, sizeof size - 1));
  CHECK(!mysql_stmt_bind_param(stmt, &in));
  WAITED(m, mysql_stmt_send_long_data_start(&failed, stmt, 0, sql, LARGE),
         mysql_stmt_send_long_data_cont(&failed, stmt, ready));
  CHECK(!failed && !mysql_stmt_execute(stmt) && !mysql_stmt_bind_result(stmt, &out));
  CHECK(!mysql_stmt_fetch(stmt));
  printf("long data of %d bytes\n", length);
  mysql_stmt_close(stmt);
  free(sql);
}

static MYSQL_STMT *slow_statement(MYSQL *m, const char *sql) {
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  CHECK(!mysql_stmt_prepare(stmt, sql, (unsigned long)strlen(sql)));
  CHECK(!mysql_stmt_execute(stmt));
  return stmt;
}

static void slow_statements(MYSQL *m) {
  bool failed = true;
  int status = -1;
  MYSQL_STMT *stmt = slow_statement(m, SLOWLY);
  WAITED(m, mysql_stmt_store_result_start(&status, stmt),
         mysql_stmt_store_result_cont(&status, stmt, ready));
  printf("slow rows %lu\n", (unsigned long)mysql_stmt_num_rows(stmt));
  mysql_stmt_close(stmt);

  stmt = slow_statement(m, SLOWLY);
  CHECK(mysql_stmt_fetch(stmt) != 1);
  WAITED(m, mysql_stmt_fetch_start(&status, stmt),
         mysql_stmt_fetch_cont(&status, stmt, ready));
  CHECK(status != 1 && status != MYSQL_NO_DATA);
  WAITED(m, mysql_stmt_free_result_start(&failed, stmt),
         mysql_stmt_free_result_cont(&failed, stmt, ready));
  CHECK(!failed && !mysql_stmt_execute(stmt));
  WAITED(m, mysql_stmt_close_start(&failed, stmt),
         mysql_stmt_close_cont(&failed, stmt, ready));
  CHECK(!failed);

  CHECK(!mysql_query(m, "CREATE OR REPLACE PROCEDURE slow() BEGIN SELECT 1; "
                        "SELECT SLEEP(0.4); END"));
  stmt = slow_statement(m, "CALL slow()");
  mysql_stmt_free_result(stmt);
  WAITED(m, mysql_stmt_next_result_start(&status, stmt),
         mysql_stmt_next_result_cont(&status, stmt, ready));
  printf("next result %d with %u columns\n", status, mysql_stmt_field_count(stmt));
  mysql_stmt_close(stmt);
  show_query(m, "SELECT 'still in step'");
}

/* The pairs for commands about the server. */
static void commands(void) {
  MYSQL *m = slow_connection(0), *other = test_connection(0);
  MYSQL_RES *res = NULL;
  const char *text = NULL;
  bool failed = true;
  int status = -1;
  unsigned int seconds = 20;
  CHECK(!mysql_options(m, MYSQL_OPT_NONBLOCK, 0));
  CHECK(!mysql_options(m, MYSQL_OPT_READ_TIMEOUT, &seconds));
  CHECK(!mysql_embedded() && mysql_get_socket(m) > 0);
  WAITED(m, mysql_real_query_start(&status, m, "SELECT 'real'; and no more", 13),
         mysql_real_query_cont(&status, m, ready));
  CHECK(!status);
  show_result(mysql_store_result(m), false);
  FINISH(m, mysql_send_query_start(&status, m, "SELECT 'sent'", 13),
         mysql_send_query_cont(&status, m, ready));
  CHECK(!status);
  WAITED(m, mysql_read_query_result_start(&failed, m),
         mysql_read_query_result_cont(&failed, m, ready));
  CHECK(!failed);
  show_result(mysql_store_result(m), false);

  int events = mysql_query_start(&status, m, "SELECT SLEEP(0.3)");
  CHECK(events & MYSQL_WAIT_TIMEOUT);
  unsigned int left = mysql_get_timeout_value_ms(m);
  printf("waits %d s, in ms %d\n", mysql_get_timeout_value(m),
         left > 15000 && left <= 20000);
  while (events) {
    events = mysql_query_cont(&status, m, wait_for(m, events));
  }
  mysql_free_result(mysql_store_result(m));

  WAITED(m, mysql_set_server_option_start(&status, m, MYSQL_OPTION_MULTI_STATEMENTS_ON),
         mysql_set_server_option_cont(&status, m, ready));
  CHECK(!status && !mysql_query(m, "DO 1; DO 2") && !mysql_next_result(m));
  WAITED(m, mysql_stat_start(&text, m), mysql_stat_cont(&text, m, ready));
  printf("%.7s\n", shown(text));
  WAITED(m, mysql_dump_debug_info_start(&status, m),
         mysql_dump_debug_info_cont(&status, m, ready));
  printf("debug info %d\n", status);
  WAITED(m, mysql_refresh_start(&status, m, REFRESH_TABLES),
         mysql_refresh_cont(&status, m, ready));
  printf("refresh %d\n", status);
  WAITED(m, mysql_list_dbs_start(&res, m, "te%"), mysql_list_dbs_cont(&res, m, ready));
  show_result(res, false);
  WAITED(m, mysql_list_processes_start(&res, m),
         mysql_list_processes_cont(&res, m, ready));
  CHECK(res && mysql_num_rows(res) >= 2);
  mysql_free_result(res);
  WAITED(m, mysql_kill_start(&status, m, mysql_thread_id(other)),
         mysql_kill_cont(&status, m, ready));
  CHECK(!status);
  while (!mysql_ping(other)) {
  }
  printf("killed: %u\n", mysql_errno(other));
  mysql_close(other);

  /* A procedure returns a result for each of its queries. */
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  const char call[] = "CALL two()";
  CHECK(!mysql_query(m, "CREATE OR REPLACE PROCEDURE two() BEGIN SELECT 1; "
                        "SELECT 2 UNION SELECT 3; END"));
  CHECK(!mysql_stmt_prepare(stmt, call, sizeof call - 1) && !mysql_stmt_execute(stmt));
  while (!status) {
    if (mysql_stmt_field_count(stmt)) {
      CHECK(!mysql_stmt_store_result(stmt));
      printf("rows %d\n", (int)mysql_stmt_num_rows(stmt));
      mysql_stmt_free_result(stmt);
    }
    FINISH(m, mysql_stmt_next_result_start(&status, stmt),
           mysql_stmt_next_result_cont(&status, stmt, ready));
  }
  printf("results end with %d\n", status);
  mysql_stmt_close(stmt);

  /* This account may not stop the server. */
  CHECK(!mysql_change_user(m, "locked", "correct horse", "test"));
  WAITED(m, mysql_shutdown_start(&status, m, SHUTDOWN_DEFAULT),
         mysql_shutdown_cont(&status, m, ready));
  show_error("shutdown", m);
  CHECK(status);

  /* The answer to a command, as the server sent it. */
  CHECK(!mysql_send_query(m, "DO 1", 4));
  printf("packet of %lu bytes\n", mysql_net_read_packet(m));
  FINISH(m, mysql_close_start(m), mysql_close_cont(m, ready));
  CHECK(!mysql_close_cont(NULL, 0));
}

/* Many rows with one command. */
static void bulk(MYSQL *m) {
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  const char insert[] = "INSERT INTO bulk (id, name, day) VALUES (?, ?, ?)";
  int ids[] = {1, 2, 3, 4};
  const char *names[] = {"one", NULL, "three and more", "four"};
  unsigned long lengths[] = {3, 0, 5, STMT_INDICATOR_NTS};
  char marks[] = {STMT_INDICATOR_NONE, STMT_INDICATOR_NULL, STMT_INDICATOR_NONE,
                  STMT_INDICATOR_DEFAULT};
  MYSQL_TIME days[4];
  unsigned int rows = 4;
  MYSQL_BIND in[3];
  memset(in, 0, sizeof in);
  memset(days, 0, sizeof days);
  for (int i = 0; i < 4; i++) {
    days[i].year = 2026;
    days[i].month = 12;
    days[i].day = 26 + (unsigned)i;
    days[i].time_type = MYSQL_TIMESTAMP_DATE;
  }
  in[0].buffer_type = MYSQL_TYPE_LONG;
  in[0].buffer = ids;
  in[1].buffer_type = MYSQL_TYPE_STRING;
  in[1].buffer = (void *)names;
  in[1].length = lengths;
  in[1].u.indicator = marks;
  in[2].buffer_type = MYSQL_TYPE_DATE;
  in[2].buffer = days;
  show_query(m, "CREATE TEMPORARY TABLE bulk (id INT PRIMARY KEY, name VARCHAR(20) "
                "DEFAULT 'nobody', day DATE)");
  CHECK(!mysql_stmt_prepare(stmt, insert, (unsigned long)-1));
  CHECK(!mysql_stmt_attr_set(stmt, STMT_ATTR_ARRAY_SIZE, &rows));
  CHECK(!mysql_stmt_bind_param(stmt, in));
  if (mysql_stmt_execute(stmt)) {
    printf("bulk: %u %s\n", mysql_stmt_errno(stmt), mysql_stmt_error(stmt));
    exit(1);
  }
  printf("bulk %d rows\n", (int)mysql_stmt_affected_rows(stmt));

  /* The values of a row can lie beside each other. */
  struct row {
    int id;
    char name[12];
    unsigned long length;
    char mark;
  } all[] = {{11, "eleven", 6, STMT_INDICATOR_NONE},
             {12, "twelve", 6, STMT_INDICATOR_NTS},
             {13, "", 0, STMT_INDICATOR_NULL}};

  size_t step = sizeof *all;
  rows = 3;
  const char again[] = "INSERT INTO bulk (id, name) VALUES (?, ?)";
  memset(in, 0, sizeof in);
  in[0].buffer_type = MYSQL_TYPE_LONG;
  in[0].buffer = &all[0].id;
  in[1].buffer_type = MYSQL_TYPE_STRING;
  in[1].buffer = all[0].name;
  in[1].length = &all[0].length;
  in[1].u.indicator = &all[0].mark;
  CHECK(!mysql_stmt_attr_set(stmt, STMT_ATTR_ARRAY_SIZE, &rows));
  CHECK(!mysql_stmt_attr_set(stmt, STMT_ATTR_ROW_SIZE, &step));
  CHECK(!mysql_stmt_prepare(stmt, again, sizeof again - 1));
  CHECK(!mysql_stmt_bind_param(stmt, in));
  CHECK(!mysql_stmt_execute(stmt));
  printf("bulk %d rows\n", (int)mysql_stmt_affected_rows(stmt));
  show_query(m, "SELECT * FROM bulk ORDER BY id");

  rows = 0;
  unsigned int params = 1;
  long long sent = 40, got = 0;
  CHECK(!mysql_stmt_close(stmt));
  stmt = mysql_stmt_init(m);
  memset(in, 0, sizeof in);
  in[0].buffer_type = MYSQL_TYPE_LONGLONG;
  in[0].buffer = &sent;
  CHECK(!mysql_stmt_attr_set(stmt, STMT_ATTR_PREBIND_PARAMS, &params));
  CHECK(!mysql_stmt_bind_param(stmt, in));
  CHECK(!mariadb_stmt_execute_direct(stmt, "SELECT ? + 2 AS answer", (size_t)-1));
  in[0].buffer = &got;
  CHECK(!mysql_stmt_bind_result(stmt, in));
  CHECK(!mysql_stmt_fetch(stmt));
  printf("direct %s = %lld, warnings %u, more %d\n",
         mariadb_stmt_fetch_fields(stmt)[0].name, got, mysql_stmt_warning_count(stmt),
         mysql_stmt_more_results(stmt));
  CHECK(mysql_stmt_fetch(stmt) == MYSQL_NO_DATA);
  CHECK(!mysql_stmt_close(stmt));
}

static void information(MYSQL *m) {
  const char *text;
  unsigned int number;
  unsigned long bits;
  const MARIADB_CHARSET_INFO *cs;
  MARIADB_CONST_STRING attr;
  CHECK(mariadb_connection(m));
  CHECK(!mariadb_get_infov(m, MARIADB_CONNECTION_USER, &text));
  printf("user %s", text);
  CHECK(!mariadb_get_infov(m, MARIADB_CONNECTION_SERVER_TYPE, &text));
  CHECK(!strcmp(text, mysql_get_server_name(m)));
  printf(" on %s", text);
  CHECK(!mariadb_get_infov(m, MARIADB_CONNECTION_SCHEMA, &text));
  printf(" in %s", text);
  CHECK(!mariadb_get_infov(m, MARIADB_CONNECTION_SERVER_VERSION_ID, &number));
  printf(" %u", number / 100);
  CHECK(!mariadb_get_infov(m, MARIADB_CONNECTION_EXTENDED_SERVER_CAPABILITIES, &bits));
  printf(" bulk %d\n", (bits & 4) != 0);
  CHECK(!mariadb_get_infov(NULL, MARIADB_CHARSET_NAME, &cs, "latin1"));
  CHECK(!mariadb_get_info(m, MARIADB_CONNECTION_MARIADB_CHARSET_INFO, &cs));
  printf("charset %s\n", cs->csname);
  char converted[8] = "same";
  size_t from = 2, to = sizeof converted;
  int error = 99;
  MARIADB_CHARSET_INFO *latin1 = mariadb_get_charset_by_name("latin1");
  CHECK(mariadb_convert_string("\xe9", &from, latin1, converted, &to,
                               (MARIADB_CHARSET_INFO *)cs, &error) == 3);
  CHECK(!error && !from && to == 5 && !memcmp(converted, "\xc3\xa9", 3));
  CHECK(latin1->number == 8 && mariadb_get_charset_by_name("utf8mb4")->number == 45);
  CHECK(!mariadb_get_charset_by_name("unknown"));
  CHECK(mariadb_get_infov(m, (enum mariadb_value)999, &text));
  CHECK(!mysql_query(m, "SELECT CAST('[1]' AS JSON) IS NULL, "
                        "JSON_EXTRACT('{\"a\":[1]}', '$.a'), "
                        "CAST('::1' AS INET6), POINT(1, 2)") ||
        !mysql_query(m, "SELECT 1, JSON_EXTRACT('{\"a\":[1]}', '$.a'), "
                        "CAST('::1' AS INET6), POINT(1, 2)"));
  MYSQL_RES *res = mysql_store_result(m);
  for (unsigned int i = 0; i < mysql_num_fields(res); i++) {
    const MYSQL_FIELD *f = mysql_fetch_field_direct(res, i);
    if (!mariadb_field_attr(&attr, f, MARIADB_FIELD_ATTR_DATA_TYPE_NAME)) {
      printf("column %u is %.*s\n", i, (int)attr.length, attr.str);
    } else if (!mariadb_field_attr(&attr, f, MARIADB_FIELD_ATTR_FORMAT_NAME)) {
      printf("column %u has %.*s\n", i, (int)attr.length, attr.str);
    } else {
      printf("column %u is plain\n", i);
    }
  }
  mysql_free_result(res);

  unsigned char packet[] = {7, 252, 1, 2, 251, 254, 1}, *at = packet;
  unsigned long length = 0;
  CHECK(!mariadb_net_field_length(&at, packet + sizeof packet, 0, &length) &&
        length == 7);
  CHECK(mysql_net_field_length(&at) == 513);
  CHECK(mariadb_net_field_length(&at, packet + sizeof packet, 1, &length) ==
        MARIADB_LENENC_ERROR);
  CHECK(mariadb_net_field_length(&at, packet + sizeof packet, 0, &length) ==
        MARIADB_LENENC_NULL);
  CHECK(mariadb_net_field_length(&at, packet + sizeof packet, 0, &length) ==
        MARIADB_LENENC_ERROR);
}

static void connecting(void) {
  char text[500];
  MYSQL *m = mysql_init(NULL);
  bool yes = true, reconnect = false;
  char **commands = NULL;
  int count = 0;
  snprintf(text, sizeof text,
           "host=localhost;user=tester;database=test;socket=%s;reconnect=1;"
           "init_command=SET @before = 1",
           getenv("MYSQL_TEST"));
  CHECK(!mysql_optionsv(m, MYSQL_OPT_CONNECT_ATTR_ADD, "colour", "blue"));
  CHECK(!mysql_optionsv(m, MYSQL_OPT_RECONNECT, &yes));
  if (!mariadb_connect(m, text)) {
    show_error("connection string", m);
    exit(1);
  }
  show_query(m, "SELECT @before, DATABASE()");
  CHECK(!mysql_get_optionv(m, MYSQL_OPT_RECONNECT, &reconnect) && reconnect);
  CHECK(!mysql_get_optionv(m, MYSQL_INIT_COMMAND, &commands, &count) && count == 1);
  printf("command %s\n", commands[0]);
  CHECK(!mysql_get_optionv(m, MYSQL_OPT_CONNECT_ATTRS, NULL, NULL, &count) &&
        count == 1);
  char *keys[1], *values[1], **key = keys, **value = values;
  CHECK(!mysql_get_optionv(m, MYSQL_OPT_CONNECT_ATTRS, &key, &value, &count));
  printf("attribute %s=%s\n", keys[0], values[0]);
  unsigned long before = mysql_thread_id(m);
  CHECK(!mariadb_reconnect(m));
  CHECK(mysql_thread_id(m) != before);
  show_query(m, "SELECT @before, DATABASE()");
  yes = false;
  CHECK(!mysql_options(m, MYSQL_OPT_RECONNECT, &yes));
  CHECK(!mariadb_cancel(m));
  CHECK(mysql_query(m, "SELECT 1"));
  show_error("cancelled", m);
  mysql_close(m);
}

static void replica(void) {
  MYSQL *m = test_connection(0);
  const char *setup[] = {"SET binlog_format = ROW",
                         "FLUSH BINARY LOGS",
                         "CREATE OR REPLACE TABLE followed (id INT, name VARCHAR(9))",
                         "SET binlog_annotate_row_events = ON",
                         "INSERT INTO followed VALUES (1, 'one'), (2, NULL)",
                         "UPDATE followed SET name = 'two' WHERE id = 2",
                         "DELETE FROM followed WHERE id = 1",
                         "SET binlog_format = STATEMENT",
                         "SET @value = 'text'",
                         "INSERT INTO followed VALUES (3, @value)"};
  for (size_t i = 0; i < sizeof setup / sizeof *setup; i++) {
    CHECK(!mysql_query(m, setup[i]));
  }
  CHECK(!mysql_query(m, "SHOW BINARY LOG STATUS") ||
        !mysql_query(m, "SHOW MASTER STATUS"));
  MYSQL_RES *res = mysql_store_result(m);
  MYSQL_ROW row = mysql_fetch_row(res);
  char file[100];
  snprintf(file, sizeof file, "%s", row[0]);
  mysql_free_result(res);
  MARIADB_RPL *rpl = mariadb_rpl_init_ex(m, 2);
  uint32_t id = 0;
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_SERVER_ID, 77));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_FILENAME, file, strlen(file)));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_START, 4ul));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_VERIFY_CHECKSUM, 1));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_HOST, "reader"));
  CHECK(!mariadb_rpl_optionsv(rpl, MARIADB_RPL_FLAGS,
                              MARIADB_RPL_BINLOG_DUMP_NON_BLOCK |
                                  MARIADB_RPL_BINLOG_SEND_ANNOTATE_ROWS));
  CHECK(mariadb_rpl_optionsv(rpl, (enum mariadb_rpl_option)99, 1));
  printf("unknown option: %u %s\n", mariadb_rpl_errno(rpl), mariadb_rpl_error(rpl));
  CHECK(!mariadb_rpl_get_optionsv(rpl, MARIADB_RPL_SERVER_ID, &id) && id == 77);
  if (mariadb_rpl_open(rpl)) {
    printf("open: %u %s\n", mariadb_rpl_errno(rpl), mariadb_rpl_error(rpl));
    exit(1);
  }
  MARIADB_RPL_EVENT *e = NULL, *next;
  while ((next = mariadb_rpl_fetch(rpl, e))) {
    e = next;
    if (e->event_type == BINLOG_CHECKPOINT_EVENT) {
      /* The server writes it at any time. */
      continue;
    }
    printf("event %d", e->event_type);
    switch (e->event_type) {
    case ROTATE_EVENT:
      printf(" at %d", (int)e->event.rotate.position);
      break;
    case FORMAT_DESCRIPTION_EVENT:
      printf(" format %d, header %d, version %.3s", e->event.format_description.format,
             e->event.format_description.header_len,
             e->event.format_description.server_version);
      break;
    case QUERY_EVENT:
      printf(" in %.*s: %s", (int)e->event.query.database.length,
             e->event.query.database.str, e->event.query.statement.str);
      break;
    case ANNOTATE_ROWS_EVENT:
      printf(" %s", e->event.annotate_rows.statement.str);
      break;
    case TABLE_MAP_EVENT:
      printf(" %.*s.%.*s with %u columns", (int)e->event.table_map.database.length,
             e->event.table_map.database.str, (int)e->event.table_map.table.length,
             e->event.table_map.table.str, e->event.table_map.column_count);
      break;
    case WRITE_ROWS_EVENT_V1:
    case UPDATE_ROWS_EVENT_V1:
    case DELETE_ROWS_EVENT_V1:
      printf(" kind %d, %u columns, %d bytes", e->event.rows.type,
             e->event.rows.column_count, (int)e->event.rows.row_data_size);
      break;
    case GTID_EVENT:
      printf(" domain %u, server %u", e->event.gtid.domain_id, e->server_id);
      break;
    case USER_VAR_EVENT:
      printf(" %s = %.*s", e->event.uservar.name.str,
             (int)e->event.uservar.value.length, e->event.uservar.value.str);
      break;
    default:
      break;
    }
    printf("\n");
  }
  printf("end: %u %s\n", mariadb_rpl_errno(rpl), mariadb_rpl_error(rpl));
  mariadb_free_rpl_event(e);
  mariadb_rpl_close(rpl);
  mysql_close(m);
}

int main(void) {
  CHECK(!mysql_library_init(0, NULL, NULL));
  MYSQL *m = test_connection(0);
  information(m);
  bulk(m);
  mysql_close(m);
  connecting();
  nonblocking();
  m = slow_connection(CLIENT_MULTI_STATEMENTS);
  slow_results(m);
  mysql_close(m);
  /* The server keeps a large buffer after a large query, and then sends rows late. */
  m = slow_connection(0);
  slow_statements(m);
  mysql_close(m);
  commands();
  replica();
  mysql_library_end();
  printf("done\n");
  return 0;
}
