#ifndef ZIRAN_MYSQL_TYPES_H
#define ZIRAN_MYSQL_TYPES_H

/* The constants and records that programs share with the client. */
#include <stdarg.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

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
#define CLIENT_SECURE_CONNECTION 32768
#define CLIENT_MULTI_STATEMENTS (1UL << 16)
#define CLIENT_MULTI_RESULTS (1UL << 17)
#define CLIENT_PS_MULTI_RESULTS (1UL << 18)
#define CLIENT_PLUGIN_AUTH (1UL << 19)
#define CLIENT_CONNECT_ATTRS (1UL << 20)
#define CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA (1UL << 21)
#define CLIENT_CAN_HANDLE_EXPIRED_PASSWORDS (1UL << 22)
#define CLIENT_SESSION_TRACK (1UL << 23)
#define CLIENT_DEPRECATE_EOF (1UL << 24)
#define CLIENT_OPTIONAL_RESULTSET_METADATA (1UL << 25)
#define CLIENT_ZSTD_COMPRESSION_ALGORITHM (1UL << 26)
#define CLIENT_QUERY_ATTRIBUTES (1UL << 27)
#define CLIENT_MULTI_FACTOR_AUTHENTICATION (1UL << 28)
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
  SERVER_MORE_RESULTS_EXISTS = 8,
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

typedef struct {
  const char *str;
  size_t length;
} MARIADB_CONST_STRING;

/* What MARIADB_OPT_STATUS_CALLBACK reports. An unsigned int with the status of the
 * server follows the first type. The second one has the type of the change and one
 * text, or the name and the value of a variable, as MARIADB_CONST_STRING pointers. */
enum enum_mariadb_status_info { STATUS_TYPE = 0, SESSION_TRACK_TYPE };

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

enum enum_field_types {
  MYSQL_TYPE_DECIMAL,
  MYSQL_TYPE_TINY,
  MYSQL_TYPE_SHORT,
  MYSQL_TYPE_LONG,
  MYSQL_TYPE_FLOAT,
  MYSQL_TYPE_DOUBLE,
  MYSQL_TYPE_NULL,
  MYSQL_TYPE_TIMESTAMP,
  MYSQL_TYPE_LONGLONG,
  MYSQL_TYPE_INT24,
  MYSQL_TYPE_DATE,
  MYSQL_TYPE_TIME,
  MYSQL_TYPE_DATETIME,
  MYSQL_TYPE_YEAR,
  MYSQL_TYPE_NEWDATE,
  MYSQL_TYPE_VARCHAR,
  MYSQL_TYPE_BIT,
  MYSQL_TYPE_TIMESTAMP2,
  MYSQL_TYPE_DATETIME2,
  MYSQL_TYPE_TIME2,
  MYSQL_TYPE_TYPED_ARRAY,
  MYSQL_TYPE_INVALID = 243,
  MYSQL_TYPE_BOOL,
  MYSQL_TYPE_JSON,
  MYSQL_TYPE_NEWDECIMAL,
  MYSQL_TYPE_ENUM,
  MYSQL_TYPE_SET,
  MYSQL_TYPE_TINY_BLOB,
  MYSQL_TYPE_MEDIUM_BLOB,
  MYSQL_TYPE_LONG_BLOB,
  MYSQL_TYPE_BLOB,
  MYSQL_TYPE_VAR_STRING,
  MYSQL_TYPE_STRING,
  MYSQL_TYPE_GEOMETRY
};

#define IS_NUM(t)                                                                      \
  (((t) <= MYSQL_TYPE_INT24 && (t) != MYSQL_TYPE_TIMESTAMP) ||                         \
   (t) == MYSQL_TYPE_YEAR || (t) == MYSQL_TYPE_NEWDECIMAL)
#define IS_LONGDATA(t) ((t) >= MYSQL_TYPE_TINY_BLOB && (t) <= MYSQL_TYPE_STRING)

/* Values that a bulk execution can have in place of a parameter. */
enum enum_indicator_type {
  STMT_INDICATOR_NTS = -1,
  STMT_INDICATOR_NONE = 0,
  STMT_INDICATOR_NULL = 1,
  STMT_INDICATOR_DEFAULT = 2,
  STMT_INDICATOR_IGNORE = 3,
  STMT_INDICATOR_IGNORE_ROW = 4
};

