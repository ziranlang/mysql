#ifndef ZIRAN_MYSQL_ENGINE_H
#define ZIRAN_MYSQL_ENGINE_H

/* Connections to a MySQL server. Included by mysql.h in a ZX image, after the functions
 * that work the same with and without a server. */

#define LIBMYSQL_VERSION "8.4.4"
#define LIBMYSQL_VERSION_ID 80404
#define MYSQL_SERVER_VERSION "8.4.4"
#define MYSQL_VERSION_ID 80404
#define MYSQL_PORT 3306

/* The flags of mysql_real_connect. */
#define CLIENT_LONG_PASSWORD 1
#define CLIENT_FOUND_ROWS 2
#define CLIENT_LONG_FLAG 4
#define CLIENT_CONNECT_WITH_DB 8
#define CLIENT_NO_SCHEMA 16
#define CLIENT_COMPRESS 32
#define CLIENT_ODBC 64
#define CLIENT_LOCAL_FILES 128
#define CLIENT_IGNORE_SPACE 256
#define CLIENT_PROTOCOL_41 512
#define CLIENT_INTERACTIVE 1024
#define CLIENT_SSL 2048
#define CLIENT_IGNORE_SIGPIPE 4096
#define CLIENT_TRANSACTIONS 8192
#define CLIENT_MULTI_STATEMENTS (1UL << 16)
#define CLIENT_MULTI_RESULTS (1UL << 17)
#define CLIENT_PS_MULTI_RESULTS (1UL << 18)
#define CLIENT_PLUGIN_AUTH (1UL << 19)
#define CLIENT_CONNECT_ATTRS (1UL << 20)
#define CLIENT_CAN_HANDLE_EXPIRED_PASSWORDS (1UL << 22)
#define CLIENT_SESSION_TRACK (1UL << 23)
#define CLIENT_OPTIONAL_RESULTSET_METADATA (1UL << 25)
#define CLIENT_ZSTD_COMPRESSION_ALGORITHM (1UL << 26)
#define CLIENT_QUERY_ATTRIBUTES (1UL << 27)
#define CLIENT_SSL_VERIFY_SERVER_CERT (1UL << 30)
#define CLIENT_REMEMBER_OPTIONS (1UL << 31)

/* What mysql_refresh does. */
#define REFRESH_GRANT 1
#define REFRESH_LOG 2
#define REFRESH_TABLES 4
#define REFRESH_STATUS 16
#define REFRESH_REPLICA 64
#define REFRESH_SOURCE 128
#define REFRESH_ERROR_LOG 256
#define REFRESH_ENGINE_LOG 512
#define REFRESH_BINARY_LOG 1024
#define REFRESH_RELAY_LOG 2048
#define REFRESH_GENERAL_LOG 4096
#define REFRESH_SLOW_LOG 8192

/* The flags of a column. */
#define NOT_NULL_FLAG 1
#define PRI_KEY_FLAG 2
#define UNIQUE_KEY_FLAG 4
#define MULTIPLE_KEY_FLAG 8
#define BLOB_FLAG 16
#define UNSIGNED_FLAG 32
#define ZEROFILL_FLAG 64
#define BINARY_FLAG 128
#define ENUM_FLAG 256
#define AUTO_INCREMENT_FLAG 512
#define TIMESTAMP_FLAG 1024
#define SET_FLAG 2048
#define NO_DEFAULT_VALUE_FLAG 4096
#define ON_UPDATE_NOW_FLAG 8192
#define NUM_FLAG 32768
#define IS_NOT_NULL(n) ((n) & NOT_NULL_FLAG)
#define IS_PRI_KEY(n) ((n) & PRI_KEY_FLAG)
#define IS_BLOB(n) ((n) & BLOB_FLAG)

enum {
  SERVER_STATUS_IN_TRANS = 1,
  SERVER_STATUS_AUTOCOMMIT = 2,
  SERVER_QUERY_NO_GOOD_INDEX_USED = 16,
  SERVER_QUERY_NO_INDEX_USED = 32,
  SERVER_STATUS_CURSOR_EXISTS = 64,
  SERVER_STATUS_LAST_ROW_SENT = 128,
  SERVER_STATUS_DB_DROPPED = 256,
  SERVER_STATUS_NO_BACKSLASH_ESCAPES = 512,
  SERVER_STATUS_METADATA_CHANGED = 1024,
  SERVER_QUERY_WAS_SLOW = 2048,
  SERVER_PS_OUT_PARAMS = 4096,
  SERVER_STATUS_IN_TRANS_READONLY = 8192,
  SERVER_SESSION_STATE_CHANGED = 16384
};

enum mysql_enum_shutdown_level {
  SHUTDOWN_DEFAULT = 0,
  SHUTDOWN_WAIT_CONNECTIONS = 1,
  SHUTDOWN_WAIT_TRANSACTIONS = 2,
  SHUTDOWN_WAIT_UPDATES = 8,
  SHUTDOWN_WAIT_ALL_BUFFERS = 16,
  SHUTDOWN_WAIT_CRITICAL_BUFFERS = 17,
  KILL_QUERY = 254,
  KILL_CONNECTION = 255
};

enum enum_mysql_set_option {
  MYSQL_OPTION_MULTI_STATEMENTS_ON,
  MYSQL_OPTION_MULTI_STATEMENTS_OFF
};

enum enum_session_state_type {
  SESSION_TRACK_SYSTEM_VARIABLES,
  SESSION_TRACK_SCHEMA,
  SESSION_TRACK_STATE_CHANGE,
  SESSION_TRACK_GTIDS,
  SESSION_TRACK_TRANSACTION_CHARACTERISTICS,
  SESSION_TRACK_TRANSACTION_STATE
};

