#ifndef ZIRAN_MYSQL_ENGINE_OPS_H
#define ZIRAN_MYSQL_ENGINE_OPS_H
#include <stdint.h>

/* Operations and records that a ZX program shares with the MySQL provider. Every
 * operation takes an array of slots, which hold numbers and addresses in the image's C
 * memory. The first slot is the MYSQL or MYSQL_STMT where there is one, and returns the
 * result. */
enum { ZM_SLOTS = 12 };

#define ZM_OPERATIONS(X)                                                               \
  X(START, start)                                                                      \
  X(OPTION, option)                                                                    \
  X(SSL_SET, ssl_set)                                                                  \
  X(CONNECT, connect)                                                                  \
  X(DETAILS, details)                                                                  \
  X(CLOSE, close)                                                                      \
  X(NUMBER, number)                                                                    \
  X(TEXT, text)                                                                        \
  X(ESCAPE, escape)                                                                    \
  X(CHARSET, charset)                                                                  \
  X(RESULT, result)                                                                    \
  X(FETCH, fetch)                                                                      \
  X(DROP_RESULT, drop_result)                                                          \
  X(TRACK, track)                                                                      \
  X(TICKET, ticket)                                                                    \
  X(INFILE, infile)                                                                    \
  X(ATTRIBUTES, attributes)                                                            \
  X(BINLOG, binlog)                                                                    \
  X(PREPARE, prepare)                                                                  \
  X(STATEMENT, statement)                                                              \
  X(BIND, bind)                                                                        \
  X(SEND, send)                                                                        \
  X(METADATA, metadata)                                                                \
  X(LENGTHS, lengths)                                                                  \
  X(LIBRARY, library)                                                                  \
  X(PLUGIN, plugin)                                                                    \
  X(PLUGIN_OPTION, plugin_option)                                                      \
  X(REGISTER, register)                                                                \
  X(CHANNEL, channel)                                                                  \
  X(PASSWORD, password)                                                                \
  X(ARGUMENTS, arguments)                                                              \
  X(DEFAULTS, defaults)

#define ZM_OPERATION_ID(name, function) ZM_OP_##name,

enum { ZM_OPERATIONS(ZM_OPERATION_ID) ZM_OP_COUNT };

#undef ZM_OPERATION_ID

/* Kinds of handles. */
enum { ZM_CONNECTION = 1, ZM_STATEMENT, ZM_TICKET, ZM_REGISTERED };

/* Functions of a connection that return a number, by what else they take. */
#define ZM_NUMBERS(X)                                                                  \
  X(mysql_ping)                                                                        \
  X(mysql_commit)                                                                      \
  X(mysql_rollback)                                                                    \
  X(mysql_next_result)                                                                 \
  X(mysql_next_result_nonblocking)                                                     \
  X(mysql_read_query_result)                                                           \
  X(mysql_dump_debug_info)                                                             \
  X(mysql_reset_connection)                                                            \
  X(mysql_reset_connection_nonblocking)                                                \
  X(mysql_get_connect_nonblocking_stage)                                               \
  X(mysql_get_ssl_session_reused)
#define ZM_SETTINGS(X)                                                                 \
  X(mysql_autocommit)                                                                  \
  X(mysql_kill)                                                                        \
  X(mysql_refresh)                                                                     \
  X(mysql_shutdown)                                                                    \
  X(mysql_set_server_option)
#define ZM_COMMANDS(X)                                                                 \
  X(mysql_select_db)                                                                   \
  X(mysql_set_character_set)
#define ZM_QUERIES(X)                                                                  \
  X(mysql_real_query)                                                                  \
  X(mysql_send_query)                                                                  \
  X(mysql_real_query_nonblocking)                                                      \
  X(mysql_send_query_nonblocking)

/* Functions of a statement that return a number. */
#define ZM_STATEMENTS(X)                                                               \
  X(mysql_stmt_execute)                                                                \
  X(mysql_stmt_fetch)                                                                  \
  X(mysql_stmt_store_result)                                                           \
  X(mysql_stmt_next_result)                                                            \
  X(mysql_stmt_free_result)                                                            \
  X(mysql_stmt_reset)

#define ZM_FUNCTION_ID(name) ZM_##name,

enum {
  ZM_NUMBERS(ZM_FUNCTION_ID) ZM_SETTINGS(ZM_FUNCTION_ID) ZM_COMMANDS(ZM_FUNCTION_ID)
      ZM_QUERIES(ZM_FUNCTION_ID) ZM_STATEMENTS(ZM_FUNCTION_ID)
  /* The rest do not fit a table. */
  ZM_mysql_change_user,
  ZM_mysql_real_connect,
  ZM_mysql_real_connect_nonblocking,
  ZM_mysql_real_connect_dns_srv,
  ZM_mysql_stat,
  ZM_mysql_get_ssl_cipher,
  ZM_mysql_store_result,
  ZM_mysql_store_result_nonblocking,
  ZM_mysql_use_result,
  ZM_mysql_list_dbs,
  ZM_mysql_list_tables,
  ZM_mysql_list_fields,
  ZM_mysql_list_processes,
  ZM_mysql_binlog_open,
  ZM_mysql_binlog_fetch,
  ZM_mysql_binlog_close,
  ZM_mysql_stmt_close,
  ZM_mysql_stmt_data_seek,
  ZM_mysql_stmt_row_seek,
  ZM_mysql_stmt_row_tell,
  ZM_mysql_stmt_attr_set,
  ZM_mysql_stmt_sync,
  ZM_mysql_stmt_bind_param,
  ZM_mysql_stmt_bind_named_param,
  ZM_mysql_stmt_bind_result,
  ZM_mysql_stmt_fetch_column,
  ZM_mysql_stmt_result_metadata,
  ZM_mysql_stmt_param_metadata,
  ZM_mysql_server_init,
  ZM_mysql_server_end,
  ZM_mysql_thread_init,
  ZM_mysql_thread_end,
  ZM_mysql_thread_safe,
  ZM_mysql_get_client_version,
  ZM_mysql_get_client_info,
  ZM_mysql_reset_server_public_key,
  ZM_mysql_client_find_plugin,
  ZM_mysql_load_plugin,
  ZM_read_packet,
  ZM_write_packet,
  ZM_info
};