/* A parameter or a column of a prepared statement. LENGTH, IS_NULL and ERROR can point
 * to the last three members. */
typedef struct MYSQL_BIND {
  enum enum_field_types buffer_type;
  void *buffer;
  unsigned long buffer_length;
  unsigned long *length;
  bool *is_null, *error;

  union {
    /* What each row of a bulk execution has, as in enum_indicator_type. */
    char *indicator;
  } u;

  bool is_unsigned, is_null_value, error_value;
  unsigned long length_value;
} MYSQL_BIND;

enum enum_resultset_metadata { RESULTSET_METADATA_NONE, RESULTSET_METADATA_FULL };

typedef struct MYSQL_FIELD {
  char *name, *org_name, *table, *org_table, *db, *catalog, *def;
  unsigned long length, max_length;
  unsigned int name_length, org_name_length, table_length, org_table_length;
  unsigned int db_length, catalog_length, def_length, flags, decimals, charsetnr;
  enum enum_field_types type;
  void *extension;
} MYSQL_FIELD;

typedef unsigned int MYSQL_FIELD_OFFSET;
typedef char **MYSQL_ROW;

enum net_async_status {
  NET_ASYNC_COMPLETE,
  NET_ASYNC_NOT_READY,
  NET_ASYNC_ERROR,
  NET_ASYNC_COMPLETE_NO_MORE_RESULTS
};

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

typedef int my_socket;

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
  MYSQL_OPT_TLS_SNI_SERVERNAME,
  /* Options of MariaDB. */
  MYSQL_OPT_SSL_VERIFY_SERVER_CERT,
  MYSQL_OPT_SSL_ENFORCE,
  MYSQL_SECURE_AUTH,
  MYSQL_OPT_NONBLOCK,
  MYSQL_PROGRESS_CALLBACK,
  MARIADB_OPT_HOST,
  MARIADB_OPT_USER,
  MARIADB_OPT_PASSWORD,
  MARIADB_OPT_SCHEMA,
  MARIADB_OPT_PORT,
  MARIADB_OPT_UNIXSOCKET,
  MARIADB_OPT_FOUND_ROWS,
  MARIADB_OPT_MULTI_STATEMENTS,
  MARIADB_OPT_MULTI_RESULTS,
  MARIADB_OPT_SSL_FP,
  MARIADB_OPT_SSL_FP_LIST,
  MARIADB_OPT_TLS_PEER_FP,
  MARIADB_OPT_TLS_PEER_FP_LIST,
  MARIADB_OPT_TLS_PASSPHRASE,
  MARIADB_OPT_TLS_VERSION,
  MARIADB_OPT_TLS_CIPHER_STRENGTH,
  MARIADB_OPT_CONNECTION_HANDLER,
  MARIADB_OPT_RESTRICTED_AUTH,
  MARIADB_OPT_USERDATA,
  MARIADB_OPT_CONNECTION_READ_ONLY,
  MARIADB_OPT_SKIP_READ_RESPONSE,
  MARIADB_OPT_STATUS_CALLBACK,
  MARIADB_OPT_RPL_REGISTER_REPLICA,
  MARIADB_OPT_PROXY_HEADER,
  ZM_OPTIONS
};

/* All attributes, for mysql_get_optionv. */
#define MYSQL_OPT_CONNECT_ATTRS MYSQL_OPT_CONNECT_ATTR_ADD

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

typedef struct character_set {
  unsigned int number, state;
  const char *csname, *name, *comment, *dir;
  unsigned int mbminlen, mbmaxlen;
} MY_CHARSET_INFO;

enum enum_stmt_attr_type {
  STMT_ATTR_UPDATE_MAX_LENGTH,
  STMT_ATTR_CURSOR_TYPE,
  STMT_ATTR_PREFETCH_ROWS,
  /* Attributes of MariaDB. */
  STMT_ATTR_PREBIND_PARAMS,
  STMT_ATTR_ARRAY_SIZE,
  STMT_ATTR_ROW_SIZE,
  STMT_ATTR_STATE,
  STMT_ATTR_CB_USER_DATA,
  STMT_ATTR_CB_PARAM,
  STMT_ATTR_CB_RESULT
};

