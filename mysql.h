#ifndef ZIRAN_MYSQL_H
#define ZIRAN_MYSQL_H

#include "mysql_strings.h"
#include "mysql_results.h"
#include "engine_ops.h"
#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>
#if !__STDC_HOSTED__ && !defined(__GNUC__) && !defined(__clang__) && !defined(_MSC_VER)
/* A ZX image connects through the provider. */
#define ZIRAN_MYSQL_ENGINE
#include <zx.h>
#endif

/* MySQL 8.4 option numbers. */
enum mysql_option {
  MYSQL_OPT_CONNECT_TIMEOUT = 0,
  MYSQL_OPT_COMPRESS,
  MYSQL_OPT_NAMED_PIPE,
  MYSQL_INIT_COMMAND,
  MYSQL_READ_DEFAULT_FILE,
  MYSQL_READ_DEFAULT_GROUP,
  MYSQL_SET_CHARSET_DIR,
  MYSQL_SET_CHARSET_NAME,
  MYSQL_OPT_LOCAL_INFILE,
  MYSQL_OPT_PROTOCOL,
  MYSQL_SHARED_MEMORY_BASE_NAME,
  MYSQL_OPT_READ_TIMEOUT,
  MYSQL_OPT_WRITE_TIMEOUT,
  MYSQL_OPT_USE_RESULT,
  MYSQL_REPORT_DATA_TRUNCATION,
  MYSQL_OPT_RECONNECT,
  MYSQL_PLUGIN_DIR,
  MYSQL_DEFAULT_AUTH,
  MYSQL_OPT_BIND,
  MYSQL_OPT_SSL_KEY,
  MYSQL_OPT_SSL_CERT,
  MYSQL_OPT_SSL_CA,
  MYSQL_OPT_SSL_CAPATH,
  MYSQL_OPT_SSL_CIPHER,
  MYSQL_OPT_SSL_CRL,
  MYSQL_OPT_SSL_CRLPATH,
  MYSQL_OPT_CONNECT_ATTR_RESET,
  MYSQL_OPT_CONNECT_ATTR_ADD,
  MYSQL_OPT_CONNECT_ATTR_DELETE,
  MYSQL_SERVER_PUBLIC_KEY,
  MYSQL_ENABLE_CLEARTEXT_PLUGIN,
  MYSQL_OPT_CAN_HANDLE_EXPIRED_PASSWORDS,
  MYSQL_OPT_MAX_ALLOWED_PACKET,
  MYSQL_OPT_NET_BUFFER_LENGTH,
  MYSQL_OPT_TLS_VERSION,
  MYSQL_OPT_SSL_MODE,
  MYSQL_OPT_GET_SERVER_PUBLIC_KEY,
  MYSQL_OPT_RETRY_COUNT,
  MYSQL_OPT_OPTIONAL_RESULTSET_METADATA,
  MYSQL_OPT_SSL_FIPS_MODE,
  MYSQL_OPT_TLS_CIPHERSUITES,
  MYSQL_OPT_COMPRESSION_ALGORITHMS,
  MYSQL_OPT_ZSTD_COMPRESSION_LEVEL,
  MYSQL_OPT_LOAD_DATA_LOCAL_DIR,
  MYSQL_OPT_USER_PASSWORD,
  MYSQL_OPT_SSL_SESSION_DATA,
  MYSQL_OPT_TLS_SNI_SERVERNAME
};

enum mysql_protocol_type {
  MYSQL_PROTOCOL_DEFAULT,
  MYSQL_PROTOCOL_TCP,
  MYSQL_PROTOCOL_SOCKET,
  MYSQL_PROTOCOL_PIPE,
  MYSQL_PROTOCOL_MEMORY
};

enum mysql_ssl_mode {
  SSL_MODE_DISABLED = 1,
  SSL_MODE_PREFERRED,
  SSL_MODE_REQUIRED,
  SSL_MODE_VERIFY_CA,
  SSL_MODE_VERIFY_IDENTITY
};

/* Options that add to earlier ones wait in this list until the client connects. */
typedef struct zx_mysql_later {
  struct zx_mysql_later *next;
  enum mysql_option option;
  unsigned int factor;
  char text[];
} zx_mysql_later;