#undef ZM_FUNCTION_ID

/* What the provider asks the program. Each callback gets an address of slots: the
 * registration, the event, then the arguments. */
enum {
  ZM_EVENT_RELEASE,
  ZM_EVENT_INFILE_OPEN,  /* file name, returns the status and the program's pointer */
  ZM_EVENT_INFILE_READ,  /* the program's pointer, buffer, size, returns the length */
  ZM_EVENT_INFILE_CLOSE, /* the program's pointer */
  ZM_EVENT_INFILE_ERROR, /* the program's pointer, buffer, size, returns the number */
  ZM_EVENT_GTIDS,        /* buffer, MYSQL_RPL */
  ZM_EVENT_ARGUMENT,     /* id, index of the option, text, returns whether to stop */
  ZM_EVENT_PLUGIN_INIT,  /* buffer for an error, size, returns the status */
  ZM_EVENT_PLUGIN_DEINIT,
  ZM_EVENT_PLUGIN_SET,         /* name, value, returns the status */
  ZM_EVENT_PLUGIN_GET,         /* name, address for the value, returns the status */
  ZM_EVENT_PLUGIN_AUTHENTICATE /* MYSQL, whether not to wait, returns the status */
};

/* A MYSQL starts with its registration, then has its handle and its state. A MYSQL_STMT
 * starts with its handle and has its state after it. */
enum { ZM_HANDLE = 8, ZM_STATE = 16, ZM_STATEMENT_STATE = 8 };

/* The state of a connection and of a statement after each operation. */
#define ZM_STATE_FIELDS                                                                \
  uint64_t affected_rows, insert_id, thread_id;                                        \
  unsigned int protocol_version, field_count, server_status, warning_count;            \
  unsigned int error_code;                                                             \
  int has_info;                                                                        \
  char sqlstate[8], error_text[512], info_text[512];

typedef struct {
  ZM_STATE_FIELDS
} ZmState;

#define ZM_STATEMENT_FIELDS                                                            \
  uint64_t affected_rows, insert_id, row_count;                                        \
  unsigned int parameter_count, field_count, error_code;                               \
  char sqlstate[8], error_text[512];

typedef struct {
  ZM_STATEMENT_FIELDS
} ZmStatement;

/* Addresses of texts that a connection has while it is open. */
typedef struct {
  uint64_t server_version, host_info, host, user, passwd, unix_socket, db;
  uint32_t port, reserved;
} ZmDetails;

typedef struct {
  uint32_t number, state;
  uint64_t csname, name, comment, dir;
  uint32_t mbminlen, mbmaxlen;
} ZmCharset;

/* Records that both sides read in place. A pointer in C memory takes eight bytes. */
typedef struct {
  uint64_t name, org_name, table, org_table, db, catalog, def;
  uint64_t length, max_length;
  uint32_t name_length, org_name_length, table_length, org_table_length;
  uint32_t db_length, catalog_length, def_length, flags, decimals, charsetnr;
  uint32_t type;
  uint64_t extension;
} ZmField;

typedef struct {
  uint64_t next, data, length;
} ZmRow;

typedef struct {
  uint64_t data, alloc, rows;
  uint32_t fields;
} ZmData;

/* BLOCK holds everything that the other addresses name. */
typedef struct {
  uint64_t block, fields, data, row_count;
  uint32_t field_count, eof, metadata, reserved;
} ZmResult;

typedef struct {
  uint64_t length, is_null, buffer, error;
  uint64_t internal[4];
  uint64_t buffer_length, offset, length_value;
  uint32_t param_number, pack_length, buffer_type;
  uint8_t error_value, is_unsigned, long_data_used, is_null_value;
  uint64_t extension;
} ZmBind;

typedef struct {
  uint32_t year, month, day, hour, minute, second;
  uint64_t second_part;
  uint8_t neg;
  int32_t time_type, time_zone_displacement;
} ZmTime;

typedef struct {
  uint32_t file_name_length;
  uint64_t file_name, start_position;
  uint32_t server_id, flags, gtid_set_encoded_size;
  uint64_t fix_gtid_set, gtid_set_arg, size, buffer;
} ZmReplication;

typedef struct {
  uint64_t name;
  int32_t id;
  uint64_t comment, value, u_max_value, typelib, var_type;
  int32_t arg_type;
  int64_t def_value, min_value;
  uint64_t max_value, arg_source;
  int64_t block_size;
  uint64_t app_type;
} ZmOption;

typedef struct {
  uint32_t count;
  uint64_t name, type_names, type_lengths;
} ZmNames;

/* The texts of a plugin of the library. HANDLE stands for the plugin. */
typedef struct {
  uint64_t name, author, desc, license, handle;
  int32_t type;
  uint32_t interface_version, version[3], functions;
} ZmPlugin;

/* The optional functions that a plugin has. */
enum {
  ZM_PLUGIN_INIT = 1,
  ZM_PLUGIN_DEINIT = 2,
  ZM_PLUGIN_OPTIONS = 4,
  ZM_PLUGIN_GET_OPTIONS = 8,
  ZM_PLUGIN_NONBLOCKING = 16
};

#endif
