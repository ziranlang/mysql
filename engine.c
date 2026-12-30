/* MySQL connections for ZX programs, through the installed libmysqlclient. */
#include <errmsg.h>
#include <mysql.h>
#include <mysql/client_plugin.h>
#include <limits.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include "engine_ops.h"
#define BRIDGE_LIBRARY "mysqlclient"
#include "bridge.h"

/* The program lays out these records like the library on a 64-bit system. */
_Static_assert(sizeof(ZmBind) == sizeof(MYSQL_BIND), "MYSQL_BIND");
_Static_assert(sizeof(ZmTime) == sizeof(MYSQL_TIME), "MYSQL_TIME");
_Static_assert(sizeof(ZmField) == sizeof(MYSQL_FIELD), "MYSQL_FIELD");

typedef struct {
  const char *host, *user, *password, *database, *socket;
  unsigned int port;
  unsigned long flags;
} Target;

/* A connection of the program. GUEST is the address of its MYSQL. */
typedef struct Connection {
  struct Connection *next;
  ZxRuntime *runtime;
  uint32_t guest;
  /* Callbacks that run now, while the library uses the connection. */
  int callbacks;
  bool ended, replicating;
  /* The rows that mysql_use_result reads. */
  MYSQL_RES *result;
  /* The arguments of a call that does not block, until it is complete. */
  EngineText *kept;
  bool pending;
  Target target;
  const char *query;
  unsigned long query_size;
  /* Attributes for the next query. */
  EngineText *attribute_data;
  ZmBind *attributes;
  const char **attribute_names;
  unsigned int attribute_count;
  /* The binary log and its arguments. */
  EngineText *log_data;
  MYSQL_RPL log;
  uint32_t log_guest;
  MYSQL my;
} Connection;

/* What a bound parameter currently holds. */
typedef struct {
  unsigned long length;
  bool is_null;
} Value;

/* A list of bound buffers. The buffers belong to the program. */
typedef struct {
  ZmBind *binds;
  Value *values;
  unsigned int count;
} Binding;

typedef struct Statement {
  MYSQL_STMT *st;
  Binding parameters, results;
} Statement;

static _Thread_local Connection *connections;
/* Whether a connection was dropped during one of its callbacks. */
static _Thread_local bool connections_ended;
/* All connections of the process, since mysql_server_end ends the whole library. */
static atomic_int connection_count;

static void texts_free(EngineText **texts) {
  while (*texts) {
    EngineText *text = *texts;
    *texts = text->next;
    free(text);
  }
}

/* Keep what the operation copied so far after it returns. */
static void texts_keep(EngineText **texts) {
  EngineText **end = &engine_frame->texts;
  while (*end) {
    end = &(*end)->next;
  }
  *end = *texts;
  *texts = engine_frame->texts;
  engine_frame->texts = NULL;
}

/* Zeroed memory that lasts until the operation returns. */
static void *frame_alloc(size_t size) {
  EngineText *text = calloc(1, sizeof *text + size + 1);
  if (!text) {
    engine_throw("mysqlclient is out of memory");
  }
  text->next = engine_frame->texts;
  engine_frame->texts = text;
  return text->data;
}

/* The connection of a MYSQL, for functions that only read it. */
static Connection *connection_look(int64_t address) {
  return address ? object_pointer(address + ZM_HANDLE, ZM_CONNECTION) : NULL;
}

static void connection_free(Connection *c) {
  if (c && c->callbacks) {
    engine_throw("mysqlclient: a callback can read its connection, but not use it");
  }
}

static Connection *connection_at(int64_t address) {
  Connection *c = connection_look(address);
  if (!c) {
    engine_throw("mysqlclient: this MYSQL has no connection");
  }
  connection_free(c);
  return c;
}

static Connection *connection_of(MYSQL *my) {
  for (Connection *c = connections; c; c = c->next) {
    if (&c->my == my) {
      return engine_frame && c->runtime == engine_frame->runtime ? c : NULL;
    }
  }
  return NULL;
}

static int connection_run(Connection *c, int event, int64_t *at, size_t count) {
  c->callbacks++;
  int ok = engine_run(c->guest, event, at, count);
  c->callbacks--;
  return ok;
}

static void connection_end(Connection *c) {
  Connection **at = &connections;
  while (*at && *at != c) {
    at = &(*at)->next;
  }
  if (*at) {
    *at = c->next;
  }
  if (c->result) {
    /* Closing the connection drops the rows that are still on their way. */
    c->result->handle = NULL;
    mysql_free_result(c->result);
  }
  if (c->replicating) {
    mysql_binlog_close(&c->my, &c->log);
  }
  mysql_close(&c->my);
  texts_free(&c->kept);
  texts_free(&c->attribute_data);
  texts_free(&c->log_data);
  free(c);
  atomic_fetch_sub(&connection_count, 1);
}

/* End the connections that the program dropped during a callback. */
static void connections_sweep(void) {
  connections_ended = false;
  for (Connection *c = connections, *next; c; c = next) {
    next = c->next;
    if (c->ended && !c->callbacks) {
      connection_end(c);
    } else if (c->ended) {
      connections_ended = true;
    }
  }
}

static void binding_free(Binding *b) {
  free(b->binds);
  free(b->values);
  *b = (Binding){0};
}

static void registered_end(EngineCall *call);

static void ticket_end(void *data) {
  MYSQL *my = mysql_init(NULL);
  if (my) {
    mysql_free_ssl_session_data(my, data);
    mysql_close(my);
  }
}

static int64_t object_end(EngineObject *o) {
  void *p = o->pointer;
  int kind = o->kind;
  o->kind = 0;
  o->pointer = NULL;
  if (!p) {
    return 0;
  }
  if (kind == ZM_CONNECTION) {
    Connection *c = p;
    if (c->callbacks) {
      c->ended = connections_ended = true;
    } else {
      connection_end(c);
    }
  } else if (kind == ZM_STATEMENT) {
    Statement *s = p;
    int64_t failed = mysql_stmt_close(s->st);
    binding_free(&s->parameters);
    binding_free(&s->results);
    free(s);
    return failed;
  } else if (kind == ZM_TICKET) {
    ticket_end(p);
  } else if (kind == ZM_REGISTERED) {
    registered_end(p);
  }
  return 0;
}

static void text_store(int64_t address, size_t limit, const char *text) {
  size_t size = strnlen(text, limit - 1);
  char *to = engine_bytes(address, limit);
  memcpy(to, text, size);
  to[size] = 0;
}

static void connection_state(Connection *c) {
  MYSQL *my = &c->my;
  int64_t state = (int64_t)c->guest + ZM_STATE;
  const char *info = mysql_info(my);
  ZmState s = {.affected_rows = mysql_affected_rows(my),
               .insert_id = mysql_insert_id(my),
               .thread_id = mysql_thread_id(my),
               .protocol_version = mysql_get_proto_info(my),
               .field_count = mysql_field_count(my),
               .server_status = my->server_status,
               .warning_count = mysql_warning_count(my),
               .error_code = mysql_errno(my),
               .has_info = info != NULL};
  snprintf(s.sqlstate, sizeof s.sqlstate, "%s", mysql_sqlstate(my));
  engine_store(state, &s, offsetof(ZmState, error_text));
  text_store(state + (int64_t)offsetof(ZmState, error_text), sizeof s.error_text,
             mysql_error(my));
  text_store(state + (int64_t)offsetof(ZmState, info_text), sizeof s.info_text,
             info ? info : "");
}

/* Make the library's part of a MYSQL. at: the MYSQL. */
static void op_start(int64_t *at) {
  uint32_t guest = (uint32_t)at[0];
  engine_bytes(at[0], ZM_STATE + sizeof(ZmState));
  EngineObject *o = object_new(at[0] + ZM_HANDLE, ZM_CONNECTION);
  Connection *c = calloc(1, sizeof *c);
  if (!c || !mysql_init(&c->my)) {
    free(c);
    engine_throw("mysqlclient is out of memory");
  }
  c->runtime = engine_frame->runtime;
  c->guest = guest;
  c->next = connections;
  connections = c;
  o->pointer = c;
  atomic_fetch_add(&connection_count, 1);
}

/* ---- options ---- */

enum { OPTION_NONE, OPTION_TEXT, OPTION_UINT, OPTION_BOOL, OPTION_ULONG };

static int option_kind(int64_t option) {
  switch (option) {
  case MYSQL_OPT_CONNECT_TIMEOUT:
  case MYSQL_OPT_READ_TIMEOUT:
  case MYSQL_OPT_WRITE_TIMEOUT:
  case MYSQL_OPT_PROTOCOL:
  case MYSQL_OPT_LOCAL_INFILE:
  case MYSQL_OPT_SSL_MODE:
  case MYSQL_OPT_SSL_FIPS_MODE:
  case MYSQL_OPT_RETRY_COUNT:
  case MYSQL_OPT_ZSTD_COMPRESSION_LEVEL:
    return OPTION_UINT;
  case MYSQL_OPT_COMPRESS:
  case MYSQL_REPORT_DATA_TRUNCATION:
  case MYSQL_OPT_RECONNECT:
  case MYSQL_ENABLE_CLEARTEXT_PLUGIN:
  case MYSQL_OPT_CAN_HANDLE_EXPIRED_PASSWORDS:
  case MYSQL_OPT_GET_SERVER_PUBLIC_KEY:
  case MYSQL_OPT_OPTIONAL_RESULTSET_METADATA:
    return OPTION_BOOL;
  case MYSQL_OPT_MAX_ALLOWED_PACKET:
  case MYSQL_OPT_NET_BUFFER_LENGTH:
    return OPTION_ULONG;
  case MYSQL_INIT_COMMAND:
  case MYSQL_READ_DEFAULT_FILE:
  case MYSQL_READ_DEFAULT_GROUP:
  case MYSQL_SET_CHARSET_DIR:
  case MYSQL_SET_CHARSET_NAME:
  case MYSQL_PLUGIN_DIR:
  case MYSQL_DEFAULT_AUTH:
  case MYSQL_OPT_BIND:
  case MYSQL_OPT_SSL_KEY:
  case MYSQL_OPT_SSL_CERT:
  case MYSQL_OPT_SSL_CA:
  case MYSQL_OPT_SSL_CAPATH:
  case MYSQL_OPT_SSL_CIPHER:
  case MYSQL_OPT_SSL_CRL:
  case MYSQL_OPT_SSL_CRLPATH:
  case MYSQL_OPT_CONNECT_ATTR_DELETE:
  case MYSQL_SERVER_PUBLIC_KEY:
  case MYSQL_OPT_TLS_VERSION:
  case MYSQL_OPT_TLS_CIPHERSUITES:
  case MYSQL_OPT_COMPRESSION_ALGORITHMS:
  case MYSQL_OPT_LOAD_DATA_LOCAL_DIR:
  case MYSQL_OPT_SSL_SESSION_DATA:
  case MYSQL_OPT_TLS_SNI_SERVERNAME:
    return OPTION_TEXT;
  default:
    return OPTION_NONE;
  }
}

