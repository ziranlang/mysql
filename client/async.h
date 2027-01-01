#ifndef ZIRAN_MYSQL_ASYNC_H
#define ZIRAN_MYSQL_ASYNC_H

/* MariaDB's nonblocking functions. NAME_start begins a call and NAME_cont goes on with
 * it. Both return the events that the call waits for, or 0 when it ended and its result
 * is in RET. The connection keeps the arguments, but not the texts that they point to:
 * these have to stay as they are until the call ends. */
#include "plugins.h"

#define MYSQL_WAIT_READ 1
#define MYSQL_WAIT_WRITE 2
#define MYSQL_WAIT_EXCEPT 4
#define MYSQL_WAIT_TIMEOUT 8

/* Let the blocking functions return when they would wait. */
static inline void zm_track(MYSQL *m, int ready) {
  if (m) {
    m->link.tracked = true;
    m->link.paused = false;
    m->link.expired =
        (ready & MYSQL_WAIT_TIMEOUT) && !(ready & (MYSQL_WAIT_READ | MYSQL_WAIT_WRITE));
  }
}

static inline int zm_untrack(MYSQL *m) {
  if (!m) {
    return 0;
  }
  m->link.tracked = m->link.expired = false;
  if (!m->link.paused) {
    return 0;
  }
  m->link.paused = false;
  return (m->link.wanted == ZM_WRITABLE ? MYSQL_WAIT_WRITE : MYSQL_WAIT_READ) |
         (m->link.patience >= 0 ? MYSQL_WAIT_TIMEOUT : 0);
}

static inline unsigned int mysql_get_timeout_value_ms(const MYSQL *m) {
  return m && m->link.patience > 0 ? (unsigned int)m->link.patience : 0;
}

static inline unsigned int mysql_get_timeout_value(const MYSQL *m) {
  return (mysql_get_timeout_value_ms(m) + 999) / 1000;
}

/* Wait for the events of a nonblocking call, at most as long as the connection wants
 * to. Returns what happened, for NAME_cont. A native program can wait with poll and
 * mysql_get_socket as well. On ZX, poll does not know the socket of a connection. */
static inline int zx_mysql_wait(MYSQL *m, int events) {
  int wanted = (events & MYSQL_WAIT_READ ? ZM_READABLE : 0) |
               (events & MYSQL_WAIT_WRITE ? ZM_WRITABLE : 0);
  int64_t limit = events & MYSQL_WAIT_TIMEOUT ? m->link.patience : -1;
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&m->link.socket), wanted, limit};
  int64_t ready = zm_host(ZM_OP_WAIT, at);
  return ready <= 0 ? MYSQL_WAIT_TIMEOUT
                    : (ready & ZM_READABLE ? MYSQL_WAIT_READ : 0) |
                          (ready & ZM_WRITABLE ? MYSQL_WAIT_WRITE : 0);
}

/* Define NAME_cont for something that belongs to a connection M. CALL is the blocking
 * function with the arguments that M keeps. */
#define ZM_CONT(name, Result, Owner, connection, call)                                 \
  static inline int name##_cont(Result *ret, Owner *own, int ready) {                  \
    MYSQL *m = connection;                                                             \
    zm_track(m, ready);                                                                \
    *ret = call;                                                                       \
    return zm_untrack(m);                                                              \
  }

/* Define both functions for a call without other arguments. */
#define ZM_PAIR(name, Result, Owner, connection)                                       \
  ZM_CONT(name, Result, Owner, connection, name(own))                                  \
  static inline int name##_start(Result *ret, Owner *own) {                            \
    return name##_cont(ret, own, 0);                                                   \
  }

/* ---- connections ---- */

ZM_CONT(mysql_real_connect, MYSQL *, MYSQL, own,
        mysql_real_connect(own, m->call.text[0], m->call.text[1], m->call.text[2],
                           m->call.text[3], m->call.port, m->call.text[4],
                           m->call.number))

static inline int mysql_real_connect_start(MYSQL **ret, MYSQL *m, const char *host,
                                           const char *user, const char *password,
                                           const char *db, unsigned int port,
                                           const char *path, unsigned long flags) {
  m->call = (ZmCall){{host, user, password, db, path}, flags, port, 0};
  return mysql_real_connect_cont(ret, m, 0);
}

ZM_CONT(mysql_change_user, bool, MYSQL, own,
        mysql_change_user(own, m->call.text[0], m->call.text[1], m->call.text[2]))

static inline int mysql_change_user_start(bool *ret, MYSQL *m, const char *user,
                                          const char *password, const char *db) {
  m->call = (ZmCall){{user, password, db}, 0, 0, 0};
  return mysql_change_user_cont(ret, m, 0);
}

/* Closing never waits. */
static inline int mysql_close_start(MYSQL *m) {
  mysql_close(m);
  return 0;
}

static inline int mysql_close_cont(MYSQL *m, int ready) {
  (void)m;
  (void)ready;
  return 0;
}

ZM_PAIR(mysql_ping, int, MYSQL, own)
ZM_PAIR(mysql_reset_connection, int, MYSQL, own)
ZM_PAIR(mysql_dump_debug_info, int, MYSQL, own)
ZM_PAIR(mysql_stat, const char *, MYSQL, own)

/* ---- queries ---- */