#define SESSION_TRACK_BEGIN SESSION_TRACK_SYSTEM_VARIABLES
#define SESSION_TRACK_END SESSION_TRACK_TRANSACTION_STATE

enum connect_stage {
  CONNECT_STAGE_INVALID = 0,
  CONNECT_STAGE_NOT_STARTED,
  CONNECT_STAGE_NET_BEGIN_CONNECT,
  CONNECT_STAGE_NET_WAIT_CONNECT,
  CONNECT_STAGE_NET_COMPLETE_CONNECT,
  CONNECT_STAGE_READ_GREETING,
  CONNECT_STAGE_PARSE_HANDSHAKE,
  CONNECT_STAGE_ESTABLISH_SSL,
  CONNECT_STAGE_AUTHENTICATE,
  CONNECT_STAGE_AUTH_BEGIN,
  CONNECT_STAGE_AUTH_RUN_FIRST_AUTHENTICATE_USER,
  CONNECT_STAGE_AUTH_HANDLE_FIRST_AUTHENTICATE_USER,
  CONNECT_STAGE_AUTH_READ_CHANGE_USER_RESULT,
  CONNECT_STAGE_AUTH_HANDLE_CHANGE_USER_REQUEST,
  CONNECT_STAGE_AUTH_RUN_SECOND_AUTHENTICATE_USER,
  CONNECT_STAGE_AUTH_INIT_MULTI_AUTH,
  CONNECT_STAGE_AUTH_FINISH_AUTH,
  CONNECT_STAGE_AUTH_HANDLE_SECOND_AUTHENTICATE_USER,
  CONNECT_STAGE_AUTH_DO_MULTI_PLUGIN_AUTH,
  CONNECT_STAGE_AUTH_HANDLE_MULTI_AUTH_RESPONSE,
  CONNECT_STAGE_PREP_SELECT_DATABASE,
  CONNECT_STAGE_PREP_INIT_COMMANDS,
  CONNECT_STAGE_SEND_ONE_INIT_COMMAND,
  CONNECT_STAGE_COMPLETE
};

#define MYSQL_NO_DATA 100
#define MYSQL_DATA_TRUNCATED 101
#define MYSQL_RPL_GTID (1 << 16)
#define MYSQL_RPL_SKIP_HEARTBEAT (1 << 17)
#define MYSQL_RPL_SKIP_TAGGED_GTIDS (1 << 2)

enum enum_mysql_timestamp_type {
  MYSQL_TIMESTAMP_NONE = -2,
  MYSQL_TIMESTAMP_ERROR = -1,
  MYSQL_TIMESTAMP_DATE = 0,
  MYSQL_TIMESTAMP_DATETIME = 1,
  MYSQL_TIMESTAMP_TIME = 2,
  MYSQL_TIMESTAMP_DATETIME_TZ = 3
};

typedef struct MYSQL_TIME {
  unsigned int year, month, day, hour, minute, second;
  unsigned long second_part;
  bool neg;
  enum enum_mysql_timestamp_type time_type;
  int time_zone_displacement;
} MYSQL_TIME;

/* The functions of a MYSQL_BIND are for the library only. */
typedef struct MYSQL_BIND {
  unsigned long *length;
  bool *is_null;
  void *buffer;
  bool *error;
  unsigned char *row_ptr;
  void *store_param_func, *fetch_result, *skip_result;
  unsigned long buffer_length, offset, length_value;
  unsigned int param_number, pack_length;
  enum enum_field_types buffer_type;
  bool error_value, is_unsigned, long_data_used, is_null_value;
  void *extension;
} MYSQL_BIND;

typedef struct MYSQL_RPL {
  size_t file_name_length;
  const char *file_name;
  uint64_t start_position;
  unsigned int server_id, flags;
  size_t gtid_set_encoded_size;
  void (*fix_gtid_set)(struct MYSQL_RPL *rpl, unsigned char *packet_gtid_set);
  void *gtid_set_arg;
  unsigned long size;
  const unsigned char *buffer;
} MYSQL_RPL;

/* The provider reads and writes these records in place. */
#define ZM_LAYOUT(name, record, own)                                                   \
  typedef char zx_mysql_layout_##name[sizeof(record) == sizeof(own) ? 1 : -1];
ZM_LAYOUT(bind, MYSQL_BIND, ZmBind)
ZM_LAYOUT(time, MYSQL_TIME, ZmTime)
ZM_LAYOUT(field, MYSQL_FIELD, ZmField)
ZM_LAYOUT(rows, MYSQL_ROWS, ZmRow)
ZM_LAYOUT(data, MYSQL_DATA, ZmData)
ZM_LAYOUT(log, MYSQL_RPL, ZmReplication)
ZM_LAYOUT(charset, MY_CHARSET_INFO, ZmCharset)
#undef ZM_LAYOUT

#define ZM_AT(p) ((int64_t)(uintptr_t)(p))
#define ZM_POINTER(type, slot) ((type)(uintptr_t)(slot))

static inline int64_t zx_mysql_call(int operation, int64_t *at) {
  zx_value args[2] = {zxv_number(operation), zxv_number((double)(uintptr_t)at)};
  zxv_call(zxv_native("mysql.engine"), zxv_array_from(args, 2));
  return at[0];
}

/* An operation of a connection, which writes its state into the MYSQL. */
static inline int64_t zx_mysql_run(MYSQL *m, int operation, int64_t *at) {
  at[0] = ZM_AT(m);
  zx_mysql_call(operation, at);
  m->info = m->has_info ? m->info_text : NULL;
  return at[0];
}

static inline int64_t zx_mysql_number(MYSQL *m, int function, int64_t value) {
  int64_t at[ZM_SLOTS] = {0, function, value};
  return zx_mysql_run(m, ZM_OP_NUMBER, at);
}

/* ---- the live part of functions that also work without a server ---- */

