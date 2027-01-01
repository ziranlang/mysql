#ifndef ZIRAN_MYSQL_MARIADB_H
#define ZIRAN_MYSQL_MARIADB_H

/* The functions that only MariaDB's client has. */
#include "async.h"

typedef MY_CHARSET_INFO MARIADB_CHARSET_INFO;

/* ---- options ---- */

static inline int mysql_optionsv(MYSQL *m, enum mysql_option option, const void *arg,
                                 ...) {
  va_list args;
  va_start(args, arg);
  int failed;
  if (option == MYSQL_OPT_CONNECT_ATTR_ADD || option == MYSQL_OPT_USER_PASSWORD) {
    failed = mysql_options4(m, option, arg, va_arg(args, const void *));
  } else if (option == MARIADB_OPT_PROXY_HEADER) {
    size_t size = va_arg(args, size_t);
    void *copy = arg && size ? malloc(size) : NULL;
    failed = arg && size && !copy ? zm_fail(m, 2008) : 0;
    if (copy) {
      memcpy(copy, arg, size);
    }
    if (!failed) {
      free(m->proxy);
      m->proxy = copy;
      m->proxy_size = copy ? size : 0;
    }
  } else if (option == MARIADB_OPT_STATUS_CALLBACK) {
    failed = zm_no_function(m);
  } else if (option == MARIADB_OPT_RPL_REGISTER_REPLICA) {
    failed = !zm_keep(&m->replica_host, arg) && zm_fail(m, 2008);
    m->replica_port = va_arg(args, unsigned int);
  } else {
    failed = mysql_options(m, option, arg);
  }
  va_end(args);
  return failed;
}

/* Lists have more arguments: the texts of the entries, for attributes their values too,
 * and the number of entries. */
static inline int mysql_get_optionv(MYSQL *m, enum mysql_option option, void *arg,
                                    ...) {
  bool attributes = option == MYSQL_OPT_CONNECT_ATTRS;
  if (option == MYSQL_OPT_NONBLOCK) {
    *(bool *)arg = m->settings[option].flag;
    return 0;
  }
  if (!attributes && option != MYSQL_INIT_COMMAND) {
    return mysql_get_option(m, option, arg);
  }
  va_list args;
  va_start(args, arg);
  char **texts = NULL, **values = NULL;
  char ***more = attributes ? va_arg(args, char ***) : NULL;
  int *count = va_arg(args, int *), found = 0;
  va_end(args);
  option = attributes ? MYSQL_OPT_CONNECT_ATTR_ADD : option;
  for (const ZmListed *l = m->listed; l; l = l->next) {
    found += l->option == option;
  }
  if (attributes) {
    /* The program brings the memory, for as many as it says. */
    texts = arg ? *(char ***)arg : NULL;
    values = more ? *more : NULL;
    found = texts && *count < found ? *count : found;
  } else {
    free(m->commands);
    texts = m->commands = calloc((size_t)found + 1, sizeof *texts);
    *(char ***)arg = texts;
    if (!texts) {
      return zm_fail(m, 2008);
    }
  }
  int i = 0;
  for (ZmListed *l = m->listed; l && i < found; l = l->next) {
    if (l->option == option) {
      if (texts) {
        texts[i] = l->text;
      }
      if (values) {
        values[i] = l->value;
      }
      i++;
    }
  }
  *count = found;
  return 0;
}

/* ---- the connection ---- */

/* Connect with a text like "host=example.org;user=reader;ssl_enforce=1". */
static inline MYSQL *mariadb_connect(MYSQL *m, const char *text) {
  return mysql_real_connect(m, text, NULL, NULL, NULL, 0, NULL, 0);
}

static inline bool mariadb_connection(MYSQL *m) {
  return m->mariadb;
}

/* The kind of the server: MariaDB or MySQL. */
static inline const char *mysql_get_server_name(MYSQL *m) {
  return m->mariadb ? "MariaDB" : "MySQL";
}