static int option_set(MYSQL *my, int64_t *at) {
  enum mysql_option option = (enum mysql_option)at[1];
  if (option == MYSQL_OPT_CONNECT_ATTR_ADD) {
    return mysql_options4(my, option, engine_text(at[2]), engine_text(at[3]));
  }
  if (option == MYSQL_OPT_USER_PASSWORD) {
    const unsigned int *factor = engine_data(at[2], sizeof *factor);
    const char *password = engine_text(at[3]);
    return factor && password ? mysql_options4(my, option, factor, password) : 1;
  }
  int kind = option_kind(option);
  if (!at[2] && kind && option != MYSQL_OPT_LOCAL_INFILE &&
      option != MYSQL_OPT_COMPRESS &&
      !(option >= MYSQL_OPT_SSL_KEY && option <= MYSQL_OPT_SSL_CRLPATH)) {
    return 1;
  }
  switch (kind) {
  case OPTION_TEXT:
    /* Only the computer chooses a folder with native plugins. */
    return option == MYSQL_PLUGIN_DIR ? 0
                                      : mysql_options(my, option, engine_text(at[2]));
  case OPTION_UINT:
    return mysql_options(my, option, engine_data(at[2], sizeof(unsigned int)));
  case OPTION_BOOL:
    return mysql_options(my, option, engine_data(at[2], sizeof(bool)));
  case OPTION_ULONG:
    return mysql_options(my, option, engine_data(at[2], sizeof(unsigned long)));
  default:
    return option == MYSQL_OPT_CONNECT_ATTR_RESET || option == MYSQL_OPT_NAMED_PIPE
               ? mysql_options(my, option, NULL)
               : 1;
  }
}

/* at: MYSQL, option, address of the value, second text, whether to read it. Returns the
 * status, and in at[1] the value or a copy of a text. */
static void op_option(int64_t *at) {
  if (!at[4]) {
    Connection *c = connection_at(at[0]);
    at[0] = option_set(&c->my, at);
    connection_state(c);
    return;
  }
  Connection *c = connection_look(at[0]);
  enum mysql_option option = (enum mysql_option)at[1];
  const char *text = NULL;
  unsigned int number = 0;
  unsigned long bytes = 0;
  bool flag = false;
  at[0] = 1;
  at[1] = 0;
  switch (c ? option_kind(option) : OPTION_NONE) {
  case OPTION_TEXT:
    at[0] = mysql_get_option(&c->my, option, &text);
    at[1] = at[0] ? 0 : engine_copy_text(text);
    break;
  case OPTION_UINT:
    at[0] = mysql_get_option(&c->my, option, &number);
    at[1] = number;
    break;
  case OPTION_BOOL:
    at[0] = mysql_get_option(&c->my, option, &flag);
    at[1] = flag;
    break;
  case OPTION_ULONG:
    at[0] = mysql_get_option(&c->my, option, &bytes);
    at[1] = (int64_t)bytes;
    break;
  }
}

/* at: MYSQL, key, certificate, authority, folder of authorities, ciphers. */
static void op_ssl_set(int64_t *at) {
  Connection *c = connection_at(at[0]);
  at[0] = mysql_ssl_set(&c->my, engine_text(at[1]), engine_text(at[2]),
                        engine_text(at[3]), engine_text(at[4]), engine_text(at[5]));
  connection_state(c);
}

/* ---- connections ---- */

/* A call that does not block passes the same arguments until it is complete. */
static void pending_end(Connection *c, int64_t status) {
  if (status != NET_ASYNC_NOT_READY) {
    c->pending = false;
    c->query = NULL;
    texts_free(&c->kept);
  }
}

/* at: MYSQL, function, host or service, user, password, database, port, socket, flags.
 */
static void op_connect(int64_t *at) {
  Connection *c = connection_at(at[0]);
  MYSQL *my = &c->my;
  if (!c->pending) {
    c->target = (Target){.host = engine_text(at[2]),
                         .user = engine_text(at[3]),
                         .password = engine_text(at[4]),
                         .database = engine_text(at[5]),
                         .port = (unsigned int)at[6],
                         .socket = engine_text(at[7]),
                         .flags = (unsigned long)at[8]};
  }
  Target *t = &c->target;
  switch (at[1]) {
  case ZM_mysql_real_connect:
    at[0] = mysql_real_connect(my, t->host, t->user, t->password, t->database, t->port,
                               t->socket, t->flags) != NULL;
    break;
  case ZM_mysql_real_connect_dns_srv:
    at[0] = mysql_real_connect_dns_srv(my, t->host, t->user, t->password, t->database,
                                       t->flags) != NULL;
    break;
  case ZM_mysql_change_user:
    at[0] = mysql_change_user(my, t->user, t->password, t->database);
    break;
  case ZM_mysql_real_connect_nonblocking:
    if (!c->pending) {
      c->pending = true;
      texts_keep(&c->kept);
    }
    at[0] = mysql_real_connect_nonblocking(my, t->host, t->user, t->password,
                                           t->database, t->port, t->socket, t->flags);
    pending_end(c, at[0]);
    break;
  }
  connection_state(c);
}

/* Lay out records twice: first to count them, then into the program's memory. */
typedef struct {
  char *to;
  uint32_t base;
  size_t used;
} Block;

static uint64_t block_put(Block *b, const void *data, size_t size, size_t align) {
  b->used = (b->used + align - 1) / align * align;
  size_t at = b->used;
  if (b->to && data && size) {
    memcpy(b->to + at, data, size);
  }
  b->used += size;
  return b->base + at;
}

/* SIZE bytes with a zero byte after them. */
static uint64_t block_data(Block *b, const char *data, size_t size) {
  uint64_t at = data ? block_put(b, data, size, 1) : 0;
  if (data) {
    block_put(b, "", 1, 1);
  }
  return at;
}

static uint64_t block_text(Block *b, const char *text) {
  return block_data(b, text, text ? strlen(text) : 0);
}

/* The texts of an open connection. at: MYSQL, address of a ZmDetails. Returns the block
 * that has them. */
static void op_details(int64_t *at) {
  Connection *c = connection_look(at[0]);
  int64_t out = at[1];
  engine_bytes(out, sizeof(ZmDetails));
  at[0] = 0;
  for (Block b = {0}; c;) {
    MYSQL *my = &c->my;
    ZmDetails d = {.server_version = block_text(&b, my->server_version),
                   .host_info = block_text(&b, my->host_info),
                   .host = block_text(&b, my->host),
                   .user = block_text(&b, my->user),
                   .passwd = block_text(&b, my->passwd),
                   .unix_socket = block_text(&b, my->unix_socket),
                   .db = block_text(&b, my->db),
                   .port = my->port};
    if (b.to) {
      engine_store(out, &d, sizeof d);
      break;
    }
    uint32_t block = engine_alloc(b.used + 1);
    if (!block) {
      break;
    }
    b = (Block){engine_bytes(block, b.used), block, 0};
    at[0] = block;
  }
}

/* The character set. at: MYSQL, address of a ZmCharset. Returns the block with its
 * texts. */
static void op_charset(int64_t *at) {
  Connection *c = connection_look(at[0]);
  int64_t out = at[1];
  engine_bytes(out, sizeof(ZmCharset));
  at[0] = 0;
  MY_CHARSET_INFO info = {0};
  if (c && c->my.charset) {
    mysql_get_character_set_info(&c->my, &info);
  }
  for (Block b = {0}; c;) {
    ZmCharset r = {.number = info.number,
                   .state = info.state,
                   .csname = block_text(&b, info.csname),
                   .name = block_text(&b, info.name),
                   .comment = block_text(&b, info.comment),
                   .dir = block_text(&b, info.dir),
                   .mbminlen = info.mbminlen,
                   .mbmaxlen = info.mbmaxlen};
    if (b.to) {
      engine_store(out, &r, sizeof r);
      break;
    }
    uint32_t block = engine_alloc(b.used + 1);
    if (!block) {
      break;
    }
    b = (Block){engine_bytes(block, b.used), block, 0};
    at[0] = block;
  }
}

static void op_close(int64_t *at) {
  EngineObject *o = object_at(at[0] + ZM_HANDLE, ZM_CONNECTION);
  if (o) {
    connection_free(o->pointer);
    object_end(o);
  }
}

/* The size of a value, or 0 if its length varies. */
static size_t type_size(uint32_t type) {
  switch (type) {
  case MYSQL_TYPE_TINY:
  case MYSQL_TYPE_BOOL:
    return 1;
  case MYSQL_TYPE_SHORT:
  case MYSQL_TYPE_YEAR:
    return 2;
  case MYSQL_TYPE_INT24:
  case MYSQL_TYPE_LONG:
  case MYSQL_TYPE_FLOAT:
    return 4;
  case MYSQL_TYPE_LONGLONG:
  case MYSQL_TYPE_DOUBLE:
    return 8;
  case MYSQL_TYPE_DATE:
  case MYSQL_TYPE_TIME:
  case MYSQL_TYPE_DATETIME:
  case MYSQL_TYPE_TIMESTAMP:
    return sizeof(MYSQL_TIME);
  default:
    return 0;
  }
}

/* A buffer of the program, which it must have when the library uses it. */
static void *buffer_at(uint64_t address, size_t size) {
  void *buffer = engine_bytes((int64_t)address, size);
  if (!buffer && size) {
    engine_trap();
  }
  return buffer;
}

/* The library's record for a buffer of the program. The library only checks it here:
 * its pointers are set when it reads or writes the buffers. */
static MYSQL_BIND bind_of(const ZmBind *in, Value *value) {
  return (MYSQL_BIND){
      .length = in->length || !type_size(in->buffer_type) ? &value->length : NULL,
      .is_null = in->is_null ? &value->is_null : NULL,
      .error = in->error ? &value->is_null : NULL,
      .buffer_length = in->buffer_length,
      .buffer_type = (enum enum_field_types)in->buffer_type,
      .is_unsigned = in->is_unsigned};
}

/* Point a parameter at the program's value. */
static void parameter_read(const ZmBind *in, Value *value, MYSQL_BIND *out) {
  const bool *is_null = engine_bytes((int64_t)in->is_null, sizeof *is_null);
  size_t size = type_size(in->buffer_type);
  if (in->buffer_type == MYSQL_TYPE_NULL || out->long_data_used) {
    return;
  }
  if (in->is_null) {
    value->is_null = is_null && *is_null;
    out->is_null = &value->is_null;
    if (value->is_null) {
      return;
    }
  }
  if (!size) {
    uint64_t length = in->buffer_length;
    if (in->length) {
      memcpy(&length, engine_bytes((int64_t)in->length, sizeof length), sizeof length);
    }
    size = (size_t)length;
    value->length = size;
    out->length = &value->length;
  }
  out->buffer = buffer_at(in->buffer, size);
}