typedef struct zx_mysql_attribute {
  struct zx_mysql_attribute *next;
  size_t encoded_size;
  char *key, *value;
} zx_mysql_attribute;

typedef union zx_mysql_setting {
  char *text;
  unsigned int number;
  unsigned long bytes;
  bool flag;
} zx_mysql_setting;

typedef struct MYSQL_STMT MYSQL_STMT;

typedef struct character_set {
  unsigned int number, state;
  const char *csname, *name, *comment, *dir;
  unsigned int mbminlen, mbmaxlen;
} MY_CHARSET_INFO;

enum { SERVER_MORE_RESULTS_EXISTS = 8 };

typedef struct st_mysql MYSQL;

/* What the functions below need from the provider. A MYSQL has these once it connects,
 * so a program that never does runs without the library. */
struct zx_mysql_live {
  int (*option)(MYSQL *, enum mysql_option, const void *, const void *);
  int (*get_option)(MYSQL *, enum mysql_option, void *);
  const MY_CHARSET_INFO *(*charset)(MYSQL *);
  int (*set_charset)(MYSQL *, const char *);
  unsigned long (*escape)(MYSQL *, char *, const char *, unsigned long, char);
  void (*close)(MYSQL *);
  int (*statement)(MYSQL_STMT *, int function, int64_t first, int64_t second);
};

struct st_mysql {
#ifdef ZIRAN_MYSQL_ENGINE
  /* The provider calls RUN, keeps the connection in HANDLE and writes the state, in
   * this order. */
  zx_value run;
  int run_space;
  zx_value handle;
  int handle_space;
#endif
  ZM_STATE_FIELDS
  char *server_version, *host_info, *info;
  char *host, *user, *passwd, *unix_socket, *db;
  unsigned int port;
  const MY_CHARSET_INFO *charset;
  bool charset_invalid;
  MYSQL_STMT *statements;
  zx_mysql_setting settings[MYSQL_OPT_TLS_SNI_SERVERNAME + 1];
  /* A bit for each setting that the program made. */
  uint64_t chosen;
  zx_mysql_later *later;
  zx_mysql_attribute *attributes;
  size_t attribute_bytes;
  bool allocated;
  const struct zx_mysql_live *live;
#ifdef ZIRAN_MYSQL_ENGINE
  /* Memory behind the texts that a connection lends, and its unbuffered result. */
  void *details, *charset_texts, *track, *packet;
  char *stat, *cipher;
  MY_CHARSET_INFO charset_info;
  MYSQL_RES *result;

  struct {
    int (*open)(void **, const char *, void *);
    int (*read)(void *, char *, unsigned int);
    void (*close)(void *);
    int (*error)(void *, char *, unsigned int);
    void *data;
  } infile;
#endif
};

static inline MYSQL *mysql_init(MYSQL *m) {
  bool allocate = !m;
  if (allocate) {
    m = malloc(sizeof(MYSQL));
  }
  if (!m) {
    return NULL;
  }
  memset(m, 0, sizeof(MYSQL));
  m->allocated = allocate;
  m->settings[MYSQL_REPORT_DATA_TRUNCATION].flag = true;
  m->settings[MYSQL_OPT_SSL_MODE].number = SSL_MODE_PREFERRED;
  return m;
}

static inline unsigned int mysql_errno(MYSQL *m) {
  return m->error_code;
}

static inline const char *mysql_sqlstate(MYSQL *m) {
  return m->sqlstate[0] ? m->sqlstate : "00000";
}

static inline const char *mysql_error(MYSQL *m) {
  return m->error_text;
}

static inline const char *zx_mysql_text(unsigned int code) {
  switch (code) {
  case 2008:
    return "MySQL client ran out of memory";
  case 2013:
    return "Lost connection to MySQL server during query";
  case 2014:
    return "Commands out of sync; you can't run this command now";
  case 2034:
    return "Invalid parameter number";
  case 2054:
    return "This feature is not implemented yet";
  case 2060:
    return "There is an attribute with the same name already";
  default:
    return "";
  }
}

/* Errors 2019 and 2074 have their text already. */
static inline int zx_mysql_fail(MYSQL *m, unsigned int code) {
  m->error_code = code;
  strcpy(m->sqlstate, "HY000");
  if (code != 2019 && code != 2074) {
    strcpy(m->error_text, zx_mysql_text(code));
  }
  return 1;
}