/* Deprecated. MariaDB's library converts no text either, unless it is built for it. */
static inline size_t mariadb_convert_string(const char *from, size_t *from_size,
                                            MARIADB_CHARSET_INFO *from_charset,
                                            char *to, size_t *to_size,
                                            MARIADB_CHARSET_INFO *to_charset,
                                            int *error) {
  (void)from, (void)from_size, (void)from_charset;
  (void)to, (void)to_size, (void)to_charset;
  *error = ENOTSUP;
  return (size_t)-1;
}

/* Let everything that uses the connection fail, also in another thread. */
static inline int mariadb_cancel(MYSQL *m) {
  int64_t at[ZM_SLOTS] = {m ? ZSQL_ADDRESS(&m->link.socket) : 0};
  return !m || !m->link.open || zm_host(ZM_OP_STOP, at) != 0;
}

static inline bool mariadb_reconnect(MYSQL *m) {
  if (!m->login || !m->settings[MYSQL_OPT_RECONNECT].flag) {
    return zm_fail(m, 2006);
  }
  zm_block(m);
  zm_end_rows(m);
  zm_detach_statements(m, "mariadb_reconnect");
  return zm_connect(m) != NET_ASYNC_COMPLETE;
}

/* ---- packets ---- */

static inline unsigned long mysql_net_read_packet(MYSQL *m) {
  zm_block(m);
  return zm_receive(m) == NET_ASYNC_COMPLETE ? (unsigned long)zm_left(&m->link.packet)
                                             : (unsigned long)-1;
}

#define MARIADB_LENENC_FORBID_NULL 1

enum { MARIADB_LENENC_OK, MARIADB_LENENC_NULL, MARIADB_LENENC_ERROR };

/* Read a length, and go on to the first byte after it. */
static inline int mariadb_net_field_length(unsigned char **packet,
                                           const unsigned char *end, int flags,
                                           unsigned long *length) {
  bool null = false;
  ZmReader r = zm_reader(*packet, *packet < end ? (size_t)(end - *packet) : 0);
  uint64_t value = zm_length(&r, &null);
  if (r.bad || value != (unsigned long)value ||
      (null && (flags & MARIADB_LENENC_FORBID_NULL))) {
    return MARIADB_LENENC_ERROR;
  }
  *packet += r.at - *packet;
  *length = null ? 0 : (unsigned long)value;
  return null ? MARIADB_LENENC_NULL : MARIADB_LENENC_OK;
}

/* The same without a limit, so only for packets that the program made itself. */
static inline unsigned long mysql_net_field_length(unsigned char **packet) {
  unsigned long length = 0;
  return mariadb_net_field_length(packet, *packet + 9, 0, &length) == MARIADB_LENENC_OK
             ? length
             : (unsigned long)-1;
}

/* ---- columns ---- */

enum mariadb_field_attr_t {
  MARIADB_FIELD_ATTR_DATA_TYPE_NAME,
  MARIADB_FIELD_ATTR_FORMAT_NAME
};

static inline int mariadb_field_attr(MARIADB_CONST_STRING *attr, const MYSQL_FIELD *f,
                                     enum mariadb_field_attr_t type) {
  const ZmFieldMore *more = f->extension;
  bool there = more && (unsigned)type < 2 && more->text[type];
  attr->str = there ? more->text[type] : NULL;
  attr->length = there ? more->size[type] : 0;
  return !there;
}

/* ---- prepared statements ---- */

static inline int mariadb_stmt_execute_direct(MYSQL_STMT *stmt, const char *sql,
                                              size_t size) {
  return mysql_stmt_prepare(
             stmt, sql, size == (size_t)-1 ? (unsigned long)-1 : (unsigned long)size) ||
         mysql_stmt_execute(stmt);
}