/* Attach the attributes of the next query. The library reads their buffers while it
 * sends the query, so READ gives it copies of the current values. */
static bool attributes_bind(Connection *c, bool read) {
  unsigned int count = c->attribute_count;
  MYSQL_BIND *binds = frame_alloc(count * sizeof *binds);
  Value *values = frame_alloc(count * sizeof *values);
  for (unsigned int i = 0; i < count; ++i) {
    const ZmBind *in = &c->attributes[i];
    binds[i] = bind_of(in, &values[i]);
    if (read) {
      parameter_read(in, &values[i], &binds[i]);
      if (binds[i].buffer) {
        size_t size = type_size(in->buffer_type);
        binds[i].buffer =
            engine_data((int64_t)in->buffer, size ? size : values[i].length);
      }
    }
  }
  return mysql_bind_param(&c->my, count, binds, c->attribute_names);
}

static void attributes_drop(Connection *c) {
  mysql_bind_param(&c->my, 0, NULL, NULL);
  c->attribute_count = 0;
  texts_free(&c->attribute_data);
}

/* A query uses its attributes up, unless the library refused to send it. */
static void attributes_end(Connection *c) {
  unsigned int error = mysql_errno(&c->my);
  if (error == CR_COMMANDS_OUT_OF_SYNC || error == CR_SERVER_LOST) {
    mysql_bind_param(&c->my, 0, NULL, NULL);
  } else {
    attributes_drop(c);
  }
}

/* at: MYSQL, count, binds, names. */
static void op_attributes(int64_t *at) {
  Connection *c = connection_at(at[0]);

  enum { ATTRIBUTES = 65535 };

  uint64_t count = at[1] > 0 && at[2] && at[3] ? (uint64_t)at[1] : 0;
  attributes_drop(c);
  at[0] = 0;
  if (!count) {
    return;
  }
  if (count > ATTRIBUTES) {
    engine_throw("mysql_bind_param: too many attributes");
  }
  c->attributes = engine_data(at[2], count * sizeof(ZmBind));
  c->attribute_names = engine_data(at[3], count * sizeof *c->attribute_names);
  for (uint64_t i = 0; i < count; ++i) {
    uint64_t name;
    memcpy(&name, &c->attribute_names[i], sizeof name);
    c->attribute_names[i] = engine_text((int64_t)name);
  }
  c->attribute_count = (unsigned int)count;
  at[0] = attributes_bind(c, false);
  if (at[0]) {
    attributes_drop(c);
  } else {
    /* The library keeps no address of a buffer until the query. */
    mysql_bind_param(&c->my, 0, NULL, NULL);
    texts_keep(&c->attribute_data);
  }
  connection_state(c);
}

/* ---- commands ---- */

static bool sends_query(int64_t function) {
  switch (function) {
  case ZM_mysql_commit:
  case ZM_mysql_rollback:
  case ZM_mysql_autocommit:
  case ZM_mysql_kill:
  case ZM_mysql_refresh:
  case ZM_mysql_shutdown:
  case ZM_mysql_real_query:
  case ZM_mysql_send_query:
  case ZM_mysql_real_query_nonblocking:
  case ZM_mysql_send_query_nonblocking:
  case ZM_mysql_list_dbs:
  case ZM_mysql_list_tables:
  case ZM_mysql_list_processes:
    return true;
  }
  return false;
}

/* at: MYSQL, function, number or text, length of a query. */
static void op_number(int64_t *at) {
  Connection *c = connection_at(at[0]);
  MYSQL *my = &c->my;
  int64_t function = at[1];
  const char *text = NULL;
  bool waits = function == ZM_mysql_real_query_nonblocking ||
               function == ZM_mysql_send_query_nonblocking;
  bool query =
      waits || function == ZM_mysql_real_query || function == ZM_mysql_send_query;
  if (function == ZM_mysql_select_db || function == ZM_mysql_set_character_set) {
    text = engine_text(at[2]);
    if (!text) {
      engine_throw("mysqlclient: a name is missing");
    }
  }
  if (query && !c->pending) {
    c->query_size = (unsigned long)at[3];
    c->query = engine_data(at[2], (uint64_t)at[3]);
  }
  if (c->attribute_count && sends_query(function) && !c->pending) {
    attributes_bind(c, true);
  }
  if (waits && !c->pending) {
    c->pending = true;
    texts_keep(&c->kept);
  }
  switch (function) {
#define NUMBER(name)                                                                   \
  case ZM_##name:                                                                      \
    at[0] = (int64_t)name(my);                                                         \
    break;
    ZM_NUMBERS(NUMBER)
#undef NUMBER
#define COMMAND(name)                                                                  \
  case ZM_##name:                                                                      \
    at[0] = (int64_t)name(my, text);                                                   \
    break;
    ZM_COMMANDS(COMMAND)
#undef COMMAND
#define QUERY(name)                                                                    \
  case ZM_##name:                                                                      \
    at[0] = (int64_t)name(my, c->query, c->query_size);                                \
    break;
    ZM_QUERIES(QUERY)
#undef QUERY
  case ZM_mysql_autocommit:
    at[0] = mysql_autocommit(my, at[2] != 0);
    break;
  case ZM_mysql_kill:
    at[0] = mysql_kill(my, (unsigned long)at[2]);
    break;
  case ZM_mysql_refresh:
    at[0] = mysql_refresh(my, (unsigned int)at[2]);
    break;
  case ZM_mysql_shutdown:
    at[0] = mysql_shutdown(my, (enum mysql_enum_shutdown_level)at[2]);
    break;
  case ZM_mysql_set_server_option:
    at[0] = mysql_set_server_option(my, (enum enum_mysql_set_option)at[2]);
    break;
  }
  if (waits) {
    pending_end(c, at[0]);
  } else if (query) {
    c->query = NULL;
  }
  if (c->attribute_count && sends_query(function) && !c->pending) {
    attributes_end(c);
  }
  connection_state(c);
}

/* at: MYSQL, function. Returns a copy of the text. */
static void op_text(int64_t *at) {
  Connection *c = connection_at(at[0]);
  at[0] = engine_copy_text(at[1] == ZM_mysql_stat ? mysql_stat(&c->my)
                                                  : mysql_get_ssl_cipher(&c->my));
  connection_state(c);
}

/* at: MYSQL, destination, text, length, quote or 0 for the older function. */
static void op_escape(int64_t *at) {
  Connection *c = connection_look(at[0]);
  uint64_t length = (uint64_t)at[3];
  int64_t out = at[1];
  if (!c) {
    engine_throw("mysqlclient: this MYSQL has no connection");
  }
  const char *from = engine_data(at[2], length);
  char *to = frame_alloc((size_t)length * 2 + 1);
  unsigned long size =
      at[4] ? mysql_real_escape_string_quote(&c->my, to, from, (unsigned long)length,
                                             (char)at[4])
            : mysql_real_escape_string(&c->my, to, from, (unsigned long)length);
  if (size != (unsigned long)-1) {
    engine_store(out, to, size + 1);
  }
  at[0] = (int64_t)size;
  connection_state(c);
}

/* ---- results ---- */

static void field_put(Block *b, const MYSQL_FIELD *f, uint64_t at) {
  ZmField r = {.name = block_data(b, f->name, f->name_length),
               .org_name = block_data(b, f->org_name, f->org_name_length),
               .table = block_data(b, f->table, f->table_length),
               .org_table = block_data(b, f->org_table, f->org_table_length),
               .db = block_data(b, f->db, f->db_length),
               .catalog = block_data(b, f->catalog, f->catalog_length),
               .def = block_data(b, f->def, f->def_length),
               .length = f->length,
               .max_length = f->max_length,
               .name_length = f->name_length,
               .org_name_length = f->org_name_length,
               .table_length = f->table_length,
               .org_table_length = f->org_table_length,
               .db_length = f->db_length,
               .catalog_length = f->catalog_length,
               .def_length = f->def_length,
               .flags = f->flags,
               .decimals = f->decimals,
               .charsetnr = f->charsetnr,
               .type = (uint32_t)f->type};
  if (b->to) {
    memcpy(b->to + (at - b->base), &r, sizeof r);
  }
}

/* The values of one row: an address for each, then the end of the last one. */
static uint64_t row_put(Block *b, char *const *row, const unsigned long *lengths,
                        unsigned int count) {
  uint64_t at = block_put(b, NULL, ((size_t)count + 1) * sizeof(uint64_t), 8);
  for (unsigned int i = 0; i <= count; ++i) {
    uint64_t value = i == count ? b->base + b->used
                     : row[i]   ? block_data(b, row[i], lengths[i])
                                : 0;
    if (b->to) {
      memcpy(b->to + (at - b->base) + i * sizeof value, &value, sizeof value);
    }
  }
  return at;
}

static void rows_put(Block *b, MYSQL_RES *res, uint64_t data) {
  unsigned int count = res->field_count;
  uint64_t first = 0, before = 0;
  mysql_data_seek(res, 0);
  for (MYSQL_ROW row; (row = mysql_fetch_row(res));) {
    uint64_t at = block_put(b, NULL, sizeof(ZmRow), 8);
    ZmRow r = {.data = row_put(b, row, mysql_fetch_lengths(res), count)};
    r.length = b->base + b->used - r.data - ((size_t)count + 1) * sizeof(uint64_t);
    if (b->to) {
      memcpy(b->to + (at - b->base), &r, sizeof r);
      if (before) {
        memcpy(b->to + (before - b->base) + offsetof(ZmRow, next), &at, sizeof at);
      }
    }
    first = first ? first : at;
    before = at;
  }
  if (b->to) {
    ZmData d = {.data = first, .rows = res->data->rows, .fields = count};
    memcpy(b->to + (data - b->base), &d, sizeof d);
  }
}

static void result_put(Block *b, MYSQL_RES *res, ZmResult *r) {
  if (res->fields) {
    r->fields = block_put(b, NULL, (size_t)res->field_count * sizeof(ZmField), 8);
    for (unsigned int i = 0; i < res->field_count; ++i) {
      field_put(b, &res->fields[i], r->fields + i * sizeof(ZmField));
    }
  }
  if (res->data) {
    r->data = block_put(b, NULL, sizeof(ZmData), 8);
    rows_put(b, res, r->data);
  }
}