static inline const char *mysql_get_server_info(MYSQL *m) {
  return m->server_version;
}

static inline unsigned long mysql_get_server_version(MYSQL *m) {
  if (!m->server_version) {
    zx_mysql_fail(m, 2014);
    return 0;
  }
  char *part = m->server_version;
  unsigned long version = 0;
  for (int i = 0; i < 3; ++i) {
    version = version * 100 + strtoul(part, &part, 10);
    if (*part) {
      ++part;
    }
  }
  return version;
}

static inline const char *mysql_get_host_info(MYSQL *m) {
  return m->host_info;
}

static inline unsigned int mysql_get_proto_info(MYSQL *m) {
  return m->protocol_version;
}

static inline unsigned long mysql_thread_id(MYSQL *m) {
  return (unsigned long)m->thread_id;
}

static inline const char *mysql_info(MYSQL *m) {
  return m ? m->info : NULL;
}

static inline uint64_t mysql_affected_rows(MYSQL *m) {
  return m->affected_rows;
}

static inline uint64_t mysql_insert_id(MYSQL *m) {
  return m->insert_id;
}

static inline unsigned int mysql_field_count(MYSQL *m) {
  return m->field_count;
}

static inline unsigned int mysql_warning_count(MYSQL *m) {
  return m->warning_count;
}

static inline bool mysql_more_results(MYSQL *m) {
  return (m->server_status & SERVER_MORE_RESULTS_EXISTS) != 0;
}

/* Keep an option until the client connects. */
static inline int zx_mysql_wait(MYSQL *m, enum mysql_option opt, unsigned int factor,
                                const char *text) {
  size_t size = strlen(text) + 1;
  zx_mysql_later *l = malloc(sizeof(zx_mysql_later) + size), **end = &m->later;
  if (!l) {
    return zx_mysql_fail(m, 2008);
  }
  while (*end) {
    end = &(*end)->next;
  }
  l->next = NULL;
  l->option = opt;
  l->factor = factor;
  memcpy(l->text, text, size);
  *end = l;
  return 0;
}

/* A length-encoded integer below 251 fits in one byte. No valid pair
   can reach the next transition at 65536 bytes per component. */
static inline int mysql_options4(MYSQL *m, enum mysql_option opt, const void *arg1,
                                 const void *arg2) {
  if (m && m->live) {
    return m->live->option(m, opt, arg1, arg2);
  }
  if (m && opt == MYSQL_OPT_USER_PASSWORD && arg1 && arg2) {
    return zx_mysql_wait(m, opt, *(const unsigned int *)arg1, arg2);
  }
  if (!m || opt != MYSQL_OPT_CONNECT_ATTR_ADD) {
    return 1;
  }
  const char *key = arg1, *value = arg2;
  if (!key || !*key || !value) {
    return zx_mysql_fail(m, 2034);
  }
  size_t k = strlen(key), v = strlen(value);
  if (k >= 65536 || v >= 65536) {
    return zx_mysql_fail(m, 2034);
  }
  size_t bytes = k + v + (k < 251 ? 1 : 3) + (v < 251 ? 1 : 3);
  if (bytes > 65536 - m->attribute_bytes) {
    return zx_mysql_fail(m, 2034);
  }
  for (zx_mysql_attribute *a = m->attributes; a; a = a->next) {
    if (!strcmp(key, a->key)) {
      return zx_mysql_fail(m, 2060);
    }
  }
  zx_mysql_attribute *a = malloc(sizeof(*a) + k + v + 2);
  if (!a) {
    return zx_mysql_fail(m, 2008);
  }
  a->key = (char *)(a + 1);
  a->value = a->key + k + 1;
  memcpy(a->key, key, k + 1);
  memcpy(a->value, value, v + 1);
  a->encoded_size = bytes;
  a->next = m->attributes;
  m->attributes = a;
  m->attribute_bytes += bytes;
  return 0;
}

static inline void zx_mysql_remove(MYSQL *m, const char *key) {
  zx_mysql_attribute **link = &m->attributes;
  while (*link) {
    zx_mysql_attribute *a = *link;
    if (!key || !strcmp(a->key, key)) {
      *link = a->next;
      m->attribute_bytes -= a->encoded_size;
      free(a);
      if (key) {
        return;
      }
    } else {
      link = &a->next;
    }
  }
}

