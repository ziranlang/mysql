#ifndef ZIRAN_MYSQL_CONNECTION_H
#define ZIRAN_MYSQL_CONNECTION_H

/* The record of a connection, its options and its errors. */
#include <errno.h>
#include <stdio.h>
#include "../host.h"
#include "types.h"
#include "wire.h"
#if !__STDC_HOSTED__ && !defined(__GNUC__) && !defined(__clang__) && !defined(_MSC_VER)
#define ZM_GUEST
#include <zx.h>
#else
int64_t zm_host_call(int operation, int64_t *at);
#endif

typedef enum net_async_status ZmStatus;

/* Something that the host keeps for the client, in eight bytes. */
typedef struct {
#ifdef ZM_GUEST
  zx_value value;
  int space;
#else
  void *pointer;
#endif
} ZmHandle;

#define ZM_AT(p) ((int64_t)(uintptr_t)(p))
#define ZM_POINTER(type, slot) ((type)(uintptr_t)(slot))

static inline int64_t zm_host(int operation, int64_t *at) {
#ifdef ZM_GUEST
  zx_value args[2] = {zxv_number(operation), zxv_number((double)(uintptr_t)at)};
  zxv_call(zxv_native("mysql.host"), zxv_array_from(args, 2));
#else
  zm_host_call(operation, at);
#endif
  return at[0];
}

/* Options that add to earlier ones. */
typedef struct ZmListed {
  struct ZmListed *next;
  enum mysql_option option;
  unsigned int factor;
  char *value;
  size_t size;
  char text[];
} ZmListed;

typedef union {
  char *text;
  unsigned int number;
  unsigned long bytes;
  bool flag;
  const void *address;
} ZmSetting;

/* A change of the session that the server told. */
typedef struct ZmChange {
  struct ZmChange *next;
  int type;
  size_t size;
  char data[];
} ZmChange;

/* What the last command left to read. */
enum { ZM_IDLE, ZM_FIELDS, ZM_ROWS, ZM_SENT, ZM_LOG };

enum { ZM_PLAIN, ZM_ZLIB, ZM_ZSTD };

/* The bytes to and from the server. */
typedef struct {
  ZmHandle socket;
  bool open, secure, local;
  /* The packets to write, of which the socket has taken SENT bytes. */
  ZmBuffer out;
  size_t sent;
  bool packed;
  /* Bytes that arrived. The present packet begins at FROM. Its parts so far have JOINED
   * bytes, and the header of the following part is NEXT bytes after FROM. */
  ZmBuffer in;
  size_t from, next, joined;
  ZmBuffer frames;
  size_t frames_from;
  unsigned char sequence, sequence_before, frame;
  /* The present packet comes again as the next one. */
  bool again;
  int compression, level;
  ZmReader packet;
  /* A quick call returns when it has to wait for the events in WANTED, for PATIENCE
   * milliseconds at most. The program sets EXPIRED after that time. */
  bool quick, expired;
  /* A blocking function returns too when it has to wait, and goes on when it is called
   * again with the same arguments. PAUSED tells that this happened. */
  bool tracked, paused;
  int wanted;
  int64_t patience, deadline;
  /* What the client does while it connects, for errors. */
  const char *stage;
  int state;
  /* The next line of each function that can wait. */
  int at_connect, at_try, at_secure, at_login, at_command, at_query, at_result;
  int at_fields, at_file, at_drop, at_first, at_stmt, at_cursor;
  /* An enum connect_stage. */
  int connecting;
} ZmLink;

/* The arguments of a function that goes on later. */
typedef struct {
  const char *text[5];
  unsigned long number;
  unsigned int port, done;
} ZmCall;

struct ZmLogin;
struct ZmFile;
struct ZmLog;

typedef void (*ZmProgress)(const MYSQL *, unsigned int stage, unsigned int stages,
                           double percent, const char *text, unsigned int size);
typedef void (*ZmTell)(void *data, enum enum_mariadb_status_info type, ...);