/* Define both functions for a call with one more argument. */
#define ZM_PAIR_TEXT(name, Result)                                                     \
  ZM_CONT(name, Result, MYSQL, own, name(own, m->call.text[0]))                        \
  static inline int name##_start(Result *ret, MYSQL *own, const char *text) {          \
    own->call = (ZmCall){{text}, 0, 0, 0};                                             \
    return name##_cont(ret, own, 0);                                                   \
  }
#define ZM_PAIR_NUMBER(name, Result, Number)                                           \
  ZM_CONT(name, Result, MYSQL, own, name(own, (Number)m->call.number))                 \
  static inline int name##_start(Result *ret, MYSQL *own, Number number) {             \
    own->call = (ZmCall){{NULL}, (unsigned long)number, 0, 0};                         \
    return name##_cont(ret, own, 0);                                                   \
  }
#define ZM_PAIR_QUERY(name)                                                            \
  ZM_CONT(name, int, MYSQL, own, name(own, m->call.text[0], m->call.number))           \
  static inline int name##_start(int *ret, MYSQL *own, const char *sql,                \
                                 unsigned long size) {                                 \
    own->call = (ZmCall){{sql}, size, 0, 0};                                           \
    return name##_cont(ret, own, 0);                                                   \
  }

ZM_PAIR_QUERY(mysql_real_query)
ZM_PAIR_QUERY(mysql_send_query)
ZM_PAIR_TEXT(mysql_query, int)
ZM_PAIR_TEXT(mysql_select_db, int)
ZM_PAIR_TEXT(mysql_set_character_set, int)
ZM_PAIR_NUMBER(mysql_shutdown, int, enum mysql_enum_shutdown_level)
ZM_PAIR_NUMBER(mysql_refresh, int, unsigned int)
ZM_PAIR_NUMBER(mysql_kill, int, unsigned long)
ZM_PAIR_NUMBER(mysql_set_server_option, int, enum enum_mysql_set_option)
ZM_PAIR_NUMBER(mysql_autocommit, bool, bool)
ZM_PAIR(mysql_commit, bool, MYSQL, own)
ZM_PAIR(mysql_rollback, bool, MYSQL, own)
ZM_PAIR(mysql_read_query_result, bool, MYSQL, own)

/* ---- results ---- */

ZM_PAIR(mysql_next_result, int, MYSQL, own)
ZM_PAIR(mysql_store_result, MYSQL_RES *, MYSQL, own)
ZM_PAIR(mysql_fetch_row, MYSQL_ROW, MYSQL_RES, own ? own->client : NULL)
ZM_PAIR_TEXT(mysql_list_dbs, MYSQL_RES *)
ZM_PAIR_TEXT(mysql_list_tables, MYSQL_RES *)
ZM_PAIR(mysql_list_processes, MYSQL_RES *, MYSQL, own)
ZM_CONT(mysql_list_fields, MYSQL_RES *, MYSQL, own,
        mysql_list_fields(own, m->call.text[0], m->call.text[1]))

static inline int mysql_list_fields_start(MYSQL_RES **ret, MYSQL *m, const char *table,
                                          const char *wild) {
  m->call = (ZmCall){{table, wild}, 0, 0, 0};
  return mysql_list_fields_cont(ret, m, 0);
}

static inline int mysql_free_result_cont(MYSQL_RES *res, int ready) {
  MYSQL *m = res ? res->client : NULL;
  zm_track(m, ready);
  mysql_free_result(res);
  return zm_untrack(m);
}

static inline int mysql_free_result_start(MYSQL_RES *res) {
  return mysql_free_result_cont(res, 0);
}

/* ---- prepared statements ---- */

ZM_CONT(mysql_stmt_prepare, int, MYSQL_STMT, own->client,
        mysql_stmt_prepare(own, own->call.text[0], own->call.number))

static inline int mysql_stmt_prepare_start(int *ret, MYSQL_STMT *stmt, const char *sql,
                                           unsigned long size) {
  stmt->call = (ZmCall){{sql}, size, 0, 0};
  return mysql_stmt_prepare_cont(ret, stmt, 0);
}

ZM_CONT(mysql_stmt_send_long_data, bool, MYSQL_STMT, own->client,
        mysql_stmt_send_long_data(own, own->call.port, own->call.text[0],
                                  own->call.number))

static inline int mysql_stmt_send_long_data_start(bool *ret, MYSQL_STMT *stmt,
                                                  unsigned int param, const char *data,
                                                  unsigned long size) {
  stmt->call = (ZmCall){{data}, size, param, 0};
  return mysql_stmt_send_long_data_cont(ret, stmt, 0);
}

ZM_PAIR(mysql_stmt_execute, int, MYSQL_STMT, own->client)
ZM_PAIR(mysql_stmt_fetch, int, MYSQL_STMT, own->client)
ZM_PAIR(mysql_stmt_store_result, int, MYSQL_STMT, own->client)
ZM_PAIR(mysql_stmt_next_result, int, MYSQL_STMT, own->client)
ZM_PAIR(mysql_stmt_reset, bool, MYSQL_STMT, own->client)
ZM_PAIR(mysql_stmt_free_result, bool, MYSQL_STMT, own->client)
ZM_PAIR(mysql_stmt_close, bool, MYSQL_STMT, own->client)
#endif