enum zx_mysql_type {
  ZX_MYSQL_INVALID,
  ZX_MYSQL_TEXT,
  ZX_MYSQL_UINT,
  ZX_MYSQL_BOOL,
  ZX_MYSQL_ULONG
};

static inline enum zx_mysql_type zx_mysql_type_of(enum mysql_option opt) {
  switch (opt) {
  case MYSQL_OPT_CONNECT_TIMEOUT:
  case MYSQL_OPT_READ_TIMEOUT:
  case MYSQL_OPT_WRITE_TIMEOUT:
  case MYSQL_OPT_PROTOCOL:
  case MYSQL_OPT_LOCAL_INFILE:
  case MYSQL_OPT_SSL_MODE:
  case MYSQL_OPT_RETRY_COUNT:
  case MYSQL_OPT_SSL_FIPS_MODE:
  case MYSQL_OPT_ZSTD_COMPRESSION_LEVEL:
    return ZX_MYSQL_UINT;
  case MYSQL_OPT_COMPRESS:
  case MYSQL_REPORT_DATA_TRUNCATION:
  case MYSQL_ENABLE_CLEARTEXT_PLUGIN:
  case MYSQL_OPT_CAN_HANDLE_EXPIRED_PASSWORDS:
  case MYSQL_OPT_GET_SERVER_PUBLIC_KEY:
  case MYSQL_OPT_OPTIONAL_RESULTSET_METADATA:
  case MYSQL_OPT_RECONNECT:
    return ZX_MYSQL_BOOL;
  case MYSQL_OPT_MAX_ALLOWED_PACKET:
  case MYSQL_OPT_NET_BUFFER_LENGTH:
    return ZX_MYSQL_ULONG;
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
  case MYSQL_OPT_TLS_VERSION:
  case MYSQL_OPT_COMPRESSION_ALGORITHMS:
  case MYSQL_OPT_LOAD_DATA_LOCAL_DIR:
  case MYSQL_SERVER_PUBLIC_KEY:
  case MYSQL_OPT_TLS_CIPHERSUITES:
  case MYSQL_OPT_SSL_SESSION_DATA:
  case MYSQL_OPT_TLS_SNI_SERVERNAME:
    return ZX_MYSQL_TEXT;
  default:
    return ZX_MYSQL_INVALID;
  }
}

static inline int mysql_options(MYSQL *m, enum mysql_option opt, const void *arg) {
  if (!m) {
    return 1;
  }
  if (m->live) {
    return m->live->option(m, opt, arg, NULL);
  }
  switch (opt) {
  case MYSQL_INIT_COMMAND:
    return arg ? zx_mysql_wait(m, opt, 0, arg) : 1;
  case MYSQL_OPT_NAMED_PIPE:
    m->settings[MYSQL_OPT_PROTOCOL].number = MYSQL_PROTOCOL_PIPE;
    m->chosen |= (uint64_t)1 << MYSQL_OPT_PROTOCOL;
    return 0;
  case MYSQL_OPT_COMPRESS:
    m->settings[opt].flag = true;
    m->chosen |= (uint64_t)1 << opt;
    return 0;
  case MYSQL_OPT_LOCAL_INFILE:
    m->settings[opt].number = !arg || *(const unsigned int *)arg != 0;
    m->chosen |= (uint64_t)1 << opt;
    return 0;
  case MYSQL_OPT_CONNECT_ATTR_RESET:
    zx_mysql_remove(m, NULL);
    return 0;
  case MYSQL_OPT_CONNECT_ATTR_DELETE:
    if (arg) {
      zx_mysql_remove(m, arg);
    }
    return 0;
  default:
    break;
  }
  enum zx_mysql_type type = zx_mysql_type_of(opt);
  if (type == ZX_MYSQL_INVALID || !arg) {
    return 1;
  }
  zx_mysql_setting *s = &m->settings[opt];
  switch (type) {
  case ZX_MYSQL_TEXT: {
    size_t size = strlen(arg) + 1;
    char *copy = malloc(size);
    if (!copy) {
      return zx_mysql_fail(m, 2008);
    }
    memcpy(copy, arg, size);
    free(s->text);
    s->text = copy;
    break;
  }
  case ZX_MYSQL_UINT:
    s->number = *(const unsigned int *)arg;
    break;
  case ZX_MYSQL_BOOL:
    s->flag = *(const bool *)arg;
    break;
  case ZX_MYSQL_ULONG:
    s->bytes = *(const unsigned long *)arg;
    break;
  default:
    return 1;
  }
  m->chosen |= (uint64_t)1 << opt;
  return 0;
}