static int zx_mysql_live_option(MYSQL *m, enum mysql_option opt, const void *first,
                                const void *second) {
  int64_t at[ZM_SLOTS] = {0, opt, ZM_AT(first), ZM_AT(second)};
  return (int)zx_mysql_run(m, ZM_OP_OPTION, at);
}

static int zx_mysql_live_get_option(MYSQL *m, enum mysql_option opt, void *out) {
  int64_t at[ZM_SLOTS] = {ZM_AT(m), opt, 0, 0, 1};
  if (zx_mysql_call(ZM_OP_OPTION, at)) {
    return 1;
  }
  switch (zx_mysql_type_of(opt)) {
  case ZX_MYSQL_TEXT: {
    char **own = &m->settings[opt].text, *text = ZM_POINTER(char *, at[1]);
    if (*own && text && !strcmp(*own, text)) {
      free(text);
    } else {
      free(*own);
      *own = text;
    }
    *(char **)out = *own;
    break;
  }
  case ZX_MYSQL_UINT:
    *(unsigned int *)out = (unsigned int)at[1];
    break;
  case ZX_MYSQL_BOOL:
    *(bool *)out = at[1] != 0;
    break;
  default:
    *(unsigned long *)out = (unsigned long)at[1];
  }
  return 0;
}

static const MY_CHARSET_INFO *zx_mysql_live_charset(MYSQL *m) {
  int64_t at[ZM_SLOTS] = {ZM_AT(m), ZM_AT(&m->charset_info)};
  void *texts = ZM_POINTER(void *, zx_mysql_call(ZM_OP_CHARSET, at));
  free(m->charset_texts);
  m->charset_texts = texts;
  return m->charset_info.csname ? &m->charset_info : NULL;
}

static int zx_mysql_live_set_charset(MYSQL *m, const char *name) {
  return (int)zx_mysql_number(m, ZM_mysql_set_character_set, ZM_AT(name));
}

static unsigned long zx_mysql_live_escape(MYSQL *m, char *to, const char *from,
                                          unsigned long length, char quote) {
  int64_t at[ZM_SLOTS] = {0, ZM_AT(to), ZM_AT(from), (int64_t)length, quote};
  return (unsigned long)zx_mysql_run(m, ZM_OP_ESCAPE, at);
}

static int zx_mysql_live_statement(MYSQL_STMT *stmt, int function, int64_t first,
                                   int64_t second) {
  int64_t at[ZM_SLOTS] = {ZM_AT(stmt), function, first, second};
  int status = (int)zx_mysql_call(ZM_OP_STATEMENT, at);
  if (stmt->client) {
    stmt->client->info = stmt->client->has_info ? stmt->client->info_text : NULL;
  }
  return status;
}

/* Some calls close the statements of a connection. */
static void zx_mysql_statements(MYSQL *m, const char *function) {
  for (MYSQL_STMT *stmt = m->statements, *next; stmt; stmt = next) {
    next = stmt->next;
    if (!stmt->live) {
      if (function) {
        zx_mysql_detach(stmt, function);
      }
    } else if (zx_mysql_live_statement(stmt, ZM_mysql_stmt_sync, 0, 0)) {
      zx_mysql_detach(stmt, NULL);
    }
  }
}

static void zx_mysql_live_close(MYSQL *m) {
  int64_t at[ZM_SLOTS] = {ZM_AT(m)};
  if (m->result) {
    m->result->handle = NULL;
    m->result = NULL;
  }
  zx_mysql_call(ZM_OP_CLOSE, at);
  zx_mysql_statements(m, NULL);
  free(m->details);
  free(m->charset_texts);
  free(m->track);
  free(m->packet);
  free(m->stat);
  free(m->cipher);
}

/* ---- callbacks ---- */

static void zx_mysql_event(double address) {
  int64_t *at = ZM_POINTER(int64_t *, address);
  MYSQL *m = ZM_POINTER(MYSQL *, at[0]);
  void *file;
  MYSQL_RPL *rpl;
  switch (at[1]) {
  case ZM_EVENT_INFILE_OPEN:
    file = NULL;
    at[2] = m->infile.open(&file, ZM_POINTER(const char *, at[2]), m->infile.data);
    at[3] = ZM_AT(file);
    break;
  case ZM_EVENT_INFILE_READ:
    at[2] = m->infile.read(ZM_POINTER(void *, at[2]), ZM_POINTER(char *, at[3]),
                           (unsigned int)at[4]);
    break;
  case ZM_EVENT_INFILE_CLOSE:
    m->infile.close(ZM_POINTER(void *, at[2]));
    break;
  case ZM_EVENT_INFILE_ERROR:
    at[2] = m->infile.error(ZM_POINTER(void *, at[2]), ZM_POINTER(char *, at[3]),
                            (unsigned int)at[4]);
    break;
  case ZM_EVENT_GTIDS:
    rpl = ZM_POINTER(MYSQL_RPL *, at[3]);
    rpl->fix_gtid_set(rpl, ZM_POINTER(unsigned char *, at[2]));
    break;
  }
}

/* ---- connections ---- */

/* The texts of the connection, which can change when it opens or changes its user. */
static void zx_mysql_details(MYSQL *m) {
  ZmDetails d = {0};
  int64_t at[ZM_SLOTS] = {ZM_AT(m), ZM_AT(&d)};
  void *block = ZM_POINTER(void *, zx_mysql_call(ZM_OP_DETAILS, at));
  free(m->details);
  m->details = block;
  m->server_version = ZM_POINTER(char *, d.server_version);
  m->host_info = ZM_POINTER(char *, d.host_info);
  m->host = ZM_POINTER(char *, d.host);
  m->user = ZM_POINTER(char *, d.user);
  m->passwd = ZM_POINTER(char *, d.passwd);
  m->unix_socket = ZM_POINTER(char *, d.unix_socket);
  m->db = ZM_POINTER(char *, d.db);
  m->port = d.port;
}