struct st_mysql {
  char *host, *user, *passwd, *unix_socket, *db;
  char *server_version, *host_info, *info;
  uint64_t affected_rows, insert_id;
  unsigned long thread_id, client_flag, server_capabilities, extended_capabilities;
  unsigned int port, protocol_version, field_count, server_status, warning_count;
  /* The other members are for the client only. */
  unsigned int error_code;
  char sqlstate[8], error_text[512];
  /* The memory of this record if mysql_init reserved it. */
  void *memory;
  bool mariadb, reused;
  const MY_CHARSET_INFO *charset;
  bool charset_invalid;
  ZmSetting settings[ZM_OPTIONS];
  ZmListed *listed, *first;
  ZmProgress progress;
  ZmTell tell;
  void *tell_data;
  /* What to send before anything else, and how a replica names itself. */
  unsigned char *proxy;
  size_t proxy_size;
  char *replica_host;
  unsigned int replica_port;
  size_t attribute_bytes;
  ZmLink link;
  ZmCall call;
  struct ZmLogin *login;
  /* The columns of a result that the program did not take yet. */
  ZmPool pool;
  MYSQL_FIELD *fields;
  uint64_t columns, got;
  bool metadata;
  MYSQL_RES *result, *loading;
  /* READING gets the rows that come now, and all results of the last command are for
   * EXECUTED. */
  MYSQL_STMT *statements, *reading, *executed;
  ZmChange *changes, *change;
  struct ZmAttributes *attributes;
  struct ZmFile *file;
  struct ZmLog *log;
  char *stat, *cipher, *tls_version;
  /* The commands that mysql_get_optionv returned. */
  char **commands;
  unsigned char *body;

  struct {
    int (*open)(void **, const char *, void *);
    int (*read)(void *, char *, unsigned int);
    void (*close)(void *);
    int (*error)(void *, char *, unsigned int);
    void *data;
  } infile;
};

/* Every blocking function begins with this. */
static inline void zm_block(MYSQL *m) {
  m->link.quick = m->link.tracked;
  m->link.paused = false;
}

/* ---- errors ---- */

/* The texts of the documented client errors. Texts with values are formats. */
static inline const char *zm_error_text(unsigned int code) {
  switch (code) {
  case 2001:
    return "Can't create UNIX socket (%d)";
  case 2002:
    return "Can't connect to local MySQL server through socket '%s' (%d)";
  case 2003:
    return "Can't connect to MySQL server on '%s:%u' (%d)";
  case 2004:
    return "Can't create TCP/IP socket (%d)";
  case 2005:
    return "Unknown MySQL server host '%s' (%d)";
  case 2006:
    return "MySQL server has gone away";
  case 2007:
    return "Protocol mismatch; server version = %d, client version = %d";
  case 2008:
    return "MySQL client ran out of memory";
  case 2012:
    return "Error in server handshake";
  case 2013:
    return "Lost connection to MySQL server during query";
  case 2014:
    return "Commands out of sync; you can't run this command now";
  case 2019:
    return "Can't initialize character set %.64s (path: %.384s%s)";
  case 2020:
    return "Got packet bigger than 'max_allowed_packet' bytes";
  case 2026:
    return "SSL connection error: %s";
  case 2027:
    return "Malformed packet";
  case 2030:
    return "Statement not prepared";
  case 2031:
    return "No data supplied for parameters in prepared statement";
  case 2034:
    return "Invalid parameter number";
  case 2035:
    return "Can't send long data for non-string/non-binary data types (parameter: %d)";
  case 2036:
    return "Using unsupported buffer type: %d  (parameter: %d)";
  case 2047:
    return "Wrong or unknown protocol";
  case 2051:
    return "Attempt to read column without prior row fetch";
  case 2052:
    return "Prepared statement contains no metadata";
  case 2053:
    return "Attempt to read a row while there is no result set associated with the "
           "statement";
  case 2054:
    return "This feature is not implemented yet";
  case 2055:
    return "Lost connection to MySQL server at '%s', system error: %d";
  case 2056:
    return "Statement closed indirectly because of a preceding %s() call";
  case 2057:
    return "The number of columns in the result set differs from the number of bound "
           "buffers. You must reset the statement, rebind the result set columns, and "
           "execute the statement again";
  case 2058:
    return "This handle is already connected. Use a separate handle for each "
           "connection.";
  case 2059:
    return "Authentication plugin '%s' cannot be loaded: %s";
  case 2060:
    return "There is an attribute with the same name already";
  case 2061:
    return "Authentication plugin '%s' reported error: %s";
  case 2066:
    return "Connection failed due to wrongly configured compression algorithm";
  case 2068:
    return "LOAD DATA LOCAL INFILE file request rejected due to restrictions on "
           "access.";
  case 2070:
    return "DNS SRV lookup failed with error : %d";
  case 2074:
    return "'%s' character set is having more than 1 byte minimum character length, "
           "which cannot be used as a client character set. Please use any of the "
           "single byte minimum ones, e.g. utf8mb4, latin1 etc.";
  default:
    return "Unknown MySQL error";
  }
}