static inline MYSQL_FIELD *mariadb_stmt_fetch_fields(MYSQL_STMT *stmt) {
  return stmt->columns ? stmt->columns->fields : NULL;
}

/* ---- what the client and the connection know ---- */

enum mariadb_value {
  MARIADB_CHARSET_NAME,
  MARIADB_CLIENT_ERRORS,
  MARIADB_CLIENT_VERSION,
  MARIADB_CLIENT_VERSION_ID,
  MARIADB_CONNECTION_ASYNC_TIMEOUT,
  MARIADB_CONNECTION_ASYNC_TIMEOUT_MS,
  MARIADB_CONNECTION_MARIADB_CHARSET_INFO,
  MARIADB_CONNECTION_ERROR,
  MARIADB_CONNECTION_ERROR_ID,
  MARIADB_CONNECTION_HOST,
  MARIADB_CONNECTION_INFO,
  MARIADB_CONNECTION_PORT,
  MARIADB_CONNECTION_PROTOCOL_VERSION_ID,
  MARIADB_CONNECTION_PVIO_TYPE,
  MARIADB_CONNECTION_SCHEMA,
  MARIADB_CONNECTION_SERVER_TYPE,
  MARIADB_CONNECTION_SERVER_VERSION,
  MARIADB_CONNECTION_SERVER_VERSION_ID,
  MARIADB_CONNECTION_SOCKET,
  MARIADB_CONNECTION_SQLSTATE,
  MARIADB_CONNECTION_SSL_CIPHER,
  MARIADB_CONNECTION_TLS_VERSION,
  MARIADB_CONNECTION_TLS_VERSION_ID,
  MARIADB_CONNECTION_UNIX_SOCKET,
  MARIADB_CONNECTION_USER,
  MARIADB_MAX_ALLOWED_PACKET,
  MARIADB_NET_BUFFER_LENGTH,
  MARIADB_CONNECTION_SERVER_STATUS,
  MARIADB_CONNECTION_SERVER_CAPABILITIES,
  MARIADB_CONNECTION_EXTENDED_SERVER_CAPABILITIES,
  MARIADB_CONNECTION_CLIENT_CAPABILITIES,
  MARIADB_TLS_LIBRARY,
  MARIADB_TLS_PEER_CERT_INFO,
  MARIADB_TLS_VERIFY_STATUS
};

/* Values that are a text. */
static inline bool zm_text_value(MYSQL *m, enum mariadb_value value, const char **to) {
  switch (value) {
  case MARIADB_CLIENT_VERSION:
    *to = mysql_get_client_info();
    return true;
  case MARIADB_TLS_LIBRARY:
    *to = "OpenSSL";
    return true;
  default:
    break;
  }
  if (!m) {
    return false;
  }
  switch (value) {
  case MARIADB_CONNECTION_ERROR:
    *to = mysql_error(m);
    return true;
  case MARIADB_CONNECTION_HOST:
    *to = m->host;
    return true;
  case MARIADB_CONNECTION_INFO:
    *to = mysql_info(m);
    return true;
  case MARIADB_CONNECTION_SCHEMA:
    *to = m->db;
    return true;
  case MARIADB_CONNECTION_SERVER_TYPE:
    *to = mysql_get_server_name(m);
    return true;
  case MARIADB_CONNECTION_SERVER_VERSION:
    *to = m->server_version;
    return true;
  case MARIADB_CONNECTION_SQLSTATE:
    *to = mysql_sqlstate(m);
    return true;
  case MARIADB_CONNECTION_SSL_CIPHER:
    *to = mysql_get_ssl_cipher(m);
    return true;
  case MARIADB_CONNECTION_TLS_VERSION:
    free(m->tls_version);
    m->tls_version = ZSQL_POINTER(char *, zm_peer(m, ZM_PEER_VERSION, NULL));
    *to = m->tls_version;
    return true;
  case MARIADB_CONNECTION_UNIX_SOCKET:
    *to = m->unix_socket;
    return true;
  case MARIADB_CONNECTION_USER:
    *to = m->user;
    return true;
  default:
    return false;
  }
}