/* Make the library's part of a MYSQL and give it the options so far. */
static int zx_mysql_start(MYSQL *m) {
  static const struct zx_mysql_live live = {
      zx_mysql_live_option,      zx_mysql_live_get_option, zx_mysql_live_charset,
      zx_mysql_live_set_charset, zx_mysql_live_escape,     zx_mysql_live_close,
      zx_mysql_live_statement};
  if (m->live) {
    return 0;
  }
  int64_t at[ZM_SLOTS] = {0};
  int refused = -1;
  m->run = zxv_callback(zx_mysql_event);
  zx_mysql_run(m, ZM_OP_START, at);
  m->live = &live;
  for (int i = 0; i <= MYSQL_OPT_TLS_SNI_SERVERNAME; ++i) {
    enum mysql_option opt = (enum mysql_option)i;
    const zx_mysql_setting *s = &m->settings[i];
    bool text = zx_mysql_type_of(opt) == ZX_MYSQL_TEXT;
    if ((m->chosen >> i & 1) &&
        mysql_options(m, opt, text ? (const void *)s->text : (const void *)s)) {
      refused = i;
    }
  }
  for (zx_mysql_later *l = m->later; l; l = l->next) {
    if (l->option == MYSQL_INIT_COMMAND
            ? mysql_options(m, l->option, l->text)
            : mysql_options4(m, l->option, &l->factor, l->text)) {
      refused = l->option;
    }
  }
  for (zx_mysql_attribute *a = m->attributes; a; a = a->next) {
    if (mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, a->key, a->value)) {
      refused = MYSQL_OPT_CONNECT_ATTR_ADD;
    }
  }
  if (refused < 0) {
    return 0;
  }
  zx_mysql_fail(m, 2000);
  snprintf(m->error_text, sizeof m->error_text,
           "The value of connection option %d is not valid", refused);
  return 1;
}

static inline int64_t zx_mysql_connect(MYSQL *m, int function, const char *host,
                                       const char *user, const char *passwd,
                                       const char *db, unsigned int port,
                                       const char *socket, unsigned long flags) {
  int64_t at[ZM_SLOTS] = {0,           function,      ZM_AT(host),
                          ZM_AT(user), ZM_AT(passwd), ZM_AT(db),
                          port,        ZM_AT(socket), (int64_t)flags};
  int64_t status = zx_mysql_run(m, ZM_OP_CONNECT, at);
  zx_mysql_details(m);
  return status;
}

static inline MYSQL *mysql_real_connect(MYSQL *mysql, const char *host,
                                        const char *user, const char *passwd,
                                        const char *db, unsigned int port,
                                        const char *unix_socket,
                                        unsigned long clientflag) {
  if (zx_mysql_start(mysql) ||
      !zx_mysql_connect(mysql, ZM_mysql_real_connect, host, user, passwd, db, port,
                        unix_socket, clientflag)) {
    return NULL;
  }
  return mysql;
}

static inline MYSQL *mysql_real_connect_dns_srv(MYSQL *mysql, const char *dns_srv_name,
                                                const char *user, const char *passwd,
                                                const char *db,
                                                unsigned long client_flag) {
  if (zx_mysql_start(mysql) ||
      !zx_mysql_connect(mysql, ZM_mysql_real_connect_dns_srv, dns_srv_name, user,
                        passwd, db, 0, NULL, client_flag)) {
    return NULL;
  }
  return mysql;
}

static inline enum net_async_status
mysql_real_connect_nonblocking(MYSQL *mysql, const char *host, const char *user,
                               const char *passwd, const char *db, unsigned int port,
                               const char *unix_socket, unsigned long clientflag) {
  if (zx_mysql_start(mysql)) {
    return NET_ASYNC_ERROR;
  }
  return (enum net_async_status)zx_mysql_connect(
      mysql, ZM_mysql_real_connect_nonblocking, host, user, passwd, db, port,
      unix_socket, clientflag);
}

static inline enum connect_stage mysql_get_connect_nonblocking_stage(MYSQL *mysql) {
  zx_mysql_start(mysql);
  return (enum connect_stage)zx_mysql_number(mysql,
                                             ZM_mysql_get_connect_nonblocking_stage, 0);
}

static inline bool mysql_change_user(MYSQL *mysql, const char *user, const char *passwd,
                                     const char *db) {
  zx_mysql_start(mysql);
  bool failed = zx_mysql_connect(mysql, ZM_mysql_change_user, NULL, user, passwd, db, 0,
                                 NULL, 0) != 0;
  zx_mysql_statements(mysql, "mysql_change_user");
  return failed;
}

static inline int mysql_reset_connection(MYSQL *mysql) {
  zx_mysql_start(mysql);
  int failed = (int)zx_mysql_number(mysql, ZM_mysql_reset_connection, 0);
  if (!failed) {
    zx_mysql_statements(mysql, "mysql_reset_connection");
  }
  return failed;
}

static inline enum net_async_status mysql_reset_connection_nonblocking(MYSQL *mysql) {
  zx_mysql_start(mysql);
  enum net_async_status status = (enum net_async_status)zx_mysql_number(
      mysql, ZM_mysql_reset_connection_nonblocking, 0);
  if (status == NET_ASYNC_COMPLETE) {
    zx_mysql_statements(mysql, "mysql_reset_connection");
  }
  return status;
}

static inline int mysql_ping(MYSQL *mysql) {
  zx_mysql_start(mysql);
  int failed = (int)zx_mysql_number(mysql, ZM_mysql_ping, 0);
  /* This can connect again. */
  zx_mysql_details(mysql);
  zx_mysql_statements(mysql, NULL);
  return failed;
}