/* Copy a result into a new record of the program. Returns 0 without enough memory. */
static uint32_t result_out(MYSQL_RES *res) {
  ZmResult r = {.row_count = res->row_count,
                .field_count = res->field_count,
                .eof = res->eof,
                .metadata = (uint32_t)res->metadata};
  Block b = {0};
  result_put(&b, res, &r);
  uint32_t block = b.used < INT32_MAX ? engine_alloc(b.used + 1) : 0;
  uint32_t address = block ? engine_alloc(sizeof r) : 0;
  if (!address) {
    engine_release(block);
    return 0;
  }
  b = (Block){engine_bytes(block, b.used), block, 0};
  result_put(&b, res, &r);
  r.block = block;
  engine_store(address, &r, sizeof r);
  return address;
}

/* Return a result: at[1] is its record and at[2] tells that memory ran out. */
static void result_give(int64_t *at, MYSQL_RES *res) {
  at[1] = res ? result_out(res) : 0;
  at[2] = res && !at[1];
}

/* at: MYSQL, function, text, second text. */
static void op_result(int64_t *at) {
  Connection *c = connection_at(at[0]);
  MYSQL *my = &c->my;
  int64_t function = at[1];
  const char *text = engine_text(at[2]), *second = engine_text(at[3]);
  MYSQL_RES *res = NULL;
  at[0] = 0;
  if (c->attribute_count && sends_query(function)) {
    attributes_bind(c, true);
  }
  switch (function) {
  case ZM_mysql_store_result:
    res = mysql_store_result(my);
    break;
  case ZM_mysql_store_result_nonblocking:
    at[0] = mysql_store_result_nonblocking(my, &res);
    res = at[0] == NET_ASYNC_COMPLETE ? res : NULL;
    break;
  case ZM_mysql_use_result:
    res = mysql_use_result(my);
    break;
  case ZM_mysql_list_dbs:
    res = mysql_list_dbs(my, text);
    break;
  case ZM_mysql_list_tables:
    res = mysql_list_tables(my, text);
    break;
  case ZM_mysql_list_fields:
    if (!text) {
      engine_throw("mysql_list_fields: the table is missing");
    }
    res = mysql_list_fields(my, text, second);
    break;
  case ZM_mysql_list_processes:
    res = mysql_list_processes(my);
    break;
  }
  if (c->attribute_count && sends_query(function)) {
    attributes_end(c);
  }
  result_give(at, res);
  if (res && function == ZM_mysql_use_result && at[1]) {
    c->result = res;
  } else {
    mysql_free_result(res);
  }
  connection_state(c);
}

/* The next row of mysql_use_result. at: MYSQL, whether not to wait. Returns the status,
 * and the row in at[1]. */
static void op_fetch(int64_t *at) {
  Connection *c = connection_at(at[0]);
  MYSQL_RES *res = c->result;
  MYSQL_ROW row = NULL;
  bool waits = at[1] != 0;
  at[0] = NET_ASYNC_ERROR;
  at[1] = 0;
  if (!res) {
    return;
  }
  if (waits) {
    at[0] = mysql_fetch_row_nonblocking(res, &row);
  } else {
    row = mysql_fetch_row(res);
    at[0] = NET_ASYNC_COMPLETE;
  }
  if (row) {
    const unsigned long *lengths = mysql_fetch_lengths(res);
    Block b = {0};
    row_put(&b, row, lengths, res->field_count);
    uint32_t block = b.used < INT32_MAX ? engine_alloc(b.used + 1) : 0;
    if (!block) {
      engine_throw("mysql_fetch_row: the program is out of memory");
    }
    b = (Block){engine_bytes(block, b.used), block, 0};
    row_put(&b, row, lengths, res->field_count);
    at[1] = block;
  } else if (at[0] != NET_ASYNC_NOT_READY) {
    c->result = NULL;
    mysql_free_result(res);
    connection_state(c);
  }
}

/* at: MYSQL, whether not to wait. */
static void op_drop_result(int64_t *at) {
  Connection *c = connection_at(at[0]);
  bool waits = at[1] != 0;
  at[0] = NET_ASYNC_COMPLETE;
  if (c->result) {
    if (waits) {
      at[0] = mysql_free_result_nonblocking(c->result);
    } else {
      mysql_free_result(c->result);
    }
    if (at[0] != NET_ASYNC_NOT_READY) {
      c->result = NULL;
    }
    connection_state(c);
  }
}

/* ---- session ---- */

/* at: MYSQL, whether to start, type. Returns the status, then a copy and its length. */
static void op_track(int64_t *at) {
  Connection *c = connection_at(at[0]);
  enum enum_session_state_type type = (enum enum_session_state_type)at[2];
  const char *data = NULL;
  size_t length = 0;
  at[0] = at[1] ? mysql_session_track_get_first(&c->my, type, &data, &length)
                : mysql_session_track_get_next(&c->my, type, &data, &length);
  at[1] = at[0] ? 0 : engine_copy(data, length);
  at[2] = (int64_t)length;
}

/* The program gets a copy of a TLS session with a handle in front of it. at: MYSQL,
 * whether to free it, the number of the ticket or the copy. */
static void op_ticket(int64_t *at) {
  Connection *c = connection_at(at[0]);
  if (at[1]) {
    int64_t block = at[2] - ZM_HANDLE;
    EngineObject *o = at[2] > ZM_HANDLE ? object_at(block, ZM_TICKET) : NULL;
    at[0] = 1;
    if (o) {
      at[0] = mysql_free_ssl_session_data(&c->my, o->pointer);
      o->kind = 0;
      o->pointer = NULL;
      engine_release((uint32_t)block);
    }
  } else {
    unsigned int length = 0;
    char *data = mysql_get_ssl_session_data(&c->my, (unsigned int)at[2], &length);
    uint32_t block = 0;
    at[0] = at[1] = 0;
    if (data && (block = engine_alloc(ZM_HANDLE + (size_t)length + 1))) {
      memset(engine_bytes(block, ZM_HANDLE), 0, ZM_HANDLE);
      object_put(at, block, ZM_TICKET, data);
      engine_store(block + ZM_HANDLE, data, length);
      engine_store(block + ZM_HANDLE + (int64_t)length, "", 1);
      at[0] = block + ZM_HANDLE;
      at[1] = length;
    }
  }
  connection_state(c);
}

/* ---- local files ---- */

/* A file that the program reads for LOAD DATA LOCAL. FILE is the program's pointer. */
typedef struct {
  Connection *connection;
  int64_t file;
} Infile;

static int infile_open(void **out, const char *name, void *data) {
  Infile *f = calloc(1, sizeof *f);
  uint32_t copy = engine_frame ? engine_copy_text(name) : 0;
  int64_t at[] = {copy, 0};
  *out = f;
  if (!f || !copy) {
    at[0] = 1;
  } else {
    f->connection = data;
    if (!connection_run(data, ZM_EVENT_INFILE_OPEN, at, 2)) {
      at[0] = 1;
    }
    f->file = at[1];
  }
  if (engine_frame) {
    engine_release(copy);
  }
  return (int)at[0];
}

static int64_t infile_text(const Infile *f, int event, char *to, unsigned int size) {
  uint32_t buffer = f && f->connection && engine_frame && size ? engine_alloc(size) : 0;
  int64_t at[] = {f ? f->file : 0, buffer, size};
  int64_t result = -1;
  if (buffer) {
    memset(engine_bytes(buffer, size), 0, size);
    if (connection_run(f->connection, event, at, 3)) {
      result = at[0];
      memcpy(to, engine_bytes(buffer, size), size);
    }
    engine_release(buffer);
  }
  return result;
}

static int infile_read(void *file, char *to, unsigned int size) {
  int64_t length = infile_text(file, ZM_EVENT_INFILE_READ, to, size);
  return length > size ? -1 : (int)length;
}

static void infile_close(void *file) {
  Infile *f = file;
  if (f && f->connection) {
    int64_t at[] = {f->file};
    connection_run(f->connection, ZM_EVENT_INFILE_CLOSE, at, 1);
  }
  free(f);
}

static int infile_error(void *file, char *to, unsigned int size) {
  if (size) {
    *to = 0;
  }
  int64_t number = infile_text(file, ZM_EVENT_INFILE_ERROR, to, size);
  if (size) {
    to[size - 1] = 0;
  }
  return number < 0 ? CR_UNKNOWN_ERROR : (int)number;
}

/* at: MYSQL, whether the program reads the files. */
static void op_infile(int64_t *at) {
  Connection *c = connection_at(at[0]);
  if (at[1]) {
    mysql_set_local_infile_handler(&c->my, infile_open, infile_read, infile_close,
                                   infile_error, c);
  } else {
    mysql_set_local_infile_default(&c->my);
  }
}

/* ---- binary log ---- */

static void log_gtids(MYSQL_RPL *log, unsigned char *packet) {
  Connection *c = (Connection *)(void *)((char *)log - offsetof(Connection, log));
  size_t size = log->gtid_set_encoded_size;
  uint32_t buffer = engine_frame ? engine_alloc(size + 1) : 0;
  int64_t at[] = {buffer, c->log_guest};
  memset(packet, 0, size);
  if (buffer) {
    memset(engine_bytes(buffer, size), 0, size);
    if (connection_run(c, ZM_EVENT_GTIDS, at, 2)) {
      memcpy(packet, engine_bytes(buffer, size), size);
    }
    engine_release(buffer);
  }
}

/* at: MYSQL, function, address of the program's MYSQL_RPL. Returns the status, and a
 * copy of the packet in at[1]. */
static void op_binlog(int64_t *at) {
  Connection *c = connection_at(at[0]);
  MYSQL *my = &c->my;
  int64_t function = at[1], out = at[2];
  bool calls = at[3] != 0;
  ZmReplication r;
  memcpy(&r, buffer_at((uint64_t)out, sizeof r), sizeof r);
  at[1] = 0;
  if (function == ZM_mysql_binlog_open) {
    if (c->replicating) {
      mysql_binlog_close(my, &c->log);
      c->replicating = false;
    }
    texts_free(&c->log_data);
    size_t size = r.file_name_length;
    c->log_guest = (uint32_t)out;
    c->log = (MYSQL_RPL){.file_name_length = size,
                         .file_name = size ? engine_data((int64_t)r.file_name, size)
                                           : engine_text((int64_t)r.file_name),
                         .start_position = r.start_position,
                         .server_id = r.server_id,
                         .flags = r.flags,
                         .gtid_set_encoded_size = r.gtid_set_encoded_size};
    if (r.gtid_set_encoded_size > INT32_MAX) {
      engine_throw("mysql_binlog_open: the GTID set is too large");
    }
    if (calls) {
      c->log.fix_gtid_set = log_gtids;
    } else {
      c->log.gtid_set_arg =
          engine_data((int64_t)r.gtid_set_arg, r.gtid_set_encoded_size);
      if (r.gtid_set_encoded_size && !c->log.gtid_set_arg) {
        engine_trap();
      }
    }
    texts_keep(&c->log_data);
    at[0] = mysql_binlog_open(my, &c->log);
    c->replicating = !at[0];
  } else if (!c->replicating) {
    engine_throw("mysql_binlog_fetch: the binary log is not open");
  } else if (function == ZM_mysql_binlog_fetch) {
    at[0] = mysql_binlog_fetch(my, &c->log);
    r.size = at[0] ? 0 : c->log.size;
    r.buffer = r.size ? engine_copy(c->log.buffer, r.size) : 0;
    at[1] = (int64_t)r.buffer;
    engine_store(out, &r, sizeof r);
  } else {
    mysql_binlog_close(my, &c->log);
    c->replicating = false;
    at[0] = 0;
  }
  connection_state(c);
}

