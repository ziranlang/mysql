#ifndef ZIRAN_MYSQL_H
#define ZIRAN_MYSQL_H

#include "mysql_strings.h"
#include "mysql_results.h"
#include <stdlib.h>
#include <stdbool.h>
#include <string.h>

/* MySQL 8.4 option numbers. Only the offline subset below is supported. */
enum mysql_option {
  MYSQL_OPT_CONNECT_TIMEOUT = 0,
  MYSQL_OPT_COMPRESS,
  MYSQL_OPT_NAMED_PIPE,
  MYSQL_READ_DEFAULT_FILE = 4,
  MYSQL_READ_DEFAULT_GROUP,
  MYSQL_SET_CHARSET_DIR,
  MYSQL_SET_CHARSET_NAME,
  MYSQL_OPT_LOCAL_INFILE,
  MYSQL_OPT_PROTOCOL,
  MYSQL_OPT_READ_TIMEOUT = 11,
  MYSQL_OPT_WRITE_TIMEOUT,
  MYSQL_REPORT_DATA_TRUNCATION = 14,
  MYSQL_PLUGIN_DIR = 16,
  MYSQL_DEFAULT_AUTH,
  MYSQL_OPT_BIND,
  MYSQL_OPT_SSL_CIPHER = 23,
  MYSQL_OPT_CONNECT_ATTR_RESET = 26,
  MYSQL_OPT_CONNECT_ATTR_ADD,
  MYSQL_OPT_CONNECT_ATTR_DELETE,
  MYSQL_SERVER_PUBLIC_KEY,
  MYSQL_ENABLE_CLEARTEXT_PLUGIN,
  MYSQL_OPT_CAN_HANDLE_EXPIRED_PASSWORDS,
  MYSQL_OPT_MAX_ALLOWED_PACKET,
  MYSQL_OPT_SSL_MODE = 35,
  MYSQL_OPT_GET_SERVER_PUBLIC_KEY,
  MYSQL_OPT_RETRY_COUNT,
  MYSQL_OPT_OPTIONAL_RESULTSET_METADATA,
  MYSQL_OPT_TLS_CIPHERSUITES = 40,
  MYSQL_OPT_SSL_SESSION_DATA = 45,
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

typedef struct st_mysql {
  char *server_version, *host_info, *info;
  uint64_t affected_rows, insert_id;
  unsigned long thread_id;
  unsigned int protocol_version, field_count, server_status, warning_count;
  const MY_CHARSET_INFO *charset;
  char charset_error[512];
  bool charset_invalid;
  MYSQL_STMT *statements;
  zx_mysql_setting settings[MYSQL_OPT_TLS_SNI_SERVERNAME + 1];
  zx_mysql_attribute *attributes;
  size_t attribute_bytes;
  unsigned int error_code;
  bool allocated;
} MYSQL;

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
  return m->error_code ? "HY000" : "00000";
}

static inline const char *mysql_error(MYSQL *m) {
  switch (m->error_code) {
  case 2014:
    return "Commands out of sync; you can't run this command now";
  case 2019:
  case 2074:
    return m->charset_error;
  case 2034:
    return "Invalid parameter number";
  case 2060:
    return "There is an attribute with the same name already";
  case 2008:
    return "MySQL client ran out of memory";
  default:
    return "";
  }
}

static inline int zx_mysql_fail(MYSQL *m, unsigned int code) {
  m->error_code = code;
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
  return m->thread_id;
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

/* A length-encoded integer below 251 fits in one byte. No valid pair
   can reach the next transition at 65536 bytes per component. */
static inline int mysql_options4(MYSQL *m, enum mysql_option opt, const void *arg1,
                                 const void *arg2) {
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
    return ZX_MYSQL_UINT;
  case MYSQL_OPT_COMPRESS:
  case MYSQL_REPORT_DATA_TRUNCATION:
  case MYSQL_ENABLE_CLEARTEXT_PLUGIN:
  case MYSQL_OPT_CAN_HANDLE_EXPIRED_PASSWORDS:
  case MYSQL_OPT_GET_SERVER_PUBLIC_KEY:
  case MYSQL_OPT_OPTIONAL_RESULTSET_METADATA:
    return ZX_MYSQL_BOOL;
  case MYSQL_OPT_MAX_ALLOWED_PACKET:
    return ZX_MYSQL_ULONG;
  case MYSQL_READ_DEFAULT_FILE:
  case MYSQL_READ_DEFAULT_GROUP:
  case MYSQL_SET_CHARSET_DIR:
  case MYSQL_SET_CHARSET_NAME:
  case MYSQL_PLUGIN_DIR:
  case MYSQL_DEFAULT_AUTH:
  case MYSQL_OPT_BIND:
  case MYSQL_OPT_SSL_CIPHER:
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
  switch (opt) {
  case MYSQL_OPT_NAMED_PIPE:
    m->settings[MYSQL_OPT_PROTOCOL].number = MYSQL_PROTOCOL_PIPE;
    return 0;
  case MYSQL_OPT_COMPRESS:
    m->settings[opt].flag = true;
    return 0;
  case MYSQL_OPT_LOCAL_INFILE:
    m->settings[opt].number = !arg || *(const unsigned int *)arg != 0;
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
  return 0;
}

static inline int mysql_get_option(MYSQL *m, enum mysql_option opt, const void *arg) {
  if (!m || !arg) {
    return 1;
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
  MYSQL *client;
  MYSQL_STMT *prev, *next;
  unsigned long cursor_type, prefetch_rows;
  unsigned int error_code;
  bool update_max_length;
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
  return stmt->error_code ? "HY000" : "00000";
}

static inline const char *mysql_stmt_error(MYSQL_STMT *stmt) {
  switch (stmt->error_code) {
  case 2054:
    return "This feature is not implemented yet";
  case 2056:
    return "Statement closed indirectly because of a preceding mysql_close() call";
  case 2013:
    return "Lost connection to MySQL server during query";
  default:
    return "";
  }
}

static inline bool mysql_stmt_attr_set(MYSQL_STMT *stmt, enum enum_stmt_attr_type attr,
                                       const void *value) {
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
  stmt->error_code = 2054;
  return true;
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
  if (!stmt->client) {
    stmt->error_code = 2013;
    return true;
  }
  /* Before preparation, MySQL preserves both attributes and diagnostics. */
  return false;
}

static inline bool mysql_stmt_close(MYSQL_STMT *stmt) {
  if (stmt->client) {
    if (stmt->prev) {
      stmt->prev->next = stmt->next;
    } else {
      stmt->client->statements = stmt->next;
    }
    if (stmt->next) {
      stmt->next->prev = stmt->prev;
    }
    stmt->client->error_code = 0;
  }
  free(stmt);
  return false;
}

static inline void mysql_close(MYSQL *m) {
  if (!m) {
    return;
  }
  while (m->statements) {
    MYSQL_STMT *stmt = m->statements;
    m->statements = stmt->next;
    stmt->client = NULL;
    stmt->prev = stmt->next = NULL;
    stmt->error_code = 2056;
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
#endif