static inline int mysql_get_option(MYSQL *m, enum mysql_option opt, const void *arg) {
  if (!m || !arg) {
    return 1;
  }
  if (m->live) {
    return m->live->get_option(m, opt, (void *)arg);
  }
  switch (zx_mysql_type_of(opt)) {
  case ZX_MYSQL_TEXT:
    *(char **)arg = m->settings[opt].text;
    break;
  case ZX_MYSQL_UINT:
    *(unsigned int *)arg = m->settings[opt].number;
    break;
  case ZX_MYSQL_BOOL:
    *(bool *)arg = m->settings[opt].flag;
    break;
  case ZX_MYSQL_ULONG:
    *(unsigned long *)arg = m->settings[opt].bytes;
    break;
  default:
    return 1;
  }
  return 0;
}

enum enum_stmt_attr_type {
  STMT_ATTR_UPDATE_MAX_LENGTH,
  STMT_ATTR_CURSOR_TYPE,
  STMT_ATTR_PREFETCH_ROWS
};

enum enum_cursor_type {
  CURSOR_TYPE_NO_CURSOR = 0,
  CURSOR_TYPE_READ_ONLY = 1,
  CURSOR_TYPE_FOR_UPDATE = 2,
  CURSOR_TYPE_SCROLLABLE = 4,
  PARAMETER_COUNT_AVAILABLE = 8
};

/* Statements outlive their client until explicitly closed. */
struct MYSQL_STMT {
#ifdef ZIRAN_MYSQL_ENGINE
  /* The provider keeps the statement in HANDLE and writes the state after it. */
  zx_value handle;
  int handle_space;
#endif
  ZM_STATEMENT_FIELDS
  MYSQL *client;
  MYSQL_STMT *prev, *next;
  unsigned long cursor_type, prefetch_rows;
  bool update_max_length;
  /* Set once the server has prepared it. */
  const struct zx_mysql_live *live;
  /* The results of mysql_stmt_result_metadata that are still in use. */
  MYSQL_RES *metadata;
};

static inline MYSQL_STMT *mysql_stmt_init(MYSQL *m) {
  if (!m) {
    return NULL;
  }
  MYSQL_STMT *stmt = malloc(sizeof(*stmt));
  if (!stmt) {
    zx_mysql_fail(m, 2008);
    return NULL;
  }
  memset(stmt, 0, sizeof(*stmt));
  stmt->prefetch_rows = 1;
  stmt->client = m;
  stmt->next = m->statements;
  if (stmt->next) {
    stmt->next->prev = stmt;
  }
  m->statements = stmt;
  return stmt;
}

static inline unsigned int mysql_stmt_errno(MYSQL_STMT *stmt) {
  return stmt->error_code;
}

static inline const char *mysql_stmt_sqlstate(MYSQL_STMT *stmt) {
  return stmt->sqlstate[0] ? stmt->sqlstate : "00000";
}

static inline const char *mysql_stmt_error(MYSQL_STMT *stmt) {
  return stmt->error_text;
}

static inline bool zx_mysql_stmt_fail(MYSQL_STMT *stmt, unsigned int code) {
  stmt->error_code = code;
  strcpy(stmt->sqlstate, "HY000");
  strcpy(stmt->error_text, zx_mysql_text(code));
  return true;
}

/* Take a statement away from its client, because of a call of FUNCTION if given. */
static inline void zx_mysql_detach(MYSQL_STMT *stmt, const char *function) {
  if (stmt->prev) {
    stmt->prev->next = stmt->next;
  } else {
    stmt->client->statements = stmt->next;
  }
  if (stmt->next) {
    stmt->next->prev = stmt->prev;
  }
  stmt->client = NULL;
  stmt->prev = stmt->next = NULL;
  if (function) {
    zx_mysql_stmt_fail(stmt, 2056);
    snprintf(stmt->error_text, sizeof stmt->error_text,
             "Statement closed indirectly because of a preceding %s() call", function);
  }
}