/* ---- statements ---- */

static Statement *statement_look(int64_t address) {
  Statement *s = object_pointer(address, ZM_STATEMENT);
  if (!s) {
    engine_throw("mysqlclient: this statement is not prepared");
  }
  return s;
}

/* The connection of a statement, or NULL after it was closed. */
static Connection *statement_connection(const Statement *s) {
  return s->st->mysql ? connection_of(s->st->mysql) : NULL;
}

static Statement *statement_at(int64_t address) {
  Statement *s = statement_look(address);
  connection_free(statement_connection(s));
  return s;
}

static void statement_state(int64_t address, const Statement *s) {
  MYSQL_STMT *st = s->st;
  int64_t state = address + ZM_STATEMENT_STATE;
  ZmStatement r = {.affected_rows = mysql_stmt_affected_rows(st),
                   .insert_id = mysql_stmt_insert_id(st),
                   .row_count = mysql_stmt_num_rows(st),
                   .parameter_count = (unsigned int)mysql_stmt_param_count(st),
                   .field_count = mysql_stmt_field_count(st),
                   .error_code = mysql_stmt_errno(st)};
  snprintf(r.sqlstate, sizeof r.sqlstate, "%s", mysql_stmt_sqlstate(st));
  engine_store(state, &r, offsetof(ZmStatement, error_text));
  text_store(state + (int64_t)offsetof(ZmStatement, error_text), sizeof r.error_text,
             mysql_stmt_error(st));
  Connection *c = statement_connection(s);
  if (c) {
    connection_state(c);
  }
}

/* at: MYSQL, statement, query, length, the three attributes. */
static void op_prepare(int64_t *at) {
  int64_t address = at[1];
  engine_bytes(address, ZM_STATEMENT_STATE + sizeof(ZmStatement));
  Statement *s = object_pointer(address, ZM_STATEMENT);
  const char *query = engine_data(at[2], (uint64_t)at[3]);
  if (s) {
    connection_free(statement_connection(s));
  } else {
    Connection *c = connection_at(at[0]);
    EngineObject *o = object_new(address, ZM_STATEMENT);
    s = calloc(1, sizeof *s);
    if (!s || !(s->st = mysql_stmt_init(&c->my))) {
      free(s);
      engine_throw("mysqlclient is out of memory");
    }
    o->pointer = s;
    bool longest = at[4] != 0;
    unsigned long cursor = (unsigned long)at[5], rows = (unsigned long)at[6];
    mysql_stmt_attr_set(s->st, STMT_ATTR_UPDATE_MAX_LENGTH, &longest);
    mysql_stmt_attr_set(s->st, STMT_ATTR_CURSOR_TYPE, &cursor);
    mysql_stmt_attr_set(s->st, STMT_ATTR_PREFETCH_ROWS, &rows);
  }
  at[0] = 0;
  if (query) {
    binding_free(&s->parameters);
    binding_free(&s->results);
    at[0] = mysql_stmt_prepare(s->st, query, (unsigned long)at[3]);
  }
  statement_state(address, s);
}

/* Copy the program's binds and give the library its own. */
static MYSQL_BIND *binding_new(Binding *b, int64_t address, uint64_t count) {
  const void *view = engine_bytes(address, count * sizeof(ZmBind));
  binding_free(b);
  MYSQL_BIND *binds = frame_alloc(count * sizeof *binds);
  if (count) {
    b->binds = malloc(count * sizeof *b->binds);
    b->values = calloc(count, sizeof *b->values);
    if (!b->binds || !b->values) {
      binding_free(b);
      engine_throw("mysqlclient is out of memory");
    }
    memcpy(b->binds, view, count * sizeof *b->binds);
    b->count = (unsigned int)count;
  }
  for (uint64_t i = 0; i < count; ++i) {
    binds[i] = bind_of(&b->binds[i], &b->values[i]);
  }
  return binds;
}

/* Point the library's record at the buffers of the program, where the next row goes. */
static void result_write(const ZmBind *in, MYSQL_BIND *out) {
  size_t size = type_size(in->buffer_type);
  if (in->length) {
    out->length = engine_bytes((int64_t)in->length, sizeof *out->length);
  }
  if (in->is_null) {
    out->is_null = engine_bytes((int64_t)in->is_null, sizeof *out->is_null);
  }
  if (in->error) {
    out->error = engine_bytes((int64_t)in->error, sizeof *out->error);
  }
  if (in->buffer_type != MYSQL_TYPE_NULL) {
    out->buffer = buffer_at(in->buffer, size ? size : in->buffer_length);
  }
}

static void results_write(Statement *s) {
  MYSQL_STMT *st = s->st;
  if (st->bind && st->bind_result_done) {
    for (unsigned int i = 0; i < s->results.count && i < st->field_count; ++i) {
      result_write(&s->results.binds[i], &st->bind[i]);
    }
  }
}

/* at: statement, function, then its arguments. */
static void op_statement(int64_t *at) {
  int64_t address = at[0];
  Statement *s =
      at[1] == ZM_mysql_stmt_sync ? statement_look(address) : statement_at(address);
  MYSQL_STMT *st = s->st;
  unsigned long number = (unsigned long)at[3];
  bool flag = number != 0;
  uint64_t index = 0;
  MYSQL_ROWS *row;
  switch (at[1]) {
  case ZM_mysql_stmt_execute:
    for (unsigned int i = 0; st->params && i < s->parameters.count; ++i) {
      parameter_read(&s->parameters.binds[i], &s->parameters.values[i], &st->params[i]);
    }
    results_write(s);
    at[0] = mysql_stmt_execute(st);
    break;
  case ZM_mysql_stmt_fetch:
    results_write(s);
    at[0] = mysql_stmt_fetch(st);
    break;
  case ZM_mysql_stmt_store_result:
    at[0] = mysql_stmt_store_result(st);
    break;
  case ZM_mysql_stmt_next_result:
    at[0] = mysql_stmt_next_result(st);
    binding_free(&s->results);
    break;
  case ZM_mysql_stmt_free_result:
    at[0] = mysql_stmt_free_result(st);
    break;
  case ZM_mysql_stmt_reset:
    at[0] = mysql_stmt_reset(st);
    break;
  case ZM_mysql_stmt_data_seek:
    mysql_stmt_data_seek(st, (uint64_t)at[2]);
    break;
  case ZM_mysql_stmt_row_seek:
  case ZM_mysql_stmt_row_tell:
    /* The program knows a row by its number. Zero is the end. */
    row = st->result.data;
    for (int64_t i = 1; row && i < at[2]; ++i) {
      row = row->next;
    }
    row = at[1] == ZM_mysql_stmt_row_tell ? mysql_stmt_row_tell(st)
                                          : mysql_stmt_row_seek(st, at[2] ? row : NULL);
    for (MYSQL_ROWS *next = st->result.data; row && next != row; next = next->next) {
      ++index;
    }
    at[0] = row ? (int64_t)index + 1 : 0;
    break;
  case ZM_mysql_stmt_attr_set:
    at[0] = mysql_stmt_attr_set(st, (enum enum_stmt_attr_type)at[2],
                                at[2] == STMT_ATTR_UPDATE_MAX_LENGTH
                                    ? (const void *)&flag
                                    : (const void *)&number);
    break;
  case ZM_mysql_stmt_close: {
    Connection *c = statement_connection(s);
    at[0] = object_end(object_at(address, ZM_STATEMENT));
    if (c) {
      connection_state(c);
    }
    return;
  }
  }
  if (at[1] == ZM_mysql_stmt_sync) {
    /* Whether the library took the statement away from its connection. */
    at[0] = !st->mysql;
  }
  statement_state(address, s);
}

/* at: statement, function, binds, count, names. For one column: its number, offset. */
static void op_bind(int64_t *at) {
  enum { PARAMETERS = 65535 };

  int64_t address = at[0], binds = at[2];
  Statement *s = statement_at(address);
  MYSQL_STMT *st = s->st;
  uint64_t count = 0;
  const char **names = NULL;
  switch (at[1]) {
  case ZM_mysql_stmt_bind_named_param:
    count = binds && at[3] > 0 ? (uint64_t)at[3] : 0;
    if (count > PARAMETERS) {
      engine_throw("mysql_stmt_bind_named_param: too many parameters");
    }
    names = engine_data(at[4], count * sizeof *names);
    for (uint64_t i = 0; names && i < count; ++i) {
      uint64_t name;
      memcpy(&name, &names[i], sizeof name);
      names[i] = engine_text((int64_t)name);
    }
    at[0] = mysql_stmt_bind_named_param(
        st, binds ? binding_new(&s->parameters, binds, count) : NULL,
        (unsigned int)count, names);
    break;
  case ZM_mysql_stmt_bind_param:
    count = binds ? mysql_stmt_param_count(st) : 0;
    at[0] = mysql_stmt_bind_param(st, binds ? binding_new(&s->parameters, binds, count)
                                            : NULL);
    break;
  case ZM_mysql_stmt_bind_result:
    count = mysql_stmt_field_count(st);
    if (count && !binds) {
      engine_trap();
    }
    at[0] = mysql_stmt_bind_result(st, binding_new(&s->results, binds, count));
    break;
  case ZM_mysql_stmt_fetch_column: {
    ZmBind in;
    Value value = {0};
    memcpy(&in, buffer_at((uint64_t)binds, sizeof in), sizeof in);
    MYSQL_BIND out = bind_of(&in, &value);
    out.length = NULL;
    result_write(&in, &out);
    at[0] =
        mysql_stmt_fetch_column(st, &out, (unsigned int)at[3], (unsigned long)at[4]);
    if (!in.error) {
      in.error = (uint64_t)binds + offsetof(ZmBind, error_value);
    }
    in.error_value = out.error_value;
    in.offset = out.offset;
    engine_store(binds, &in, sizeof in);
    break;
  }
  }
  if (at[0] && at[1] != ZM_mysql_stmt_fetch_column) {
    /* The library has dropped what it copied. */
    if (at[1] == ZM_mysql_stmt_bind_result) {
      st->bind_result_done = 0;
      binding_free(&s->results);
    } else {
      st->params = NULL;
      st->bind_param_done = false;
      binding_free(&s->parameters);
    }
  }
  statement_state(address, s);
}