/* What STMT_ATTR_STATE tells. */
enum mysql_stmt_state {
  MYSQL_STMT_INITTED,
  MYSQL_STMT_PREPARED,
  MYSQL_STMT_EXECUTED,
  MYSQL_STMT_WAITING_USE_OR_STORE,
  MYSQL_STMT_USE_OR_STORE_CALLED,
  MYSQL_STMT_USER_FETCHING,
  MYSQL_STMT_FETCH_DONE
};

enum enum_cursor_type {
  CURSOR_TYPE_NO_CURSOR = 0,
  CURSOR_TYPE_READ_ONLY = 1,
  CURSOR_TYPE_FOR_UPDATE = 2,
  CURSOR_TYPE_SCROLLABLE = 4,
  PARAMETER_COUNT_AVAILABLE = 8
};

typedef struct st_mysql MYSQL;
typedef struct MYSQL_STMT MYSQL_STMT;
typedef struct MYSQL_RES MYSQL_RES;

/* ---- client plugins ---- */

#define MYSQL_CLIENT_AUTHENTICATION_PLUGIN 2
#define MYSQL_CLIENT_TRACE_PLUGIN 3
#define MYSQL_CLIENT_TELEMETRY_PLUGIN 4
#define MYSQL_CLIENT_AUTHENTICATION_PLUGIN_INTERFACE_VERSION 0x0200
#define MYSQL_CLIENT_MAX_PLUGINS 5

#define CR_ERROR 0
#define CR_OK -1
#define CR_OK_HANDSHAKE_COMPLETE -2

#define MYSQL_CLIENT_PLUGIN_HEADER                                                     \
  int type;                                                                            \
  unsigned int interface_version;                                                      \
  const char *name;                                                                    \
  const char *author;                                                                  \
  const char *desc;                                                                    \
  unsigned int version[3];                                                             \
  const char *license;                                                                 \
  void *mysql_api;                                                                     \
  int (*init)(char *, size_t, int, va_list);                                           \
  int (*deinit)(void);                                                                 \
  int (*options)(const char *option, const void *);                                    \
  int (*get_options)(const char *option, void *);

struct st_mysql_client_plugin {
  MYSQL_CLIENT_PLUGIN_HEADER
};

struct MYSQL_PLUGIN_VIO_INFO {
  enum {
    MYSQL_VIO_INVALID,
    MYSQL_VIO_TCP,
    MYSQL_VIO_SOCKET,
    MYSQL_VIO_PIPE,
    MYSQL_VIO_MEMORY
  } protocol;

  int socket;
};

typedef struct MYSQL_PLUGIN_VIO {
  int (*read_packet)(struct MYSQL_PLUGIN_VIO *vio, unsigned char **buf);
  int (*write_packet)(struct MYSQL_PLUGIN_VIO *vio, const unsigned char *packet,
                      int packet_len);
  void (*info)(struct MYSQL_PLUGIN_VIO *vio, struct MYSQL_PLUGIN_VIO_INFO *info);
  enum net_async_status (*read_packet_nonblocking)(struct MYSQL_PLUGIN_VIO *vio,
                                                   unsigned char **buf, int *result);
  enum net_async_status (*write_packet_nonblocking)(struct MYSQL_PLUGIN_VIO *vio,
                                                    const unsigned char *pkt,
                                                    int pkt_len, int *result);
} MYSQL_PLUGIN_VIO;

struct auth_plugin_t {
  MYSQL_CLIENT_PLUGIN_HEADER
  int (*authenticate_user)(MYSQL_PLUGIN_VIO *vio, MYSQL *mysql);
  enum net_async_status (*authenticate_user_nonblocking)(MYSQL_PLUGIN_VIO *vio,
                                                         MYSQL *mysql, int *result);
};

typedef struct auth_plugin_t st_mysql_client_plugin_AUTHENTICATION;
#endif