static inline bool mysql_stmt_attr_set(MYSQL_STMT *stmt, enum enum_stmt_attr_type attr,
                                       const void *value) {
  if (stmt->live && (value || attr != STMT_ATTR_PREFETCH_ROWS)) {
    unsigned long number = !value ? 0
                           : attr == STMT_ATTR_UPDATE_MAX_LENGTH
                               ? *(const bool *)value
                               : *(const unsigned long *)value;
    if (stmt->live->statement(stmt, ZM_mysql_stmt_attr_set, attr, (int64_t)number)) {
      return true;
    }
  }
  switch (attr) {
  case STMT_ATTR_UPDATE_MAX_LENGTH:
    stmt->update_max_length = value && *(const bool *)value;
    return false;
  case STMT_ATTR_CURSOR_TYPE: {
    unsigned long cursor = value ? *(const unsigned long *)value : 0;
    if (cursor > CURSOR_TYPE_READ_ONLY) {
      break;
    }
    stmt->cursor_type = cursor;
    return false;
  }
  case STMT_ATTR_PREFETCH_ROWS:
    if (!value) {
      return true;
    }
    stmt->prefetch_rows = *(const unsigned long *)value;
    return false;
  default:
    break;
  }
  return zx_mysql_stmt_fail(stmt, 2054);
}

static inline bool mysql_stmt_attr_get(MYSQL_STMT *stmt, enum enum_stmt_attr_type attr,
                                       void *value) {
  if (!value) {
    return true;
  }
  switch (attr) {
  case STMT_ATTR_UPDATE_MAX_LENGTH:
    *(bool *)value = stmt->update_max_length;
    break;
  case STMT_ATTR_CURSOR_TYPE:
    *(unsigned long *)value = stmt->cursor_type;
    break;
  case STMT_ATTR_PREFETCH_ROWS:
    *(unsigned long *)value = stmt->prefetch_rows;
    break;
  default:
    return true;
  }
  return false;
}

static inline bool mysql_stmt_reset(MYSQL_STMT *stmt) {
  if (stmt->live) {
    return stmt->live->statement(stmt, ZM_mysql_stmt_reset, 0, 0) != 0;
  }
  if (!stmt->client) {
    return zx_mysql_stmt_fail(stmt, 2013);
  }
  /* Before preparation, MySQL preserves both attributes and diagnostics. */
  return false;
}

static inline bool mysql_stmt_close(MYSQL_STMT *stmt) {
  bool failed = false;
  if (stmt->live) {
    failed = stmt->live->statement(stmt, ZM_mysql_stmt_close, 0, 0) != 0;
  }
  while (stmt->metadata) {
    MYSQL_RES *res = stmt->metadata;
    stmt->metadata = res->sibling;
    res->statement = NULL;
  }
  if (stmt->client) {
    if (!stmt->live) {
      stmt->client->error_code = 0;
      stmt->client->sqlstate[0] = stmt->client->error_text[0] = 0;
    }
    zx_mysql_detach(stmt, NULL);
  }
  free(stmt);
  return failed;
}

static inline void mysql_close(MYSQL *m) {
  if (!m) {
    return;
  }
  if (m->live) {
    m->live->close(m);
  }
  while (m->statements) {
    zx_mysql_detach(m->statements, "mysql_close");
  }
  while (m->later) {
    zx_mysql_later *l = m->later;
    m->later = l->next;
    free(l);
  }
  zx_mysql_remove(m, NULL);
  for (int i = 0; i <= MYSQL_OPT_TLS_SNI_SERVERNAME; i++) {
    if (zx_mysql_type_of((enum mysql_option)i) == ZX_MYSQL_TEXT) {
      free(m->settings[i].text);
    }
  }
  if (m->allocated) {
    free(m);
  } else {
    memset(m, 0, sizeof(MYSQL));
  }
}

#include "mysql_charset.h"
#ifdef ZIRAN_MYSQL_ENGINE
#include "engine.h"
#endif
#endif