/* Send a part of a parameter. at: statement, number, data, length. */
static void op_send(int64_t *at) {
  int64_t address = at[0];
  Statement *s = statement_at(address);
  if (at[1] >= 0 && at[1] < s->st->param_count &&
      (!s->st->params || at[1] >= s->parameters.count)) {
    engine_throw("mysql_stmt_send_long_data: bind the parameters first");
  }
  const char *data = engine_data(at[2], (uint64_t)at[3]);
  at[0] = mysql_stmt_send_long_data(s->st, (unsigned int)at[1], data ? data : "",
                                    (unsigned long)at[3]);
  statement_state(address, s);
}

/* at: statement. Returns the columns of its result like op_result. */
static void op_metadata(int64_t *at) {
  int64_t address = at[0];
  Statement *s = statement_at(address);
  MYSQL_RES *res = mysql_stmt_result_metadata(s->st);
  at[0] = 0;
  result_give(at, res);
  mysql_free_result(res);
  statement_state(address, s);
}

/* The longest value of each column. at: statement, array, count. */
static void op_lengths(int64_t *at) {
  Statement *s = statement_look(at[0]);
  for (int64_t i = 0; s->st->fields && i < at[2] && i < s->st->field_count; ++i) {
    uint64_t length = s->st->fields[i].max_length;
    engine_store(at[1] + i * (int64_t)sizeof length, &length, sizeof length);
  }
}

/* ---- plugins of a program ---- */

/* The library calls a plugin without data of its own, so each has its own functions. */
enum { SLOTS = 8 };

typedef struct {
  struct auth_plugin_t plugin;
  char *name, *author, *desc, *license;
  EngineCall *call;
} Slot;

static Slot slots[SLOTS];
static pthread_mutex_t slots_lock = PTHREAD_MUTEX_INITIALIZER;
/* The library holds a lock while it starts and ends plugins. */
static _Thread_local bool registering;

/* The packets of the authentication that runs now. */
typedef struct Channel {
  struct Channel *outer;
  MYSQL_PLUGIN_VIO *vio;
  ZxRuntime *runtime;
} Channel;

static _Thread_local Channel *channel;

static int slot_init(int i, char *error, size_t size) {
  uint32_t text = engine_frame ? engine_alloc(size) : 0;
  int64_t at[] = {text, (int64_t)size};
  int64_t status = 1;
  snprintf(error, size, "The plugin of the program failed");
  if (text) {
    text_store(text, size, "");
    if (call_run(slots[i].call, ZM_EVENT_PLUGIN_INIT, at, 2)) {
      status = at[0];
      const char *reason = engine_peek(text);
      if (reason && *reason) {
        snprintf(error, size, "%s", reason);
      }
    }
    engine_release(text);
  }
  return (int)status;
}

static int slot_deinit(int i) {
  int64_t at[] = {0};
  return call_run(slots[i].call, ZM_EVENT_PLUGIN_DEINIT, at, 1) ? (int)at[0] : 0;
}

/* The program's plugin gets the program's own address of a value. */
static int slot_option(int i, int event, const char *name, const void *value) {
  uint32_t text = engine_frame ? engine_copy_text(name) : 0;
  int64_t at[] = {text, (int64_t)(uintptr_t)value};
  int status = call_run(slots[i].call, event, at, 2) ? (int)at[0] : 1;
  if (engine_frame) {
    engine_release(text);
  }
  return status;
}

static int slot_authenticate(int i, MYSQL_PLUGIN_VIO *vio, MYSQL *my, int *result) {
  Connection *c = connection_of(my);
  int64_t at[] = {0, result != NULL, CR_ERROR};
  if (!c) {
    return result ? NET_ASYNC_ERROR : CR_ERROR;
  }
  at[0] = c->guest;
  Channel now = {channel, vio, c->runtime};
  channel = &now;
  c->callbacks++;
  int ok = call_run(slots[i].call, ZM_EVENT_PLUGIN_AUTHENTICATE, at, 3);
  c->callbacks--;
  channel = now.outer;
  if (!result) {
    return ok ? (int)at[0] : CR_ERROR;
  }
  *result = ok ? (int)at[2] : CR_ERROR;
  return ok ? (int)at[0] : NET_ASYNC_COMPLETE;
}

#define SLOT_LIST(X) X(0) X(1) X(2) X(3) X(4) X(5) X(6) X(7)
#define SLOT_FUNCTIONS(i)                                                              \
  static int slot_init_##i(char *error, size_t size, int count, va_list values) {      \
    (void)count;                                                                       \
    (void)values;                                                                      \
    return slot_init(i, error, size);                                                  \
  }                                                                                    \
  static int slot_deinit_##i(void) {                                                   \
    return slot_deinit(i);                                                             \
  }                                                                                    \
  static int slot_set_##i(const char *name, const void *value) {                       \
    return slot_option(i, ZM_EVENT_PLUGIN_SET, name, value);                           \
  }                                                                                    \
  static int slot_get_##i(const char *name, void *value) {                             \
    return slot_option(i, ZM_EVENT_PLUGIN_GET, name, value);                           \
  }                                                                                    \
  static int slot_run_##i(MYSQL_PLUGIN_VIO *vio, MYSQL *my) {                          \
    return slot_authenticate(i, vio, my, NULL);                                        \
  }                                                                                    \
  static enum net_async_status slot_start_##i(MYSQL_PLUGIN_VIO *vio, MYSQL *my,        \
                                              int *result) {                           \
    return (enum net_async_status)slot_authenticate(i, vio, my, result);               \
  }
SLOT_LIST(SLOT_FUNCTIONS)
#undef SLOT_FUNCTIONS

