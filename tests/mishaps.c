/* A server that never answers, and connections that end while the program uses them. */
#include "show.h"
#include <time.h>

static MYSQL *open_one(bool reconnect) {
  MYSQL *m = mysql_init(NULL);
  CHECK(!mysql_options(m, MYSQL_OPT_RECONNECT, &reconnect));
  CHECK(mysql_real_connect(m, NULL, "tester", "", "test", 0, getenv("MYSQL_TEST"), 0));
  return m;
}

static void silent(void) {
  MYSQL *m = mysql_init(NULL);
  unsigned int second = 1, port = (unsigned int)atoi(getenv("MYSQL_TEST_SILENT"));
  CHECK(!mysql_options(m, MYSQL_OPT_CONNECT_TIMEOUT, &second));
  time_t begin = time(NULL);
  CHECK(!mysql_real_connect(m, "127.0.0.1", "tester", "", "test", port, NULL, 0));
  show_error("silent server", m);
  time_t took = time(NULL) - begin;
  CHECK(took >= 1 && took < 20);
  mysql_close(m);
}

/* End the connection of M and wait until the server has forgotten it. */
static void end(MYSQL *killer, MYSQL *m) {
  char sql[120];
  unsigned long id = mysql_thread_id(m), left = 1;
  sprintf(sql, "KILL %lu", id);
  CHECK(!mysql_query(killer, sql));
  sprintf(sql, "SELECT 1 FROM information_schema.processlist WHERE id = %lu", id);
  while (left) {
    CHECK(!mysql_query(killer, sql));
    MYSQL_RES *res = mysql_store_result(killer);
    left = (unsigned long)mysql_num_rows(res);
    mysql_free_result(res);
  }
}

static void number(MYSQL *m, const char *sql) {
  if (mysql_query(m, sql)) {
    show_error(sql, m);
    return;
  }
  MYSQL_RES *res = mysql_store_result(m);
  printf("%s: %s\n", sql, shown(mysql_fetch_row(res)[0]));
  mysql_free_result(res);
}

static void execute(MYSQL_STMT *stmt, const char *label) {
  if (mysql_stmt_execute(stmt)) {
    printf("%s: %u %s %s\n", label, mysql_stmt_errno(stmt), mysql_stmt_sqlstate(stmt),
           mysql_stmt_error(stmt));
    return;
  }
  CHECK(!mysql_stmt_store_result(stmt));
  printf("%s: %lu rows\n", label, (unsigned long)mysql_stmt_num_rows(stmt));
  mysql_stmt_free_result(stmt);
}

static void prepare(MYSQL_STMT *stmt, const char *label) {
  const char sql[] = "SELECT 1 UNION SELECT 2";
  printf("%s: %d\n", label, mysql_stmt_prepare(stmt, sql, sizeof sql - 1));
}

static void lost(MYSQL *killer) {
  MYSQL *m = open_one(false);
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  prepare(stmt, "prepare");
  execute(stmt, "execute");
  end(killer, m);
  execute(stmt, "execute after the end");
  number(m, "SELECT 1");
  CHECK(mysql_ping(m));
  mysql_stmt_close(stmt);
  mysql_close(m);
}

static void found_again(MYSQL *killer) {
  MYSQL *m = open_one(true);
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  unsigned long id = mysql_thread_id(m);
  CHECK(!mysql_query(m, "SET @kept = 1"));
  prepare(stmt, "prepare");
  number(m, "SELECT @kept");
  end(killer, m);
  number(m, "SELECT @kept");
  CHECK(mysql_thread_id(m) != id);
  execute(stmt, "execute on the new connection");
  prepare(stmt, "prepare again");
  execute(stmt, "execute");
  end(killer, m);
  CHECK(!mysql_ping(m));
  end(killer, m);
  prepare(stmt, "prepare after the end");
  execute(stmt, "execute");
  number(m, "SELECT DATABASE()");
  /* What belongs to a transaction must not go on in another connection. */
  CHECK(!mysql_query(m, "BEGIN") && !mysql_query(m, "INSERT INTO shared VALUES (1)"));
  end(killer, m);
  number(m, "SELECT COUNT(*) FROM shared");
  number(m, "SELECT COUNT(*) FROM shared");
  mysql_stmt_close(stmt);
  mysql_close(m);
}

int main(void) {
  MYSQL *killer = open_one(false);
  silent();
  lost(killer);
  found_again(killer);
  mysql_close(killer);
  printf("done\n");
  return 0;
}