/* Values that are an unsigned int. */
static inline bool zm_number_value(MYSQL *m, enum mariadb_value value,
                                   unsigned int *to) {
  if (value == MARIADB_CLIENT_VERSION_ID) {
    *to = (unsigned int)mysql_get_client_version();
    return true;
  }
  if (!m) {
    return false;
  }
  switch (value) {
  case MARIADB_CONNECTION_ASYNC_TIMEOUT:
    *to = mysql_get_timeout_value(m);
    return true;
  case MARIADB_CONNECTION_ASYNC_TIMEOUT_MS:
    *to = mysql_get_timeout_value_ms(m);
    return true;
  case MARIADB_CONNECTION_ERROR_ID:
    *to = mysql_errno(m);
    return true;
  case MARIADB_CONNECTION_PORT:
    *to = m->port;
    return true;
  case MARIADB_CONNECTION_PROTOCOL_VERSION_ID:
    *to = mysql_get_proto_info(m);
    return true;
  case MARIADB_CONNECTION_SERVER_VERSION_ID:
    *to = (unsigned int)mysql_get_server_version(m);
    return true;
  case MARIADB_CONNECTION_SERVER_STATUS:
    *to = m->server_status;
    return true;
  default:
    return false;
  }
}

/* Store what VALUE names at ARG. Returns true for a value that does not exist. */
static inline bool mariadb_get_infov(MYSQL *m, enum mariadb_value value, void *arg,
                                     ...) {
  const char *text = NULL;
  unsigned int number = 0;
  if (!arg) {
    return true;
  }
  if (zm_text_value(m, value, &text)) {
    *(const char **)arg = text;
    return false;
  }
  if (zm_number_value(m, value, &number)) {
    *(unsigned int *)arg = number;
    return false;
  }
  if (value == MARIADB_CHARSET_NAME) {
    /* The name of the character set follows. */
    va_list args;
    va_start(args, arg);
    const char *name = va_arg(args, const char *);
    va_end(args);
    *(const MARIADB_CHARSET_INFO **)arg = name ? zm_charset_named(name) : NULL;
    return !*(const MARIADB_CHARSET_INFO **)arg;
  }
  if (value == MARIADB_MAX_ALLOWED_PACKET || value == MARIADB_NET_BUFFER_LENGTH) {
    unsigned long size = 0;
    enum mysql_option option = value == MARIADB_NET_BUFFER_LENGTH
                                   ? MYSQL_OPT_NET_BUFFER_LENGTH
                                   : MYSQL_OPT_MAX_ALLOWED_PACKET;
    bool failed = !m || mysql_get_option(m, option, &size);
    *(size_t *)arg = (size_t)size;
    return failed;
  }
  if (!m) {
    return true;
  }
  switch (value) {
  case MARIADB_CONNECTION_MARIADB_CHARSET_INFO:
    *(const MARIADB_CHARSET_INFO **)arg = m->charset;
    return !m->charset;
  case MARIADB_CONNECTION_SERVER_CAPABILITIES:
    *(unsigned long *)arg = m->server_capabilities;
    return false;
  case MARIADB_CONNECTION_EXTENDED_SERVER_CAPABILITIES:
    *(unsigned long *)arg = m->extended_capabilities;
    return false;
  case MARIADB_CONNECTION_CLIENT_CAPABILITIES:
    *(unsigned long *)arg = m->client_flag;
    return false;
  case MARIADB_CONNECTION_SOCKET:
    *(my_socket *)arg = mysql_get_socket(m);
    return false;
  default:
    return true;
  }
}

static inline bool mariadb_get_info(MYSQL *m, enum mariadb_value value, void *arg) {
  return mariadb_get_infov(m, value, arg);
}
#endif