static inline int zm_fail_as(MYSQL *m, unsigned int code, const char *format, ...) {
  va_list args;
  va_start(args, format);
  m->error_code = code;
  strcpy(m->sqlstate, "HY000");
  vsnprintf(m->error_text, sizeof m->error_text, format, args);
  va_end(args);
  return 1;
}

/* Set a client error whose text has no values. */
static inline int zm_fail(MYSQL *m, unsigned int code) {
  return zm_fail_as(m, code, "%s", zm_error_text(code));
}

static inline ZmStatus zm_refuse(MYSQL *m, unsigned int code) {
  zm_fail(m, code);
  return NET_ASYNC_ERROR;
}

static inline void zm_clear(MYSQL *m) {
  m->error_code = 0;
  m->sqlstate[0] = m->error_text[0] = 0;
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

/* ---- options ---- */

typedef enum { ZM_NO_TYPE, ZM_TEXT, ZM_NUMBER, ZM_FLAG, ZM_BYTES } ZmType;

static inline ZmType zm_type_of(enum mysql_option option) {
  switch (option) {
  case MYSQL_OPT_CONNECT_TIMEOUT:
  case MYSQL_OPT_READ_TIMEOUT:
  case MYSQL_OPT_WRITE_TIMEOUT:
  case MYSQL_OPT_PROTOCOL:
  case MYSQL_OPT_LOCAL_INFILE:
  case MYSQL_OPT_SSL_MODE:
  case MYSQL_OPT_RETRY_COUNT:
  case MYSQL_OPT_SSL_FIPS_MODE:
  case MYSQL_OPT_ZSTD_COMPRESSION_LEVEL:
  case MARIADB_OPT_PORT:
    return ZM_NUMBER;
  case MYSQL_OPT_COMPRESS:
  case MYSQL_REPORT_DATA_TRUNCATION:
  case MYSQL_ENABLE_CLEARTEXT_PLUGIN:
  case MYSQL_OPT_CAN_HANDLE_EXPIRED_PASSWORDS:
  case MYSQL_OPT_GET_SERVER_PUBLIC_KEY:
  case MYSQL_OPT_OPTIONAL_RESULTSET_METADATA:
  case MYSQL_OPT_RECONNECT:
  case MYSQL_OPT_SSL_VERIFY_SERVER_CERT:
  case MYSQL_OPT_SSL_ENFORCE:
  case MYSQL_SECURE_AUTH:
  case MARIADB_OPT_FOUND_ROWS:
  case MARIADB_OPT_MULTI_STATEMENTS:
  case MARIADB_OPT_MULTI_RESULTS:
    return ZM_FLAG;
  case MYSQL_OPT_MAX_ALLOWED_PACKET:
  case MYSQL_OPT_NET_BUFFER_LENGTH:
    return ZM_BYTES;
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
  case MARIADB_OPT_HOST:
  case MARIADB_OPT_USER:
  case MARIADB_OPT_PASSWORD:
  case MARIADB_OPT_SCHEMA:
  case MARIADB_OPT_UNIXSOCKET:
  case MARIADB_OPT_TLS_PEER_FP:
  case MARIADB_OPT_TLS_PEER_FP_LIST:
  case MARIADB_OPT_TLS_PASSPHRASE:
  case MARIADB_OPT_RESTRICTED_AUTH:
    return ZM_TEXT;
  default:
    return ZM_NO_TYPE;
  }
}

/* Options with two names have one place. */
static inline enum mysql_option zm_option_of(enum mysql_option option) {
  switch (option) {
  case MARIADB_OPT_TLS_VERSION:
    return MYSQL_OPT_TLS_VERSION;
  case MARIADB_OPT_SSL_FP:
    return MARIADB_OPT_TLS_PEER_FP;
  case MARIADB_OPT_SSL_FP_LIST:
    return MARIADB_OPT_TLS_PEER_FP_LIST;
  default:
    return option;
  }
}

static inline const char *zm_text_of(const MYSQL *m, enum mysql_option option) {
  const char *text = m->settings[option].text;
  return text && *text ? text : NULL;
}

/* Add a value to the end of the list, or a name with its value. */
static inline int zm_list(MYSQL *m, enum mysql_option option, unsigned int factor,
                          const char *text, const char *value) {
  size_t size = strlen(text) + 1, more = value ? strlen(value) + 1 : 0;
  ZmListed *l = malloc(sizeof(ZmListed) + size + more), **end = &m->listed;
  if (!l) {
    return zm_fail(m, 2008);
  }
  while (*end) {
    end = &(*end)->next;
  }
  l->next = NULL;
  l->option = option;
  l->factor = factor;
  l->size = 0;
  memcpy(l->text, text, size);
  l->value = value ? l->text + size : NULL;
  if (value) {
    memcpy(l->value, value, more);
  }
  *end = l;
  return 0;
}

/* Remove the entries of an option, or only the one with the given text. */
static inline void zm_unlist(MYSQL *m, enum mysql_option option, const char *text) {
  for (ZmListed **at = &m->listed; *at;) {
    ZmListed *l = *at;
    if (l->option != option || (text && strcmp(l->text, text))) {
      at = &l->next;
      continue;
    }
    *at = l->next;
    m->attribute_bytes -= l->size;
    zm_wipe(l->text, strlen(l->text));
    free(l);
  }
}

/* All attributes of a connection take at most 64 KiB in its first packet. */
static inline int zm_attribute(MYSQL *m, const char *key, const char *value) {
  enum { MOST = 65536 };

  size_t k = key ? strlen(key) : 0, v = value ? strlen(value) : 0;
  if (!k || !value || k >= MOST || v >= MOST) {
    return zm_fail(m, 2034);
  }
  size_t size = k + v + (k < 251 ? 1 : 3) + (v < 251 ? 1 : 3);
  if (size > MOST - m->attribute_bytes) {
    return zm_fail(m, 2034);
  }
  for (ZmListed *l = m->listed; l; l = l->next) {
    if (l->option == MYSQL_OPT_CONNECT_ATTR_ADD && !strcmp(key, l->text)) {
      return zm_fail(m, 2060);
    }
  }
  if (zm_list(m, MYSQL_OPT_CONNECT_ATTR_ADD, 0, key, value)) {
    return 1;
  }
  ZmListed *last = m->listed;
  while (last->next) {
    last = last->next;
  }
  last->size = size;
  m->attribute_bytes += size;
  return 0;
}

/* ZX has no address for a function that a void pointer could hold. */
static inline int zm_no_function(MYSQL *m) {
  return zm_fail_as(m, 2054, "Use zx_mysql_callbacks to give the client a function");
}

/* Let the client call PROGRESS with how far a long command is, and TELL with every
 * status and session change. Each can be NULL. With TELL, the functions
 * mysql_session_track_get_first and _next find nothing. This takes the place of
 * MYSQL_PROGRESS_CALLBACK and MARIADB_OPT_STATUS_CALLBACK. */
static inline void zx_mysql_callbacks(MYSQL *m, ZmProgress progress, ZmTell tell,
                                      void *data) {
  m->progress = progress;
  m->tell = tell;
  m->tell_data = data;
}

static inline int mysql_options(MYSQL *m, enum mysql_option option, const void *arg) {
  if (!m) {
    return 1;
  }
  option = zm_option_of(option);
  ZmSetting *s = &m->settings[option < ZM_OPTIONS ? option : 0];
  switch (option) {
  case MYSQL_INIT_COMMAND:
    return arg ? zm_list(m, option, 0, arg, NULL) : 1;
  case MYSQL_OPT_NAMED_PIPE:
    m->settings[MYSQL_OPT_PROTOCOL].number = MYSQL_PROTOCOL_PIPE;
    return 0;
  case MYSQL_OPT_COMPRESS:
    s->flag = true;
    return 0;
  case MYSQL_OPT_LOCAL_INFILE:
    s->number = !arg || *(const unsigned int *)arg != 0;
    return 0;
  case MYSQL_OPT_CONNECT_ATTR_RESET:
    zm_unlist(m, MYSQL_OPT_CONNECT_ATTR_ADD, NULL);
    return 0;
  case MYSQL_OPT_CONNECT_ATTR_DELETE:
    if (arg) {
      zm_unlist(m, MYSQL_OPT_CONNECT_ATTR_ADD, arg);
    }
    return 0;
  case MYSQL_OPT_NONBLOCK:
    s->flag = true;
    return 0;
  case MYSQL_PROGRESS_CALLBACK:
    return zm_no_function(m);
  case MYSQL_OPT_SSL_FIPS_MODE:
    if (arg && *(const unsigned int *)arg) {
      return zm_fail_as(m, 2054, "This client cannot turn on the FIPS mode of OpenSSL");
    }
    break;
  case MYSQL_OPT_USE_RESULT:
  case MARIADB_OPT_TLS_CIPHER_STRENGTH:
    /* The documentation says that these have no effect. */
    return 0;
  case MYSQL_READ_DEFAULT_FILE:
  case MYSQL_READ_DEFAULT_GROUP:
    /* Without a value, the client reads the usual files and groups. */
    arg = arg ? arg : "";
    break;
  default:
    break;
  }
  if (!arg) {
    return 1;
  }
  switch (option < ZM_OPTIONS ? zm_type_of(option) : ZM_NO_TYPE) {
  case ZM_TEXT:
    return zm_keep(&s->text, arg) ? 0 : zm_fail(m, 2008);
  case ZM_NUMBER:
    s->number = *(const unsigned int *)arg;
    return 0;
  case ZM_FLAG:
    s->flag = *(const bool *)arg;
    return 0;
  case ZM_BYTES:
    s->bytes = *(const unsigned long *)arg;
    return 0;
  default:
    return zm_fail(m, 2054);
  }
}

static inline int mysql_options4(MYSQL *m, enum mysql_option option, const void *arg1,
                                 const void *arg2) {
  if (m && option == MYSQL_OPT_CONNECT_ATTR_ADD) {
    return zm_attribute(m, arg1, arg2);
  }
  if (m && option == MYSQL_OPT_USER_PASSWORD && arg1 && arg2) {
    return zm_list(m, option, *(const unsigned int *)arg1, arg2, NULL);
  }
  return 1;
}

static inline int mysql_get_option(MYSQL *m, enum mysql_option option,
                                   const void *arg) {
  if (!m || !arg) {
    return 1;
  }
  option = zm_option_of(option);
  const ZmSetting *s = &m->settings[option < ZM_OPTIONS ? option : 0];
  switch (option < ZM_OPTIONS ? zm_type_of(option) : ZM_NO_TYPE) {
  case ZM_TEXT:
    *(char **)arg = s->text;
    return 0;
  case ZM_NUMBER:
    *(unsigned int *)arg = s->number;
    return 0;
  case ZM_FLAG:
    *(bool *)arg = s->flag;
    return 0;
  case ZM_BYTES:
    *(unsigned long *)arg = s->bytes;
    return 0;
  default:
    return 1;
  }
}

static inline bool mysql_ssl_set(MYSQL *mysql, const char *key, const char *cert,
                                 const char *ca, const char *capath,
                                 const char *cipher) {
  const struct {
    enum mysql_option option;
    const char *value;
  } all[] = {{MYSQL_OPT_SSL_KEY, key},
             {MYSQL_OPT_SSL_CERT, cert},
             {MYSQL_OPT_SSL_CA, ca},
             {MYSQL_OPT_SSL_CAPATH, capath},
             {MYSQL_OPT_SSL_CIPHER, cipher}};

  bool failed = false;
  for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
    if (all[i].value) {
      failed = mysql_options(mysql, all[i].option, all[i].value) || failed;
    }
  }
  return failed;
}

/* ---- what the connection knows ---- */

static inline const char *mysql_get_server_info(MYSQL *m) {
  return m->server_version;
}

static inline unsigned long mysql_get_server_version(MYSQL *m) {
  if (!m->server_version) {
    zm_fail(m, 2014);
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

static inline MYSQL *mysql_init(MYSQL *m) {
  void *memory = NULL;
  if (!m) {
    m = memory = malloc(sizeof(MYSQL));
  }
  if (!m) {
    return NULL;
  }
  memset(m, 0, sizeof(MYSQL));
  m->memory = memory;
  m->settings[MYSQL_REPORT_DATA_TRUNCATION].flag = true;
  m->settings[MYSQL_OPT_SSL_MODE].number = SSL_MODE_PREFERRED;
  return m;
}
#endif