static inline int mysql_select_db(MYSQL *mysql, const char *db) {
  zx_mysql_start(mysql);
  int failed = (int)zx_mysql_number(mysql, ZM_mysql_select_db, ZM_AT(db));
  zx_mysql_details(mysql);
  return failed;
}

/* Functions of a connection that take nothing else, or one number. */
#define ZM_FUNCTION(type, name)                                                        \
  static inline type name(MYSQL *mysql) {                                              \
    zx_mysql_start(mysql);                                                             \
    return (type)zx_mysql_number(mysql, ZM_##name, 0);                                 \
  }
#define ZM_FUNCTION_OF(type, name, argument)                                           \
  static inline type name(MYSQL *mysql, argument value) {                              \
    zx_mysql_start(mysql);                                                             \
    return (type)zx_mysql_number(mysql, ZM_##name, (int64_t)value);                    \
  }
ZM_FUNCTION(bool, mysql_commit)
ZM_FUNCTION(bool, mysql_rollback)
ZM_FUNCTION(int, mysql_next_result)
ZM_FUNCTION(enum net_async_status, mysql_next_result_nonblocking)
ZM_FUNCTION(bool, mysql_read_query_result)
ZM_FUNCTION(int, mysql_dump_debug_info)
ZM_FUNCTION(bool, mysql_get_ssl_session_reused)
ZM_FUNCTION_OF(bool, mysql_autocommit, bool)
ZM_FUNCTION_OF(int, mysql_kill, unsigned long)
ZM_FUNCTION_OF(int, mysql_refresh, unsigned int)
ZM_FUNCTION_OF(int, mysql_shutdown, enum mysql_enum_shutdown_level)
ZM_FUNCTION_OF(int, mysql_set_server_option, enum enum_mysql_set_option)
#undef ZM_FUNCTION
#undef ZM_FUNCTION_OF

static inline bool mysql_ssl_set(MYSQL *mysql, const char *key, const char *cert,
                                 const char *ca, const char *capath,
                                 const char *cipher) {
  zx_mysql_start(mysql);
  int64_t at[ZM_SLOTS] = {0,         ZM_AT(key),    ZM_AT(cert),
                          ZM_AT(ca), ZM_AT(capath), ZM_AT(cipher)};
  return zx_mysql_run(mysql, ZM_OP_SSL_SET, at) != 0;
}

/* A text of a connection, which lasts until the same call gives another one. */
static inline char *zx_mysql_borrow(MYSQL *m, int function, char **own) {
  int64_t at[ZM_SLOTS] = {0, function};
  zx_mysql_start(m);
  char *text = ZM_POINTER(char *, zx_mysql_run(m, ZM_OP_TEXT, at));
  free(*own);
  return *own = text;
}

static inline const char *mysql_stat(MYSQL *mysql) {
  return zx_mysql_borrow(mysql, ZM_mysql_stat, &mysql->stat);
}

static inline const char *mysql_get_ssl_cipher(MYSQL *mysql) {
  return zx_mysql_borrow(mysql, ZM_mysql_get_ssl_cipher, &mysql->cipher);
}

static inline void *mysql_get_ssl_session_data(MYSQL *mysql, unsigned int n_ticket,
                                               unsigned int *out_len) {
  int64_t at[ZM_SLOTS] = {0, 0, n_ticket};
  zx_mysql_start(mysql);
  void *data = ZM_POINTER(void *, zx_mysql_run(mysql, ZM_OP_TICKET, at));
  if (data && out_len) {
    *out_len = (unsigned int)at[1];
  }
  return data;
}

static inline bool mysql_free_ssl_session_data(MYSQL *mysql, void *data) {
  int64_t at[ZM_SLOTS] = {0, 1, ZM_AT(data)};
  zx_mysql_start(mysql);
  return zx_mysql_run(mysql, ZM_OP_TICKET, at) != 0;
}

/* ---- queries ---- */

static inline int64_t zx_mysql_query(MYSQL *m, int function, const char *query,
                                     unsigned long length) {
  int64_t at[ZM_SLOTS] = {0, function, ZM_AT(query), (int64_t)length};
  zx_mysql_start(m);
  return zx_mysql_run(m, ZM_OP_NUMBER, at);
}

static inline int mysql_real_query(MYSQL *mysql, const char *q, unsigned long length) {
  return (int)zx_mysql_query(mysql, ZM_mysql_real_query, q, length);
}

static inline int mysql_query(MYSQL *mysql, const char *q) {
  return mysql_real_query(mysql, q, strlen(q));
}

static inline int mysql_send_query(MYSQL *mysql, const char *q, unsigned long length) {
  return (int)zx_mysql_query(mysql, ZM_mysql_send_query, q, length);
}

static inline enum net_async_status
mysql_real_query_nonblocking(MYSQL *mysql, const char *query, unsigned long length) {
  return (enum net_async_status)zx_mysql_query(mysql, ZM_mysql_real_query_nonblocking,
                                               query, length);
}

static inline enum net_async_status
mysql_send_query_nonblocking(MYSQL *mysql, const char *query, unsigned long length) {
  return (enum net_async_status)zx_mysql_query(mysql, ZM_mysql_send_query_nonblocking,
                                               query, length);
}

static inline bool mysql_bind_param(MYSQL *mysql, unsigned n_params, MYSQL_BIND *binds,
                                    const char **names) {
  int64_t at[ZM_SLOTS] = {0, n_params, ZM_AT(binds), ZM_AT(names)};
  zx_mysql_start(mysql);
  return zx_mysql_run(mysql, ZM_OP_ATTRIBUTES, at) != 0;
}

static inline int mysql_session_track_get_next(MYSQL *mysql,
                                               enum enum_session_state_type type,
                                               const char **data, size_t *length);

static inline int zx_mysql_track(MYSQL *m, bool first,
                                 enum enum_session_state_type type, const char **data,
                                 size_t *length) {
  int64_t at[ZM_SLOTS] = {0, first, type};
  zx_mysql_start(m);
  int status = (int)zx_mysql_run(m, ZM_OP_TRACK, at);
  free(m->track);
  m->track = ZM_POINTER(void *, at[1]);
  if (data) {
    *data = m->track;
  }
  if (length) {
    *length = (size_t)at[2];
  }
  return status;
}

static inline int mysql_session_track_get_first(MYSQL *mysql,
                                                enum enum_session_state_type type,
                                                const char **data, size_t *length) {
  return zx_mysql_track(mysql, true, type, data, length);
}

static inline int mysql_session_track_get_next(MYSQL *mysql,
                                               enum enum_session_state_type type,
                                               const char **data, size_t *length) {
  return zx_mysql_track(mysql, false, type, data, length);
}

static inline void mysql_set_local_infile_handler(
    MYSQL *mysql, int (*local_infile_init)(void **, const char *, void *),
    int (*local_infile_read)(void *, char *, unsigned int),
    void (*local_infile_end)(void *),
    int (*local_infile_error)(void *, char *, unsigned int), void *userdata) {
  int64_t at[ZM_SLOTS] = {0, 1};
  zx_mysql_start(mysql);
  mysql->infile.open = local_infile_init;
  mysql->infile.read = local_infile_read;
  mysql->infile.close = local_infile_end;
  mysql->infile.error = local_infile_error;
  mysql->infile.data = userdata;
  zx_mysql_run(mysql, ZM_OP_INFILE, at);
}

static inline void mysql_set_local_infile_default(MYSQL *mysql) {
  int64_t at[ZM_SLOTS] = {0, 0};
  zx_mysql_start(mysql);
  zx_mysql_run(mysql, ZM_OP_INFILE, at);
}

/* ---- results ---- */

/* Take over a record of the provider. */
static inline MYSQL_RES *zx_mysql_result(MYSQL *m, const int64_t *at) {
  ZmResult *in = ZM_POINTER(ZmResult *, at[1]);
  MYSQL_RES *res = in ? calloc(1, sizeof(MYSQL_RES)) : NULL;
  unsigned long *lengths =
      res ? calloc(in->field_count + 1, sizeof(unsigned long)) : NULL;
  if (!lengths) {
    if (m && (in || at[2])) {
      zx_mysql_fail(m, 2008);
    }
    if (in) {
      free(ZM_POINTER(void *, in->block));
    }
    free(in);
    free(res);
    return NULL;
  }
  res->owned = true;
  res->block = ZM_POINTER(void *, in->block);
  res->lengths = lengths;
  res->row_count = in->row_count;
  res->fields = ZM_POINTER(MYSQL_FIELD *, in->fields);
  res->data = ZM_POINTER(MYSQL_DATA *, in->data);
  res->data_cursor = res->data ? res->data->data : NULL;
  res->field_count = in->field_count;
  res->eof = in->eof != 0;
  res->metadata = (enum enum_resultset_metadata)in->metadata;
  free(in);
  return res;
}

static inline MYSQL_RES *zx_mysql_result_of(MYSQL *m, int function, const char *first,
                                            const char *second) {
  int64_t at[ZM_SLOTS] = {0, function, ZM_AT(first), ZM_AT(second)};
  zx_mysql_start(m);
  zx_mysql_run(m, ZM_OP_RESULT, at);
  return zx_mysql_result(m, at);
}

static inline MYSQL_RES *mysql_store_result(MYSQL *mysql) {
  return zx_mysql_result_of(mysql, ZM_mysql_store_result, NULL, NULL);
}

static inline enum net_async_status mysql_store_result_nonblocking(MYSQL *mysql,
                                                                   MYSQL_RES **result) {
  int64_t at[ZM_SLOTS] = {0, ZM_mysql_store_result_nonblocking};
  zx_mysql_start(mysql);
  zx_mysql_run(mysql, ZM_OP_RESULT, at);
  if (at[0] != NET_ASYNC_NOT_READY) {
    *result = zx_mysql_result(mysql, at);
  }
  return (enum net_async_status)at[0];
}

static inline MYSQL_RES *mysql_list_dbs(MYSQL *mysql, const char *wild) {
  return zx_mysql_result_of(mysql, ZM_mysql_list_dbs, wild, NULL);
}

static inline MYSQL_RES *mysql_list_tables(MYSQL *mysql, const char *wild) {
  return zx_mysql_result_of(mysql, ZM_mysql_list_tables, wild, NULL);
}

static inline MYSQL_RES *mysql_list_fields(MYSQL *mysql, const char *table,
                                           const char *wild) {
  return zx_mysql_result_of(mysql, ZM_mysql_list_fields, table, wild);
}

static inline MYSQL_RES *mysql_list_processes(MYSQL *mysql) {
  return zx_mysql_result_of(mysql, ZM_mysql_list_processes, NULL, NULL);
}

/* The next row of mysql_use_result. The row before it ends. */
static enum net_async_status zx_mysql_fetch(MYSQL_RES *res, bool nonblocking) {
  MYSQL *m = res->handle;
  int64_t at[ZM_SLOTS] = {0, nonblocking};
  enum net_async_status status = NET_ASYNC_COMPLETE;
  if (m) {
    status = (enum net_async_status)zx_mysql_run(m, ZM_OP_FETCH, at);
  }
  if (status == NET_ASYNC_NOT_READY) {
    return status;
  }
  free(res->current_row);
  res->current_row = m ? ZM_POINTER(MYSQL_ROW, at[1]) : NULL;
  if (res->current_row) {
    ++res->row_count;
  } else {
    if (m) {
      m->result = NULL;
      res->handle = NULL;
    }
    res->eof = true;
  }
  return status;
}

static enum net_async_status zx_mysql_release(MYSQL_RES *res, bool nonblocking) {
  int64_t at[ZM_SLOTS] = {0, nonblocking};
  MYSQL *m = res->handle;
  if (m && zx_mysql_run(m, ZM_OP_DROP_RESULT, at) == NET_ASYNC_NOT_READY) {
    return NET_ASYNC_NOT_READY;
  }
  if (m) {
    m->result = NULL;
  }
  res->handle = NULL;
  res->release = NULL;
  free(res->current_row);
  res->current_row = NULL;
  return NET_ASYNC_COMPLETE;
}

static inline MYSQL_RES *mysql_use_result(MYSQL *mysql) {
  MYSQL_RES *res = zx_mysql_result_of(mysql, ZM_mysql_use_result, NULL, NULL);
  if (res) {
    res->fetch = zx_mysql_fetch;
    res->release = zx_mysql_release;
    res->handle = mysql;
    mysql->result = res;
  }
  return res;
}

/* ---- binary log ---- */

static inline int64_t zx_mysql_log(MYSQL *m, int function, MYSQL_RPL *rpl) {
  int64_t at[ZM_SLOTS] = {0, function, ZM_AT(rpl), rpl->fix_gtid_set != NULL};
  zx_mysql_start(m);
  int64_t status = zx_mysql_run(m, ZM_OP_BINLOG, at);
  free(m->packet);
  m->packet = ZM_POINTER(void *, at[1]);
  return status;
}

static inline int mysql_binlog_open(MYSQL *mysql, MYSQL_RPL *rpl) {
  return (int)zx_mysql_log(mysql, ZM_mysql_binlog_open, rpl);
}

static inline int mysql_binlog_fetch(MYSQL *mysql, MYSQL_RPL *rpl) {
  return (int)zx_mysql_log(mysql, ZM_mysql_binlog_fetch, rpl);
}

static inline void mysql_binlog_close(MYSQL *mysql, MYSQL_RPL *rpl) {
  zx_mysql_log(mysql, ZM_mysql_binlog_close, rpl);
}

/* ---- statements ---- */

/* Prepare a statement, or without QUERY only make the library's part of it. */
static inline int zx_mysql_attach(MYSQL_STMT *stmt, const char *query,
                                  unsigned long length) {
  if (!stmt->live) {
    if (!stmt->client) {
      return zx_mysql_stmt_fail(stmt, 2013);
    }
    zx_mysql_start(stmt->client);
    stmt->live = stmt->client->live;
  }
  int64_t at[ZM_SLOTS] = {ZM_AT(stmt->client),
                          ZM_AT(stmt),
                          ZM_AT(query),
                          (int64_t)length,
                          stmt->update_max_length,
                          (int64_t)stmt->cursor_type,
                          (int64_t)stmt->prefetch_rows};
  return (int)zx_mysql_call(ZM_OP_PREPARE, at);
}

static inline int mysql_stmt_prepare(MYSQL_STMT *stmt, const char *query,
                                     unsigned long length) {
  return zx_mysql_attach(stmt, query, length);
}

/* Whether a statement cannot reach the library. */
static inline bool zx_mysql_detached(MYSQL_STMT *stmt) {
  return !stmt->live && zx_mysql_attach(stmt, NULL, 0);
}

static inline int zx_mysql_step(MYSQL_STMT *stmt, int function) {
  return zx_mysql_detached(stmt) ? 1 : zx_mysql_live_statement(stmt, function, 0, 0);
}

static inline int zx_mysql_bind(MYSQL_STMT *stmt, int function, MYSQL_BIND *binds,
                                int64_t first, int64_t second) {
  int64_t at[ZM_SLOTS] = {ZM_AT(stmt), function, ZM_AT(binds), first, second};
  return zx_mysql_detached(stmt) ? 1 : (int)zx_mysql_call(ZM_OP_BIND, at);
}

static inline bool mysql_stmt_bind_param(MYSQL_STMT *stmt, MYSQL_BIND *bnd) {
  return zx_mysql_bind(stmt, ZM_mysql_stmt_bind_param, bnd, 0, 0) != 0;
}

static inline bool mysql_stmt_bind_named_param(MYSQL_STMT *stmt, MYSQL_BIND *binds,
                                               unsigned n_params, const char **names) {
  return zx_mysql_bind(stmt, ZM_mysql_stmt_bind_named_param, binds, n_params,
                       ZM_AT(names)) != 0;
}

static inline bool mysql_stmt_bind_result(MYSQL_STMT *stmt, MYSQL_BIND *bnd) {
  return zx_mysql_bind(stmt, ZM_mysql_stmt_bind_result, bnd, 0, 0) != 0;
}

static inline int mysql_stmt_fetch_column(MYSQL_STMT *stmt, MYSQL_BIND *bind_arg,
                                          unsigned int column, unsigned long offset) {
  return zx_mysql_bind(stmt, ZM_mysql_stmt_fetch_column, bind_arg, column,
                       (int64_t)offset);
}

static inline bool mysql_stmt_send_long_data(MYSQL_STMT *stmt,
                                             unsigned int param_number,
                                             const char *data, unsigned long length) {
  int64_t at[ZM_SLOTS] = {ZM_AT(stmt), param_number, ZM_AT(data), (int64_t)length};
  return zx_mysql_detached(stmt) || zx_mysql_call(ZM_OP_SEND, at) != 0;
}

static inline int mysql_stmt_execute(MYSQL_STMT *stmt) {
  return zx_mysql_step(stmt, ZM_mysql_stmt_execute);
}

static inline int mysql_stmt_fetch(MYSQL_STMT *stmt) {
  return zx_mysql_step(stmt, ZM_mysql_stmt_fetch);
}

static inline int mysql_stmt_next_result(MYSQL_STMT *stmt) {
  return zx_mysql_step(stmt, ZM_mysql_stmt_next_result);
}

static inline bool mysql_stmt_free_result(MYSQL_STMT *stmt) {
  return stmt->live &&
         zx_mysql_live_statement(stmt, ZM_mysql_stmt_free_result, 0, 0) != 0;
}

static inline int mysql_stmt_store_result(MYSQL_STMT *stmt) {
  if (stmt->live && !stmt->field_count) {
    return 0;
  }
  int status = zx_mysql_step(stmt, ZM_mysql_stmt_store_result);
  /* Results of mysql_stmt_result_metadata show the longest values from now on. */
  for (MYSQL_RES *res = stmt->metadata; res && !status && stmt->update_max_length;
       res = res->sibling) {
    if (res->field_count == stmt->field_count) {
      int64_t at[ZM_SLOTS] = {ZM_AT(stmt), ZM_AT(res->lengths), res->field_count};
      zx_mysql_call(ZM_OP_LENGTHS, at);
      for (unsigned int i = 0; i < res->field_count; ++i) {
        res->fields[i].max_length = res->lengths[i];
      }
    }
  }
  return status;
}

static enum net_async_status zx_mysql_unlink(MYSQL_RES *res, bool nonblocking) {
  (void)nonblocking;
  if (res->statement) {
    MYSQL_RES **at = &res->statement->metadata;
    while (*at && *at != res) {
      at = &(*at)->sibling;
    }
    if (*at) {
      *at = res->sibling;
    }
  }
  res->release = NULL;
  return NET_ASYNC_COMPLETE;
}

static inline MYSQL_RES *mysql_stmt_result_metadata(MYSQL_STMT *stmt) {
  int64_t at[ZM_SLOTS] = {ZM_AT(stmt)};
  if (!stmt->live || !stmt->field_count) {
    return NULL;
  }
  zx_mysql_call(ZM_OP_METADATA, at);
  MYSQL_RES *res = zx_mysql_result(NULL, at);
  if (res) {
    res->statement = stmt;
    res->sibling = stmt->metadata;
    res->release = zx_mysql_unlink;
    stmt->metadata = res;
  }
  return res;
}

/* The server does not describe parameters, so the library has nothing to return. */
static inline MYSQL_RES *mysql_stmt_param_metadata(MYSQL_STMT *stmt) {
  (void)stmt;
  return NULL;
}

static inline uint64_t mysql_stmt_num_rows(MYSQL_STMT *stmt) {
  return stmt->row_count;
}

static inline uint64_t mysql_stmt_affected_rows(MYSQL_STMT *stmt) {
  return stmt->affected_rows;
}

static inline uint64_t mysql_stmt_insert_id(MYSQL_STMT *stmt) {
  return stmt->insert_id;
}

static inline unsigned int mysql_stmt_field_count(MYSQL_STMT *stmt) {
  return stmt->field_count;
}

static inline unsigned long mysql_stmt_param_count(MYSQL_STMT *stmt) {
  return stmt->parameter_count;
}

static inline void mysql_stmt_data_seek(MYSQL_STMT *stmt, uint64_t offset) {
  if (stmt->live) {
    zx_mysql_live_statement(stmt, ZM_mysql_stmt_data_seek, (int64_t)offset, 0);
  }
}

/* The rows are in the provider, so these offsets only mark a place. */
static inline MYSQL_ROW_OFFSET mysql_stmt_row_seek(MYSQL_STMT *stmt,
                                                   MYSQL_ROW_OFFSET offset) {
  return stmt->live ? ZM_POINTER(MYSQL_ROW_OFFSET,
                                 zx_mysql_live_statement(stmt, ZM_mysql_stmt_row_seek,
                                                         ZM_AT(offset), 0))
                    : NULL;
}

static inline MYSQL_ROW_OFFSET mysql_stmt_row_tell(MYSQL_STMT *stmt) {
  return stmt->live
             ? ZM_POINTER(MYSQL_ROW_OFFSET,
                          zx_mysql_live_statement(stmt, ZM_mysql_stmt_row_tell, 0, 0))
             : NULL;
}

/* ---- the library ---- */

static inline int64_t zx_mysql_library(int function) {
  int64_t at[ZM_SLOTS] = {function};
  return zx_mysql_call(ZM_OP_LIBRARY, at);
}

static inline int mysql_server_init(int argc, char **argv, char **groups) {
  (void)argc;
  (void)argv;
  (void)groups;
  return (int)zx_mysql_library(ZM_mysql_server_init);
}

static inline void mysql_server_end(void) {
  zx_mysql_library(ZM_mysql_server_end);
}

#define mysql_library_init mysql_server_init
#define mysql_library_end mysql_server_end

static inline bool mysql_thread_init(void) {
  return zx_mysql_library(ZM_mysql_thread_init) != 0;
}

static inline void mysql_thread_end(void) {
  zx_mysql_library(ZM_mysql_thread_end);
}

static inline unsigned int mysql_thread_safe(void) {
  return (unsigned int)zx_mysql_library(ZM_mysql_thread_safe);
}

static inline unsigned long mysql_get_client_version(void) {
  return (unsigned long)zx_mysql_library(ZM_mysql_get_client_version);
}

static inline const char *mysql_get_client_info(void) {
  static char *info;
  if (!info) {
    info = ZM_POINTER(char *, zx_mysql_library(ZM_mysql_get_client_info));
  }
  return info;
}

static inline void mysql_reset_server_public_key(void) {
  zx_mysql_library(ZM_mysql_reset_server_public_key);
}

/* Ask for a password on the terminal. The caller frees the text. */
static inline char *get_tty_password(const char *opt_message) {
  int64_t at[ZM_SLOTS] = {ZM_AT(opt_message)};
  return ZM_POINTER(char *, zx_mysql_call(ZM_OP_PASSWORD, at));
}
#endif