/* The functions of a slot. A plugin only gets those that the program has. */
static const struct auth_plugin_t slot_functions[SLOTS] = {
#define SLOT_ENTRY(i)                                                                  \
  {.init = slot_init_##i,                                                              \
   .deinit = slot_deinit_##i,                                                          \
   .options = slot_set_##i,                                                            \
   .get_options = slot_get_##i,                                                        \
   .authenticate_user = slot_run_##i,                                                  \
   .authenticate_user_nonblocking = slot_start_##i},
    SLOT_LIST(SLOT_ENTRY)
#undef SLOT_ENTRY
};

/* The program has ended, but the library keeps the plugin. */
static void registered_end(EngineCall *call) {
  pthread_mutex_lock(&slots_lock);
  for (int i = 0; i < SLOTS; ++i) {
    if (slots[i].call == call) {
      slots[i].call = NULL;
    }
  }
  pthread_mutex_unlock(&slots_lock);
  call_free(call);
}

static void slots_clear(void) {
  pthread_mutex_lock(&slots_lock);
  for (int i = 0; i < SLOTS; ++i) {
    free(slots[i].name);
    free(slots[i].author);
    free(slots[i].desc);
    free(slots[i].license);
    slots[i] = (Slot){0};
  }
  pthread_mutex_unlock(&slots_lock);
}

/* A place for a plugin: that of an ended program with the same name, or a free one. */
static int slot_find(const char *name) {
  int place = -1;
  for (int i = 0; i < SLOTS; ++i) {
    if (slots[i].name && !strcmp(slots[i].name, name)) {
      return i;
    }
    if (place < 0 && !slots[i].name) {
      place = i;
    }
  }
  return place;
}

static char *text_new(const char *text) {
  char *copy = strdup(text ? text : "");
  if (!copy) {
    engine_throw("mysqlclient is out of memory");
  }
  return copy;
}

/* at: MYSQL, address of a ZmPlugin. Its handle is the program's registration, which
 * starts with a function and a handle. Returns whether the library took the plugin. */
static void op_register(int64_t *at) {
  Connection *c = connection_at(at[0]);
  ZmPlugin in;
  memcpy(&in, buffer_at((uint64_t)at[1], sizeof in), sizeof in);
  if (in.type != MYSQL_CLIENT_AUTHENTICATION_PLUGIN) {
    engine_throw("mysql_client_register_plugin: only authentication plugins are "
                 "supported");
  }
  const char *name = engine_text((int64_t)in.name);
  const char *author = engine_text((int64_t)in.author);
  const char *desc = engine_text((int64_t)in.desc);
  const char *license = engine_text((int64_t)in.license);
  if (!name) {
    engine_throw("mysql_client_register_plugin: the plugin has no name");
  }
  int64_t registration = (int64_t)in.handle;
  engine_bytes(registration, 2 * ZM_HANDLE);
  pthread_mutex_lock(&slots_lock);
  int i = slot_find(name);
  bool ended = i >= 0 && slots[i].name && !slots[i].call;
  pthread_mutex_unlock(&slots_lock);
  if (i < 0) {
    engine_throw("mysql_client_register_plugin: too many plugins");
  }
  Slot *s = &slots[i];
  if (s->call) {
    /* The library reports that it has this plugin. */
    at[0] = mysql_client_register_plugin(
                &c->my, (struct st_mysql_client_plugin *)&s->plugin) != NULL;
    connection_state(c);
    return;
  }
  EngineObject *o = object_new(registration + ZM_HANDLE, ZM_REGISTERED);
  EngineCall *call = call_new(registration);
  s->call = call;
  if (!ended) {
    s->name = text_new(name);
    s->author = text_new(author);
    s->desc = text_new(desc);
    s->license = text_new(license);
  }
  struct auth_plugin_t p = slot_functions[i];
  p.type = in.type;
  p.interface_version = in.interface_version;
  p.name = s->name;
  p.author = s->author;
  p.desc = s->desc;
  memcpy(p.version, in.version, sizeof p.version);
  p.license = s->license;
  p.init = in.functions & ZM_PLUGIN_INIT ? p.init : NULL;
  p.deinit = in.functions & ZM_PLUGIN_DEINIT ? p.deinit : NULL;
  p.options = in.functions & ZM_PLUGIN_OPTIONS ? p.options : NULL;
  p.get_options = in.functions & ZM_PLUGIN_GET_OPTIONS ? p.get_options : NULL;
  p.authenticate_user_nonblocking =
      in.functions & ZM_PLUGIN_NONBLOCKING ? p.authenticate_user_nonblocking : NULL;
  s->plugin = p;
  registering = true;
  if (ended) {
    char error[512];
    at[0] = !p.init || !slot_init(i, error, sizeof error);
  } else {
    at[0] = mysql_client_register_plugin(
                &c->my, (struct st_mysql_client_plugin *)&s->plugin) != NULL;
  }
  registering = false;
  if (at[0]) {
    o->pointer = call;
  } else {
    s->call = NULL;
    call_free(call);
    if (!ended) {
      free(s->name);
      free(s->author);
      free(s->desc);
      free(s->license);
      *s = (Slot){0};
    }
  }
  connection_state(c);
}

/* The program's plugin behind one of the library, or 0. */
static int64_t slot_guest(const struct st_mysql_client_plugin *p) {
  for (int i = 0; i < SLOTS; ++i) {
    if ((const void *)&slots[i].plugin == (const void *)p) {
      const EngineCall *call = slots[i].call;
      return call && call->runtime == engine_frame->runtime ? call->guest : 0;
    }
  }
  return 0;
}

/* at: MYSQL, function, name, type, address of a ZmPlugin. Returns whether there is a
 * plugin. Its record has the program's registration, or a block with its texts. */
static void op_plugin(int64_t *at) {
  Connection *c = connection_at(at[0]);
  const char *name = engine_text(at[2]);
  int64_t out = at[4];
  buffer_at((uint64_t)out, sizeof(ZmPlugin));
  if (!name) {
    engine_throw("mysqlclient: the name of the plugin is missing");
  }
  const struct st_mysql_client_plugin *p =
      at[1] == ZM_mysql_client_find_plugin
          ? mysql_client_find_plugin(&c->my, name, (int)at[3])
          : mysql_load_plugin(&c->my, name, (int)at[3], 0);
  at[0] = p != NULL;
  at[1] = p ? slot_guest(p) : 0;
  for (Block b = {0}; p;) {
    ZmPlugin r = {.name = block_text(&b, p->name),
                  .author = block_text(&b, p->author),
                  .desc = block_text(&b, p->desc),
                  .license = block_text(&b, p->license),
                  .handle = (uint64_t)at[1],
                  .type = p->type,
                  .interface_version = p->interface_version,
                  .version = {p->version[0], p->version[1], p->version[2]},
                  .functions = (p->options ? ZM_PLUGIN_OPTIONS : 0) |
                               (p->get_options ? ZM_PLUGIN_GET_OPTIONS : 0)};
    if (b.to) {
      engine_store(out, &r, sizeof r);
      break;
    }
    uint32_t block = engine_alloc(b.used + 1);
    if (!block) {
      at[0] = 0;
      break;
    }
    b = (Block){engine_bytes(block, b.used), block, 0};
    at[2] = block;
  }
  connection_state(c);
}

/* An option of a plugin that takes a text. The type of a value is not known otherwise,
 * and some are native functions. */
static bool option_is_text(const char *plugin, const char *name) {
  static const char *const texts[][2] = {
      {"authentication_oci_client", "oci-config-file"},
      {"authentication_oci_client", "authentication-oci-client-config-profile"},
      {"authentication_openid_connect_client", "id-token-file"},
  };
  for (size_t i = 0; i < sizeof texts / sizeof *texts; ++i) {
    if (!strcmp(texts[i][0], plugin) && !strcmp(texts[i][1], name)) {
      return true;
    }
  }
  return false;
}

/* at: name, type, option, address of the value, whether to read it. */
static void op_plugin_option(int64_t *at) {
  const char *name = engine_text(at[0]), *option = engine_text(at[2]);
  bool get = at[4] != 0;
  MYSQL my;
  if (!name || !option) {
    engine_throw("mysql_plugin_options: a name is missing");
  }
  mysql_init(&my);
  struct st_mysql_client_plugin *p = mysql_client_find_plugin(&my, name, (int)at[1]);
  mysql_close(&my);
  at[0] = 1;
  if (!p || !(get ? (void *)p->get_options : (void *)p->options)) {
    return;
  }
  void *value = (void *)(uintptr_t)at[3];
  if (!slot_guest(p)) {
    if (get || !option_is_text(name, option)) {
      engine_throw("mysql_plugin_options: a ZX program cannot use this option");
    }
    value = engine_text(at[3]);
  }
  at[0] = get ? mysql_plugin_get_option(p, option, value)
              : mysql_plugin_options(p, option, value);
}

/* at: function, data or whether not to wait, length. Returns the status or the length.
 * at[1] is a copy of a packet, or the protocol, and at[2] its length or the socket. */
static void op_channel(int64_t *at) {
  if (!channel || channel->runtime != engine_frame->runtime) {
    engine_throw("mysqlclient: no authentication is running");
  }
  MYSQL_PLUGIN_VIO *vio = channel->vio;
  bool waits = at[3] != 0;
  int result = 0;
  if (at[0] == ZM_read_packet) {
    unsigned char *packet = NULL;
    if (waits) {
      at[0] = vio->read_packet_nonblocking(vio, &packet, &result);
    } else {
      result = vio->read_packet(vio, &packet);
      at[0] = result;
    }
    at[1] = result >= 0 && packet && !(waits && at[0] == NET_ASYNC_NOT_READY)
                ? engine_copy(packet, (size_t)result)
                : 0;
    at[2] = result;
  } else if (at[0] == ZM_write_packet) {
    int length = (int)at[2];
    const unsigned char *packet = engine_data(at[1], length > 0 ? (size_t)length : 0);
    if (waits) {
      at[0] = vio->write_packet_nonblocking(vio, packet, length, &result);
      at[2] = result;
    } else {
      at[0] = vio->write_packet(vio, packet, length);
    }
  } else {
    struct MYSQL_PLUGIN_VIO_INFO info = {0};
    vio->info(vio, &info);
    at[1] = info.protocol;
    at[2] = info.socket;
  }
}

/* ---- the library ---- */

/* at: function. Texts come back as copies. */
static void op_library(int64_t *at) {
  switch (at[0]) {
  case ZM_mysql_server_init:
    at[0] = mysql_server_init(0, NULL, NULL);
    break;
  case ZM_mysql_server_end:
    /* Other programs in this process can still be connected. */
    if (!atomic_load(&connection_count)) {
      registering = true;
      mysql_server_end();
      registering = false;
      slots_clear();
    }
    break;
  case ZM_mysql_thread_init:
    at[0] = mysql_thread_init();
    break;
  case ZM_mysql_thread_end:
    /* This thread can also run other programs. */
    mysql_thread_end();
    mysql_thread_init();
    break;
  case ZM_mysql_thread_safe:
    at[0] = mysql_thread_safe();
    break;
  case ZM_mysql_get_client_version:
    at[0] = (int64_t)mysql_get_client_version();
    break;
  case ZM_mysql_get_client_info:
    at[0] = engine_copy_text(mysql_get_client_info());
    break;
  case ZM_mysql_reset_server_public_key:
    mysql_reset_server_public_key();
    break;
  }
}

/* ---- options of a program ---- */

/* These functions are exported without a public header. */
typedef struct {
  size_t count;
  const char *name;
  const char **type_names;
  unsigned int *type_lengths;
} Names;

typedef struct {
  const char *name;
  int id;
  const char *comment;
  void *value, *maximum;
  Names *names;
  unsigned long type;
  int argument;
  long long preset, least;
  unsigned long long most;
  void *source;
  long block;
  void *data;
} Option;

typedef struct {
  void *block;
  char *start, *end;
  size_t block_size, first_size, limit, used;
  bool fails;
  void (*error)(void);
  unsigned int key;
} Pool;

typedef bool (*OptionRun)(int, const Option *, char *);
int handle_options(int *count, char ***values, const Option *options, OptionRun run);
int my_load_defaults(const char *file, const char **groups, int *count, char ***values,
                     Pool *pool, const char ***folders);
char *get_tty_password(const char *prompt);
void my_make_scrambled_password(char *to, const char *password, size_t length);

enum {
  VALUE_BOOL = 2,
  VALUE_INT,
  VALUE_UINT,
  VALUE_STRING = 9,
  VALUE_STRING_COPY,
  VALUE_DISABLED,
  VALUE_ENUM,
  VALUE_SET,
  VALUE_PASSWORD = 16,
  VALUE_TYPES = 127
};

/* A variable of the program. HOST is what the library sees, and WRITTEN what the
 * program got from it. */
typedef struct {
  uint32_t address;
  int type;
  uint64_t host, written;
} Variable;

/* The texts of a program's argument list, and the program's addresses of them. */
typedef struct {
  char **texts;
  uint32_t *addresses;
  size_t count;
} Arguments;

typedef struct {
  Arguments arguments;
  Variable *variables;
  size_t variable_count;
  const Option *options;
  uint32_t guest_options, call;
} Parser;

static _Thread_local Parser *parser;

static size_t value_size(int type) {
  return type <= 1 || type == VALUE_DISABLED ? 0
         : type == VALUE_BOOL                ? sizeof(bool)
         : type <= VALUE_UINT                ? sizeof(int)
                                             : sizeof(uint64_t);
}

static bool value_is_text(int type) {
  return type == VALUE_STRING || type == VALUE_STRING_COPY || type == VALUE_PASSWORD;
}

/* The arguments of a program. The array has room for a null pointer. */
static Arguments arguments_read(int64_t address, int64_t count) {
  if (count < 0 || count > INT16_MAX) {
    engine_throw("mysqlclient: too many arguments");
  }
  Arguments a = {.count = (size_t)count};
  engine_bytes(address, a.count * ENGINE_POINTER);
  a.texts = frame_alloc((a.count + 1) * sizeof *a.texts);
  a.addresses = frame_alloc((a.count + 1) * sizeof *a.addresses);
  for (size_t i = 0; i < a.count; ++i) {
    a.addresses[i] = engine_pointer_at(address + (int64_t)i * ENGINE_POINTER);
    a.texts[i] = engine_text(a.addresses[i]);
  }
  return a;
}

/* The program's address of a text inside its arguments, or 0. */
static uint32_t arguments_find(const Arguments *a, char *const *texts,
                               const char *text) {
  for (size_t i = 0; text && i < a->count; ++i) {
    if (texts[i] && text >= texts[i] && text <= texts[i] + strlen(texts[i])) {
      return a->addresses[i] + (uint32_t)(text - texts[i]);
    }
  }
  return 0;
}

/* Give the program the values that the library has set. */
static void variables_write(const Parser *p, char *const *texts) {
  for (size_t i = 0; i < p->variable_count; ++i) {
    Variable *v = &p->variables[i];
    if (!v->address || v->host == v->written) {
      continue;
    }
    v->written = v->host;
    if (value_is_text(v->type)) {
      const char *text = (const char *)(uintptr_t)v->host;
      uint32_t address = arguments_find(&p->arguments, texts, text);
      if (!address && v->type == VALUE_STRING_COPY) {
        address = engine_copy_text(text);
      }
      /* Otherwise it is the preset, which the library does not read. */
      engine_store_pointer(v->address, address ? address : (uint32_t)v->host);
    } else {
      engine_store(v->address, &v->host, value_size(v->type));
    }
  }
}

/* The library reorders its list of arguments, so texts are found in this one. */
static _Thread_local char *const *parser_texts;

static bool option_run(int id, const Option *option, char *argument) {
  Parser *p = parser;
  if (!p->call || !engine_frame) {
    return false;
  }
  variables_write(p, parser_texts);
  uint32_t address = arguments_find(&p->arguments, parser_texts, argument);
  uint32_t copy = argument && !address ? engine_copy_text(argument) : 0;
  int64_t at[] = {id,
                  p->guest_options + (option - p->options) * (int64_t)sizeof(ZmOption),
                  address ? address : copy};
  bool stop = !engine_run(p->call, ZM_EVENT_ARGUMENT, at, 3) || at[0];
  engine_release(copy);
  return stop;
}

static void *variable_new(Parser *p, uint64_t address, int type) {
  size_t size = value_size(type);
  if (!address || !size) {
    return NULL;
  }
  for (size_t i = 0; i < p->variable_count; ++i) {
    if (p->variables[i].address == address) {
      return &p->variables[i].host;
    }
  }
  Variable *v = &p->variables[p->variable_count++];
  const void *view = engine_bytes((int64_t)address, size);
  *v = (Variable){.address = (uint32_t)address, .type = type};
  if (!value_is_text(type)) {
    memcpy(&v->host, view, size);
  }
  v->written = v->host;
  return &v->host;
}

static Names *names_read(uint64_t address) {
  if (!address) {
    return NULL;
  }
  ZmNames in;
  memcpy(&in, engine_bytes((int64_t)address, sizeof in), sizeof in);
  Arguments a = arguments_read((int64_t)in.type_names, in.count);
  Names *names = frame_alloc(sizeof *names);
  names->count = in.count;
  names->name = engine_text((int64_t)in.name);
  names->type_names = (const char **)a.texts;
  names->type_lengths =
      engine_data((int64_t)in.type_lengths, (uint64_t)in.count * sizeof(unsigned int));
  return names;
}

/* at: address of the count, address of the list, options, registration or 0. */
static void op_arguments(int64_t *at) {
  enum { OPTIONS = 4096 };

  int count;
  memcpy(&count, buffer_at((uint64_t)at[0], sizeof count), sizeof count);
  int64_t list = engine_pointer_at(at[1]);
  Parser p = {.arguments = arguments_read(list, count),
              .guest_options = (uint32_t)at[2],
              .call = (uint32_t)at[3]};
  size_t option_count = 0;
  for (;; ++option_count) {
    ZmOption in;
    memcpy(&in, buffer_at((uint64_t)at[2] + option_count * sizeof in, sizeof in),
           sizeof in);
    if (!in.name) {
      break;
    }
    if (option_count == OPTIONS) {
      engine_throw("handle_options: too many options");
    }
  }
  const ZmOption *in = engine_data(at[2], (option_count + 1) * sizeof *in);
  Option *options = frame_alloc((option_count + 1) * sizeof *options);
  p.variables = frame_alloc(2 * (option_count + 1) * sizeof *p.variables);
  p.options = options;
  for (size_t i = 0; i < option_count; ++i) {
    int type = (int)(in[i].var_type & VALUE_TYPES);
    if (in[i].var_type > VALUE_TYPES || type > VALUE_PASSWORD) {
      engine_throw("handle_options: this type of variable is not supported");
    }
    Names *names = names_read(in[i].typelib);
    if (!names && (type == VALUE_ENUM || type == VALUE_SET || type == VALUE_SET + 2)) {
      engine_throw("handle_options: the names of a value are missing");
    }
    long long preset = in[i].def_value;
    if (type == VALUE_STRING_COPY) {
      preset = (long long)(intptr_t)engine_text(preset);
    }
    options[i] = (Option){.name = engine_text((int64_t)in[i].name),
                          .id = in[i].id,
                          .comment = engine_text((int64_t)in[i].comment),
                          .value = variable_new(&p, in[i].value, type),
                          .maximum = variable_new(&p, in[i].u_max_value, type),
                          .names = names,
                          .type = (unsigned long)type,
                          .argument = in[i].arg_type,
                          .preset = preset,
                          .least = in[i].min_value,
                          .most = in[i].max_value,
                          .block = (long)in[i].block_size};
  }
  char **values = frame_alloc((p.arguments.count + 1) * sizeof *values);
  memcpy(values, p.arguments.texts, p.arguments.count * sizeof *values);
  char **rest = values;
  int64_t count_address = at[0], list_address = at[1];
  Parser *outer = parser;
  char *const *outer_texts = parser_texts;
  parser = &p;
  parser_texts = p.arguments.texts;
  at[0] = handle_options(&count, &rest, options, option_run);
  variables_write(&p, p.arguments.texts);
  parser = outer;
  parser_texts = outer_texts;
  for (size_t i = 0; i < p.arguments.count; ++i) {
    engine_store_pointer(list + (int64_t)i * ENGINE_POINTER,
                         arguments_find(&p.arguments, p.arguments.texts, values[i]));
  }
  engine_store(count_address, &count, sizeof count);
  engine_store_pointer(list_address,
                       (uint32_t)(list + (rest - values) * (int64_t)ENGINE_POINTER));
}

/* A list of texts in a block of the program, with a null pointer at the end. Texts that
 * the program passed keep their addresses. */
static uint64_t list_put(Block *b, const Arguments *old, char *const *texts,
                         size_t count) {
  uint64_t at = block_put(b, NULL, (count + 1) * sizeof(uint64_t), 8);
  for (size_t i = 0; i < count; ++i) {
    uint64_t text = old ? arguments_find(old, old->texts, texts[i]) : 0;
    text = text ? text : block_text(b, texts[i]);
    if (b->to) {
      memcpy(b->to + (at - b->base) + i * sizeof text, &text, sizeof text);
    }
  }
  if (b->to) {
    memset(b->to + (at - b->base) + count * sizeof(uint64_t), 0, sizeof(uint64_t));
  }
  return at;
}

/* at: file, groups, address of the count, address of the list, the program's MEM_ROOT,
 * address for the folders or 0. */
static void op_defaults(int64_t *at) {
  enum { ROOM = 256 * 1024 };

  int count;
  int64_t count_address = at[2], list_address = at[3], pool_address = at[4];
  int64_t folders_address = at[5];
  const char *file = engine_text(at[0]);
  int64_t group_count = 0;
  while (at[1] && engine_pointer_at(at[1] + group_count * ENGINE_POINTER)) {
    ++group_count;
  }
  Arguments groups = arguments_read(at[1], group_count);
  memcpy(&count, buffer_at((uint64_t)count_address, sizeof count), sizeof count);
  Arguments a = arguments_read(engine_pointer_at(list_address), count);
  uint64_t *pool = buffer_at((uint64_t)pool_address, 7 * sizeof *pool);
  uint64_t before = pool[0];
  if (!file || !a.count) {
    engine_throw("my_load_defaults: the file or the name of the program is missing");
  }
  /* The library takes its memory from this block, which ends with the operation. */
  char *room = frame_alloc(ROOM);
  Pool memory = {
      .start = room, .end = room + ROOM, .block_size = ROOM, .first_size = ROOM};
  char **values = a.texts;
  const char **folders = NULL;
  at[0] = my_load_defaults(file, (const char **)groups.texts, &count, &values, &memory,
                           folders_address ? &folders : NULL);
  if (at[0]) {
    return;
  }
  size_t folder_count = 0;
  while (folders && folders[folder_count]) {
    ++folder_count;
  }
  uint64_t list = 0, names = 0;
  for (Block b = {0};;) {
    /* Like the blocks of a MEM_ROOT: the block before it, then its own end. */
    uint64_t head[2] = {before, 0};
    block_put(&b, head, sizeof head, 8);
    list = list_put(&b, &a, values, (size_t)count);
    names = folders ? list_put(&b, NULL, (char *const *)folders, folder_count) : 0;
    if (b.to) {
      uint64_t end = b.base + b.used;
      memcpy(b.to + sizeof end, &end, sizeof end);
      break;
    }
    uint32_t block = engine_alloc(b.used + 1);
    if (!block) {
      engine_throw("my_load_defaults: the program is out of memory");
    }
    b = (Block){engine_bytes(block, b.used), block, 0};
    engine_store_pointer(pool_address, block);
  }
  engine_store(count_address, &count, sizeof count);
  engine_store_pointer(list_address, (uint32_t)list);
  if (folders_address) {
    engine_store_pointer(folders_address, (uint32_t)names);
  }
}

/* at: prompt, or a password with its length and a destination. */
static void op_password(int64_t *at) {
  if (at[1]) {
    char to[1024] = "";
    const char *password = engine_data(at[0], (uint64_t)at[2]);
    if (!password) {
      engine_trap();
    }
    my_make_scrambled_password(to, password, (size_t)at[2]);
    engine_store(at[1], to, strlen(to) + 1);
  } else {
    at[0] = engine_copy_text(get_tty_password(engine_text(at[0])));
  }
}

/* While the library holds its lock for plugins, it cannot start another one. */
static bool operation_waits(int operation) {
  switch (operation) {
  case ZM_OP_CONNECT:
  case ZM_OP_PLUGIN:
  case ZM_OP_PLUGIN_OPTION:
  case ZM_OP_REGISTER:
  case ZM_OP_LIBRARY:
    return true;
  }
  return false;
}

static ZxValue engine_native(ZxRuntime *r, ZxValue self, const ZxValue *args,
                             size_t count) {
#define ENGINE_ENTRY(name, function) op_##function,
  static void (*const operations[])(int64_t *) = {ZM_OPERATIONS(ENGINE_ENTRY)};
#undef ENGINE_ENTRY
  (void)self;
  if (count != 2 || args[0].type != ZX_NUMBER || !(args[0].number >= 0) ||
      args[0].number >= ZM_OP_COUNT || args[1].type != ZX_NUMBER ||
      !(args[1].number > 0 && args[1].number <= UINT32_MAX)) {
    zx_throw(r, zx_utf8(r, "mysql.engine: unknown operation"));
  }
  int operation = (int)args[0].number;
  uint32_t address = (uint32_t)args[1].number;
  int64_t at[ZM_SLOTS];
  EngineFrame f;
  engine_enter(r, &f);
  memcpy(at, engine_bytes(address, sizeof at), sizeof at);
  if (registering && operation_waits(operation)) {
    engine_throw("mysqlclient: a plugin cannot do this while it starts or ends");
  }
  operations[operation](at);
  engine_store(address, at, sizeof at);
  if (connections_ended) {
    connections_sweep();
  }
  engine_leave(&f);
  return zx_void();
}

/* The provider of the client in client/, which will replace this one. */
void zx_mysql_host_register(ZxRuntime *r, void *platform);

void zx_mysql_register(ZxRuntime *r, void *platform) {
  zx_mysql_host_register(r, platform);
  zx_register_native(r, "mysql.engine", engine_native);
}
