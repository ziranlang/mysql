#ifndef ZIRAN_MYSQL_REPLICA_H
#define ZIRAN_MYSQL_REPLICA_H

/* MariaDB's functions that read the binary log as events. */
#include "log.h"

typedef struct {
  char *str;
  size_t length;
} MARIADB_STRING;

typedef struct {
  const unsigned char *data;
  size_t length;
} MARIADB_CONST_DATA;

typedef struct st_mariadb_gtid {
  unsigned int domain_id;
  unsigned int server_id;
  unsigned long long sequence_nr;
} MARIADB_GTID;

enum mariadb_rpl_option {
  MARIADB_RPL_FILENAME,
  MARIADB_RPL_START,
  MARIADB_RPL_SERVER_ID,
  MARIADB_RPL_FLAGS,
  MARIADB_RPL_GTID_CALLBACK,
  MARIADB_RPL_GTID_DATA,
  MARIADB_RPL_BUFFER,
  MARIADB_RPL_VERIFY_CHECKSUM,
  MARIADB_RPL_UNCOMPRESS,
  MARIADB_RPL_HOST,
  MARIADB_RPL_PORT,
  MARIADB_RPL_EXTRACT_VALUES,
  MARIADB_RPL_SEMI_SYNC
};

enum mariadb_rpl_event {
  UNKNOWN_EVENT = 0,
  START_EVENT_V3 = 1,
  QUERY_EVENT = 2,
  STOP_EVENT = 3,
  ROTATE_EVENT = 4,
  INTVAR_EVENT = 5,
  LOAD_EVENT = 6,
  SLAVE_EVENT = 7,
  CREATE_FILE_EVENT = 8,
  APPEND_BLOCK_EVENT = 9,
  EXEC_LOAD_EVENT = 10,
  DELETE_FILE_EVENT = 11,
  NEW_LOAD_EVENT = 12,
  RAND_EVENT = 13,
  USER_VAR_EVENT = 14,
  FORMAT_DESCRIPTION_EVENT = 15,
  XID_EVENT = 16,
  BEGIN_LOAD_QUERY_EVENT = 17,
  EXECUTE_LOAD_QUERY_EVENT = 18,
  TABLE_MAP_EVENT = 19,
  PRE_GA_WRITE_ROWS_EVENT = 20,
  PRE_GA_UPDATE_ROWS_EVENT = 21,
  PRE_GA_DELETE_ROWS_EVENT = 22,
  WRITE_ROWS_EVENT_V1 = 23,
  UPDATE_ROWS_EVENT_V1 = 24,
  DELETE_ROWS_EVENT_V1 = 25,
  INCIDENT_EVENT = 26,
  HEARTBEAT_LOG_EVENT = 27,
  IGNORABLE_LOG_EVENT = 28,
  ROWS_QUERY_LOG_EVENT = 29,
  WRITE_ROWS_EVENT = 30,
  UPDATE_ROWS_EVENT = 31,
  DELETE_ROWS_EVENT = 32,
  GTID_LOG_EVENT = 33,
  ANONYMOUS_GTID_LOG_EVENT = 34,
  PREVIOUS_GTIDS_LOG_EVENT = 35,
  TRANSACTION_CONTEXT_EVENT = 36,
  VIEW_CHANGE_EVENT = 37,
  XA_PREPARE_LOG_EVENT = 38,
  PARTIAL_UPDATE_ROWS_EVENT = 39,
  MYSQL_EVENTS_END,
  MARIA_EVENTS_BEGIN = 160,
  ANNOTATE_ROWS_EVENT = 160,
  BINLOG_CHECKPOINT_EVENT = 161,
  GTID_EVENT = 162,
  GTID_LIST_EVENT = 163,
  START_ENCRYPTION_EVENT = 164,
  QUERY_COMPRESSED_EVENT = 165,
  WRITE_ROWS_COMPRESSED_EVENT_V1 = 166,
  UPDATE_ROWS_COMPRESSED_EVENT_V1 = 167,
  DELETE_ROWS_COMPRESSED_EVENT_V1 = 168,
  WRITE_ROWS_COMPRESSED_EVENT = 169,
  UPDATE_ROWS_COMPRESSED_EVENT = 170,
  DELETE_ROWS_COMPRESSED_EVENT = 171,
  ENUM_END_EVENT
};

enum mariadb_row_event_type { WRITE_ROWS = 0, UPDATE_ROWS = 1, DELETE_ROWS = 2 };

#define MARIADB_RPL_BINLOG_DUMP_NON_BLOCK 1
#define MARIADB_RPL_BINLOG_SEND_ANNOTATE_ROWS 2
#define MARIADB_RPL_IGNORE_HEARTBEAT (1 << 17)

struct st_mariadb_rpl_rotate_event {
  unsigned long long position;
  MARIADB_STRING filename;
};

struct st_mariadb_rpl_query_event {
  uint32_t thread_id;
  uint32_t seconds;
  MARIADB_STRING database;
  uint32_t errornr;
  MARIADB_STRING status;
  MARIADB_STRING statement;
};

struct st_mariadb_rpl_format_description_event {
  uint16_t format;
  char *server_version;
  uint32_t timestamp;
  uint8_t header_len;
  MARIADB_STRING post_header_lengths;
};

struct st_mariadb_rpl_gtid_list_event {
  uint32_t gtid_cnt;
  MARIADB_GTID *gtid;
};

struct st_mariadb_rpl_checkpoint_event {
  MARIADB_STRING filename;
};

struct st_mariadb_rpl_xid_event {
  uint64_t transaction_nr;
};

struct st_mariadb_rpl_gtid_event {
  uint64_t sequence_nr;
  uint32_t domain_id;
  uint8_t flags;
  uint64_t commit_id;
  uint32_t format_id;
  uint8_t gtrid_len;
  uint8_t bqual_len;
  MARIADB_STRING xid;
};

struct st_mariadb_rpl_annotate_rows_event {
  MARIADB_STRING statement;
};

struct st_mariadb_rpl_table_map_event {
  unsigned long long table_id;
  MARIADB_STRING database;
  MARIADB_STRING table;
  uint32_t column_count;
  MARIADB_STRING column_types;
  MARIADB_STRING metadata;
  unsigned char *null_indicator;
  unsigned char *signed_indicator;
  MARIADB_CONST_DATA column_names;
  MARIADB_CONST_DATA geometry_types;
  uint32_t default_charset;
  MARIADB_CONST_DATA column_charsets;
  MARIADB_CONST_DATA simple_primary_keys;
  MARIADB_CONST_DATA prefixed_primary_keys;
  MARIADB_CONST_DATA set_values;
  MARIADB_CONST_DATA enum_values;
  uint8_t enum_set_default_charset;
  MARIADB_CONST_DATA enum_set_column_charsets;
};

struct st_mariadb_rpl_rand_event {
  unsigned long long first_seed;
  unsigned long long second_seed;
};

struct st_mariadb_rpl_intvar_event {
  unsigned long long value;
  uint8_t type;
};

struct st_mariadb_rpl_uservar_event {
  MARIADB_STRING name;
  uint8_t is_null;
  uint8_t type;
  uint32_t charset_nr;
  MARIADB_STRING value;
  uint8_t flags;
};

struct st_mariadb_rpl_rows_event {
  enum mariadb_row_event_type type;
  uint64_t table_id;
  uint16_t flags;
  uint32_t column_count;
  unsigned char *column_bitmap;
  unsigned char *column_update_bitmap;
  unsigned char *null_bitmap;
  size_t row_data_size;
  void *row_data;
  size_t extra_data_size;
  void *extra_data;
  uint8_t compressed;
  uint32_t row_count;
};

struct st_mariadb_rpl_heartbeat_event {
  MARIADB_STRING filename;
};

struct st_mariadb_start_encryption_event {
  uint8_t scheme;
  uint32_t key_version;
  char nonce[12];
};

/* An event. Its texts and bytes lie in a copy that belongs to it. */
typedef struct st_mariadb_rpl_event {
  ZsqlPool memroot;
  unsigned int checksum;
  char ok;
  enum mariadb_rpl_event event_type;
  unsigned int timestamp;
  unsigned int server_id;
  unsigned int event_length;
  unsigned int next_event_pos;
  unsigned short flags;

  union {
    struct st_mariadb_rpl_rotate_event rotate;
    struct st_mariadb_rpl_query_event query;
    struct st_mariadb_rpl_format_description_event format_description;
    struct st_mariadb_rpl_gtid_list_event gtid_list;
    struct st_mariadb_rpl_checkpoint_event checkpoint;
    struct st_mariadb_rpl_xid_event xid;
    struct st_mariadb_rpl_gtid_event gtid;
    struct st_mariadb_rpl_annotate_rows_event annotate_rows;
    struct st_mariadb_rpl_table_map_event table_map;
    struct st_mariadb_rpl_rand_event rand;
    struct st_mariadb_rpl_intvar_event intvar;
    struct st_mariadb_rpl_uservar_event uservar;
    struct st_mariadb_rpl_rows_event rows;
    struct st_mariadb_rpl_heartbeat_event heartbeat;
    struct st_mariadb_start_encryption_event start_encryption;
  } event;
} MARIADB_RPL_EVENT;

typedef struct st_mariadb_rpl {
  MYSQL *client;
  MYSQL_RPL log;
  char *file, *host;
  unsigned int port;
  bool verify, checksums, unpack, extract;
  /* Tell the server when a transaction has arrived. */
  bool semi_sync;
  unsigned int error_code;
  char error_text[512];
} MARIADB_RPL;

/* ---- the reader ---- */

static inline MARIADB_RPL *mariadb_rpl_init(MYSQL *m) {
  MARIADB_RPL *r = m ? calloc(1, sizeof *r) : NULL;
  if (m && !r) {
    zm_fail(m, 2008);
  }
  if (r) {
    r->client = m;
    r->log.start_position = 4;
  }
  return r;
}

/* MariaDB's header calls this one with the version of the structures. */
static inline MARIADB_RPL *mariadb_rpl_init_ex(MYSQL *m, unsigned int version) {
  (void)version;
  return mariadb_rpl_init(m);
}

static inline uint32_t mariadb_rpl_errno(MARIADB_RPL *r) {
  return r->error_code;
}

static inline const char *mariadb_rpl_error(MARIADB_RPL *r) {
  return r->error_text;
}

static inline int zm_replica_fail(MARIADB_RPL *r, unsigned int code) {
  r->error_code = code;
  snprintf(r->error_text, sizeof r->error_text, "%s",
           code == mysql_errno(r->client) ? mysql_error(r->client)
                                          : zm_error_text(code));
  return 1;
}

static inline int mariadb_rpl_optionsv(MARIADB_RPL *r, enum mariadb_rpl_option option,
                                       ...) {
  va_list args;
  va_start(args, option);
  bool kept = true;
  const char *text;
  switch (option) {
  case MARIADB_RPL_FILENAME:
    text = va_arg(args, const char *);
    r->log.file_name_length = va_arg(args, size_t);
    free(r->file);
    r->file = text ? zm_copy(text, r->log.file_name_length) : NULL;
    r->log.file_name = r->file;
    kept = !text || r->file;
    break;
  case MARIADB_RPL_START:
    r->log.start_position = va_arg(args, unsigned long);
    break;
  case MARIADB_RPL_SERVER_ID:
    r->log.server_id = va_arg(args, unsigned int);
    break;
  case MARIADB_RPL_FLAGS:
    r->log.flags = va_arg(args, unsigned int);
    break;
  case MARIADB_RPL_VERIFY_CHECKSUM:
    r->verify = va_arg(args, unsigned int) != 0;
    break;
  case MARIADB_RPL_UNCOMPRESS:
    r->unpack = va_arg(args, unsigned int) != 0;
    break;
  case MARIADB_RPL_EXTRACT_VALUES:
    /* mariadb_rpl_extract_rows works with and without it. */
    r->extract = va_arg(args, unsigned int) != 0;
    break;
  case MARIADB_RPL_SEMI_SYNC:
    r->semi_sync = va_arg(args, unsigned int) != 0;
    break;
  case MARIADB_RPL_HOST:
    kept = zm_keep(&r->host, va_arg(args, const char *));
    break;
  case MARIADB_RPL_PORT:
    r->port = va_arg(args, unsigned int);
    break;
  default:
    va_end(args);
    return zm_replica_fail(r, 2054);
  }
  va_end(args);
  return kept ? 0 : zm_replica_fail(r, 2008);
}

static inline int mariadb_rpl_get_optionsv(MARIADB_RPL *r,
                                           enum mariadb_rpl_option option, ...) {
  va_list args;
  va_start(args, option);
  int failed = 0;
  switch (option) {
  case MARIADB_RPL_FILENAME:
    *va_arg(args, char **) = r->file;
    *va_arg(args, size_t *) = r->log.file_name_length;
    break;
  case MARIADB_RPL_START:
    *va_arg(args, unsigned long *) = (unsigned long)r->log.start_position;
    break;
  case MARIADB_RPL_SERVER_ID:
    *va_arg(args, unsigned int *) = r->log.server_id;
    break;
  case MARIADB_RPL_FLAGS:
    *va_arg(args, unsigned int *) = r->log.flags;
    break;
  case MARIADB_RPL_VERIFY_CHECKSUM:
    *va_arg(args, unsigned int *) = r->verify;
    break;
  case MARIADB_RPL_UNCOMPRESS:
    *va_arg(args, unsigned int *) = r->unpack;
    break;
  case MARIADB_RPL_EXTRACT_VALUES:
    *va_arg(args, unsigned int *) = r->extract;
    break;
  case MARIADB_RPL_SEMI_SYNC:
    *va_arg(args, unsigned int *) = r->semi_sync;
    break;
  default:
    failed = zm_replica_fail(r, 2054);
    break;
  }
  va_end(args);
  return failed;
}

/* Tell the server who reads its log. */
static inline bool zm_replica_register(MARIADB_RPL *r) {
  ZsqlBuffer data = {0};
  const MYSQL *m = r->client;
  const char *host = r->host ? r->host : m->replica_host ? m->replica_host : "";
  size_t size = strlen(host) < 60 ? strlen(host) : 60;
  zm_put_int(&data, r->log.server_id, 4);
  zm_put_int(&data, size, 1);
  zsql_put(&data, host, size);
  /* No user and no password, which the server would show to others. */
  zm_put_int(&data, 0, 2);
  zm_put_int(&data, r->host ? r->port : m->replica_port, 2);
  zm_put_int(&data, 0, 8);
  bool failed = data.failed || zm_tell(r->client, 0x15, data.data, data.size) != 0;
  zsql_drop(&data);
  return failed;
}

static inline int mariadb_rpl_open(MARIADB_RPL *r) {
  MYSQL *m = r->client;
  r->error_code = 0;
  r->error_text[0] = 0;
  zm_block(m);
  /* The client knows MariaDB's events and checksums. A program can choose another
   * setting for checksums before. */
  static const char setup[] =
      "SET @mariadb_slave_capability = 4, @source_binlog_checksum = "
      "COALESCE(@source_binlog_checksum, @master_binlog_checksum, "
      "@@global.binlog_checksum), @master_binlog_checksum = @source_binlog_checksum";
  if (mysql_query(m, setup) ||
      (r->semi_sync && mysql_query(m, "SET @rpl_semi_sync_slave = 1, "
                                      "@rpl_semi_sync_replica = 1")) ||
      zm_replica_register(r) || mysql_binlog_open(m, &r->log)) {
    return zm_replica_fail(r, mysql_errno(m));
  }
  return 0;
}

static inline void mariadb_rpl_close(MARIADB_RPL *r) {
  if (r) {
    free(r->file);
    free(r->host);
    free(r);
  }
}

static inline void mariadb_free_rpl_event(MARIADB_RPL_EVENT *e) {
  if (e) {
    zsql_pool_free(&e->memroot);
    free(e);
  }
}

/* ---- events ---- */

/* A text with SIZE bytes. The byte after it is a zero only if the server sent one. */
static inline MARIADB_STRING zm_event_text(ZmReader *r, uint64_t size) {
  MARIADB_STRING text = {NULL, 0};
  const unsigned char *data = zm_take(r, size);
  if (data) {
    text.str = (char *)(uintptr_t)data;
    text.length = (size_t)size;
  }
  return text;
}

static inline MARIADB_STRING zm_event_rest(ZmReader *r) {
  return zm_event_text(r, zm_left(r));
}

/* Copy a text, so that a zero byte follows it. */
static inline MARIADB_STRING zm_event_copy(MARIADB_RPL_EVENT *e, MARIADB_STRING text) {
  text.str = text.str ? zsql_pool_copy(&e->memroot, (const unsigned char *)text.str,
                                       text.length)
                      : NULL;
  return text;
}

/* A number with its highest byte first. */
static inline uint64_t zm_big(ZmReader *r, unsigned int bytes) {
  const unsigned char *data = zm_take(r, bytes);
  uint64_t value = 0;
  while (data && bytes--) {
    value = value << 8 | *data++;
  }
  return value;
}

/* Unpack a text, an event or a value of a column. The first byte has the kind of
 * packing and the size of the length that follows. It is zero in front of other bytes.
 */
static inline MARIADB_STRING zm_unpack_text(ZsqlPool *pool, MARIADB_STRING packed,
                                            bool *bad) {
  enum { DEFLATE = 8, NO_HEADER = 8 };

  MARIADB_STRING value = {packed.str, 0};
  ZmReader r = zm_reader(packed.str, packed.length);
  unsigned int kind = packed.length ? (unsigned int)zm_int(&r, 1) : 0;
  if (!kind) {
    value.length = zm_left(&r);
    value.str = (char *)(uintptr_t)r.at;
    return value;
  }
  uint64_t size = (kind & 7) <= 4 ? zm_big(&r, kind & 7) : UINT64_MAX;
  /* Deflate makes nothing more than 1032 times smaller. */
  *bad = kind >> 4 != DEFLATE || r.bad || size / 1100 > zm_left(&r);
  value.str = *bad ? NULL : zsql_pool_take(pool, (size_t)size + 1);
  z_stream z;
  memset(&z, 0, sizeof z);
  if (!value.str || inflateInit2(&z, kind & NO_HEADER ? -15 : 15) != Z_OK) {
    *bad = true;
    return value;
  }
  z.next_in = (Bytef *)(uintptr_t)r.at;
  z.avail_in = (uInt)zm_left(&r);
  z.next_out = (Bytef *)value.str;
  z.avail_out = (uInt)size;
  *bad = inflate(&z, Z_FINISH) != Z_STREAM_END || z.avail_out;
  inflateEnd(&z);
  value.str[size] = 0;
  value.length = (size_t)size;
  return value;
}

static inline void zm_query_event(MARIADB_RPL_EVENT *e, ZmReader *r, bool unpack) {
  struct st_mariadb_rpl_query_event *q = &e->event.query;
  q->thread_id = (uint32_t)zm_int(r, 4);
  q->seconds = (uint32_t)zm_int(r, 4);
  uint64_t database = zm_int(r, 1);
  q->errornr = (uint32_t)zm_int(r, 2);
  q->status = zm_event_text(r, zm_int(r, 2));
  q->database = zm_event_text(r, database);
  zm_int(r, 1);
  q->statement = zm_event_rest(r);
  q->statement = unpack && e->event_type == QUERY_COMPRESSED_EVENT
                     ? zm_unpack_text(&e->memroot, q->statement, &r->bad)
                     : zm_event_copy(e, q->statement);
}

static inline bool zm_is_number(char type) {
  int kind = (unsigned char)type;
  return IS_NUM(kind) && kind != MYSQL_TYPE_NULL;
}

static inline void zm_table_event(MARIADB_RPL_EVENT *e, ZmReader *r) {
  struct st_mariadb_rpl_table_map_event *t = &e->event.table_map;
  t->table_id = zm_int(r, 6);
  zm_int(r, 2);
  t->database = zm_event_text(r, zm_int(r, 1));
  zm_int(r, 1);
  t->table = zm_event_text(r, zm_int(r, 1));
  zm_int(r, 1);
  uint64_t count = zm_length(r, NULL);
  t->column_types = zm_event_text(r, count);
  t->column_count = (uint32_t)count;
  t->metadata = zm_event_text(r, zm_length(r, NULL));
  t->null_indicator = (unsigned char *)zm_event_text(r, (count + 7) / 8).str;
  while (!r->bad && zm_left(r)) {
    unsigned int kind = (unsigned int)zm_int(r, 1);
    MARIADB_STRING text = zm_event_text(r, zm_length(r, NULL));
    MARIADB_CONST_DATA data = {(const unsigned char *)text.str, text.length};
    ZmReader value = zm_reader(data.data, data.length);
    switch (r->bad ? 0 : kind) {
    case 1:
      /* One bit for every column with numbers. */
      for (uint64_t i = 0, bits = 0; i < count; i++) {
        bits += zm_is_number(t->column_types.str[i]);
        r->bad = r->bad || (bits + 7) / 8 > text.length;
      }
      t->signed_indicator = r->bad ? NULL : (unsigned char *)text.str;
      break;
    case 2:
      t->default_charset = (uint32_t)zm_length(&value, NULL);
      break;
    case 3:
      t->column_charsets = data;
      break;
    case 4:
      t->column_names = data;
      break;
    case 5:
      t->set_values = data;
      break;
    case 6:
      t->enum_values = data;
      break;
    case 7:
      t->geometry_types = data;
      break;
    case 8:
      t->simple_primary_keys = data;
      break;
    case 9:
      t->prefixed_primary_keys = data;
      break;
    case 10:
      t->enum_set_default_charset = (uint8_t)zm_length(&value, NULL);
      break;
    case 11:
      t->enum_set_column_charsets = data;
      break;
    default:
      break;
    }
  }
}

static inline bool zm_has_rows(int type) {
  return (type >= WRITE_ROWS_EVENT_V1 && type <= DELETE_ROWS_EVENT_V1) ||
         (type >= WRITE_ROWS_EVENT && type <= DELETE_ROWS_EVENT) ||
         (type >= WRITE_ROWS_COMPRESSED_EVENT_V1 &&
          type <= DELETE_ROWS_COMPRESSED_EVENT);
}

static inline void zm_rows_event(MARIADB_RPL_EVENT *e, ZmReader *r) {
  struct st_mariadb_rpl_rows_event *w = &e->event.rows;
  int type = e->event_type;
  bool compressed = type >= WRITE_ROWS_COMPRESSED_EVENT_V1;
  bool second = type >= WRITE_ROWS_COMPRESSED_EVENT ||
                (type >= WRITE_ROWS_EVENT && type <= DELETE_ROWS_EVENT);
  int first = compressed ? (second ? WRITE_ROWS_COMPRESSED_EVENT
                                   : WRITE_ROWS_COMPRESSED_EVENT_V1)
              : second   ? WRITE_ROWS_EVENT
                         : WRITE_ROWS_EVENT_V1;
  w->type = (enum mariadb_row_event_type)(type - first);
  w->compressed = compressed;
  w->table_id = zm_int(r, 6);
  w->flags = (uint16_t)zm_int(r, 2);
  if (second) {
    /* The size counts its own two bytes too. */
    uint64_t more = zm_int(r, 2);
    MARIADB_STRING extra = zm_event_text(r, more < 2 ? 0 : more - 2);
    r->bad = r->bad || more < 2;
    w->extra_data = extra.str;
    w->extra_data_size = extra.length;
  }
  uint64_t count = zm_length(r, NULL);
  uint64_t bytes = count / 8 + (count % 8 != 0);
  w->column_count = (uint32_t)count;
  w->column_bitmap = (unsigned char *)zm_event_text(r, bytes).str;
  if (w->type == UPDATE_ROWS) {
    w->column_update_bitmap = (unsigned char *)zm_event_text(r, bytes).str;
  }
  MARIADB_STRING rows = zm_event_rest(r);
  if (compressed && !r->bad) {
    rows = zm_unpack_text(&e->memroot, rows, &r->bad);
  }
  w->row_data = rows.str;
  w->row_data_size = rows.length;
}

static inline void zm_gtid_events(MARIADB_RPL_EVENT *e, ZmReader *r) {
  enum { GROUP_COMMIT = 2, PREPARED_XA = 64, COMPLETED_XA = 128 };

  if (e->event_type == GTID_EVENT) {
    struct st_mariadb_rpl_gtid_event *g = &e->event.gtid;
    g->sequence_nr = zm_int(r, 8);
    g->domain_id = (uint32_t)zm_int(r, 4);
    g->flags = (uint8_t)zm_int(r, 1);
    if (g->flags & GROUP_COMMIT) {
      g->commit_id = zm_int(r, 8);
    } else if (g->flags & (PREPARED_XA | COMPLETED_XA)) {
      g->format_id = (uint32_t)zm_int(r, 4);
      g->gtrid_len = (uint8_t)zm_int(r, 1);
      g->bqual_len = (uint8_t)zm_int(r, 1);
      g->xid = zm_event_text(r, (uint64_t)g->gtrid_len + g->bqual_len);
    }
    return;
  }
  struct st_mariadb_rpl_gtid_list_event *l = &e->event.gtid_list;
  l->gtid_cnt = (uint32_t)zm_int(r, 4) & 0xfffffff;
  if (l->gtid_cnt > zm_left(r) / 16) {
    r->bad = true;
    return;
  }
  l->gtid = zsql_pool_take(&e->memroot, (l->gtid_cnt + 1u) * sizeof *l->gtid);
  for (uint32_t i = 0; l->gtid && i < l->gtid_cnt; i++) {
    l->gtid[i].domain_id = (unsigned int)zm_int(r, 4);
    l->gtid[i].server_id = (unsigned int)zm_int(r, 4);
    l->gtid[i].sequence_nr = zm_int(r, 8);
  }
}

static inline void zm_variable_event(MARIADB_RPL_EVENT *e, ZmReader *r) {
  struct st_mariadb_rpl_uservar_event *v = &e->event.uservar;
  v->name = zm_event_copy(e, zm_event_text(r, zm_int(r, 4)));
  v->is_null = (uint8_t)zm_int(r, 1);
  if (!v->is_null) {
    v->type = (uint8_t)zm_int(r, 1);
    v->charset_nr = (uint32_t)zm_int(r, 4);
    v->value = zm_event_text(r, zm_int(r, 4));
    v->flags = zm_left(r) ? (uint8_t)zm_int(r, 1) : 0;
  }
}

static inline void zm_format_event(MARIADB_RPL_EVENT *e, ZmReader *r) {
  struct st_mariadb_rpl_format_description_event *f = &e->event.format_description;
  f->format = (uint16_t)zm_int(r, 2);
  MARIADB_STRING version = zm_event_text(r, 50);
  if (version.str) {
    size_t size = 0;
    while (size < version.length && version.str[size]) {
      size++;
    }
    version.length = size;
    f->server_version = zm_event_copy(e, version).str;
  }
  f->timestamp = (uint32_t)zm_int(r, 4);
  f->header_len = (uint8_t)zm_int(r, 1);
  f->post_header_lengths = zm_event_rest(r);
}

/* Read the content of an event. Events that the documentation does not describe only
 * have the common members. */
static inline bool zm_read_event(MARIADB_RPL_EVENT *e, ZmReader *r, bool unpack) {
  switch (e->event_type) {
  case ROTATE_EVENT:
    e->event.rotate.position = zm_int(r, 8);
    e->event.rotate.filename = zm_event_copy(e, zm_event_rest(r));
    break;
  case QUERY_EVENT:
  case QUERY_COMPRESSED_EVENT:
    zm_query_event(e, r, unpack);
    break;
  case FORMAT_DESCRIPTION_EVENT:
    zm_format_event(e, r);
    break;
  case GTID_EVENT:
  case GTID_LIST_EVENT:
    zm_gtid_events(e, r);
    break;
  case BINLOG_CHECKPOINT_EVENT:
    e->event.checkpoint.filename = zm_event_copy(e, zm_event_text(r, zm_int(r, 4)));
    break;
  case XID_EVENT:
    e->event.xid.transaction_nr = zm_int(r, 8);
    break;
  case ANNOTATE_ROWS_EVENT:
    e->event.annotate_rows.statement = zm_event_copy(e, zm_event_rest(r));
    break;
  case TABLE_MAP_EVENT:
    zm_table_event(e, r);
    break;
  case RAND_EVENT:
    e->event.rand.first_seed = zm_int(r, 8);
    e->event.rand.second_seed = zm_int(r, 8);
    break;
  case INTVAR_EVENT:
    e->event.intvar.type = (uint8_t)zm_int(r, 1);
    e->event.intvar.value = zm_int(r, 8);
    break;
  case USER_VAR_EVENT:
    zm_variable_event(e, r);
    break;
  case HEARTBEAT_LOG_EVENT:
    e->event.heartbeat.filename = zm_event_copy(e, zm_event_rest(r));
    break;
  case START_ENCRYPTION_EVENT: {
    e->event.start_encryption.scheme = (uint8_t)zm_int(r, 1);
    e->event.start_encryption.key_version = (uint32_t)zm_int(r, 4);
    const unsigned char *nonce = zm_take(r, 12);
    if (nonce) {
      memcpy(e->event.start_encryption.nonce, nonce, 12);
    }
    break;
  }
  default:
    if (zm_has_rows(e->event_type)) {
      zm_rows_event(e, r);
    }
    break;
  }
  return !r->bad;
}

/* The format description tells whether the events after it end with a checksum. */
static inline bool zm_has_checksum(MARIADB_RPL *r, const unsigned char *data,
                                   size_t size, unsigned int type) {
  enum { ALGORITHM_AND_SUM = 5 };

  if (type == FORMAT_DESCRIPTION_EVENT && size > ALGORITHM_AND_SUM) {
    r->checksums = data[size - ALGORITHM_AND_SUM] == 1;
    return true;
  }
  return r->checksums;
}

/* In the semi-synchronous mode, two bytes before an event tell whether the server waits
 * for an answer. */
static inline bool zm_read_mark(MARIADB_RPL *r, const unsigned char **data,
                                size_t *size) {
  enum { MARK = 0xef };

  const unsigned char *at = *data;
  if (!r->semi_sync || *size < 2 || at[0] != MARK) {
    return false;
  }
  *data += 2;
  *size -= 2;
  return at[1] == 1;
}

/* The file that the next events are in. */
static inline bool zm_follow(MARIADB_RPL *r, const MARIADB_STRING *name) {
  char *own = zm_copy(name->str ? name->str : "", name->length);
  if (own) {
    free(r->file);
    r->log.file_name = r->file = own;
    r->log.file_name_length = name->length;
  }
  return own != NULL;
}

/* Tell the server that the reader has every event up to this position. */
static inline bool zm_confirm(MARIADB_RPL *r, unsigned int position) {
  enum { MARK = 0xef };

  MYSQL *m = r->client;
  const char *name = r->log.file_name ? r->log.file_name : "";
  ZsqlBuffer *b = zm_command(m, MARK);
  zm_put_int(b, position, 8);
  zsql_put(b, name, r->log.file_name_length);
  /* The server counts its next packets from this one. */
  return zm_send(m) == NET_ASYNC_COMPLETE;
}

static inline MARIADB_RPL_EVENT *mariadb_rpl_fetch(MARIADB_RPL *r,
                                                   MARIADB_RPL_EVENT *event) {
  enum { HEADER = 19, SUM = 4 };

  MYSQL *m = r->client;
  r->error_code = 0;
  r->error_text[0] = 0;
  if (mysql_binlog_fetch(m, &r->log)) {
    zm_replica_fail(r, mysql_errno(m));
    return NULL;
  }
  if (!r->log.size) {
    return NULL;
  }
  MARIADB_RPL_EVENT *e = event ? event : calloc(1, sizeof *e);
  if (!e) {
    zm_replica_fail(r, 2008);
    return NULL;
  }
  zsql_pool_free(&e->memroot);
  memset(e, 0, sizeof *e);
  size_t size = r->log.size - 1;
  const unsigned char *sent = r->log.buffer + 1;
  bool confirm = zm_read_mark(r, &sent, &size);
  unsigned char *data = zsql_pool_take(&e->memroot, size + 1);
  bool good = data != NULL;
  if (good) {
    memcpy(data, sent, size);
    data[size] = 0;
    ZmReader p = zm_reader(data, size);
    e->timestamp = (unsigned int)zm_int(&p, 4);
    e->event_type = (enum mariadb_rpl_event)zm_int(&p, 1);
    e->server_id = (unsigned int)zm_int(&p, 4);
    e->event_length = (unsigned int)zm_int(&p, 4);
    e->next_event_pos = (unsigned int)zm_int(&p, 4);
    e->flags = (unsigned short)zm_int(&p, 2);
    good = !p.bad;
    /* The first event of a stream says where it begins. It never has a checksum if the
     * server did not tell its format yet. */
    if (good && size >= HEADER + SUM && zm_has_checksum(r, data, size, e->event_type)) {
      ZmReader sum = zm_reader(data + size - SUM, SUM);
      e->checksum = (unsigned int)zm_int(&sum, SUM);
      size -= SUM;
      if (r->verify && r->checksums &&
          crc32(crc32(0, NULL, 0), data, (uInt)size) != e->checksum) {
        good = false;
      }
      data[size] = 0;
      p = zm_reader(p.at, size - HEADER);
    }
    good = good && zm_read_event(e, &p, r->unpack);
  }
  if (!good) {
    zm_replica_fail(r, data ? 2027 : 2008);
    if (event) {
      zsql_pool_free(&e->memroot);
    } else {
      mariadb_free_rpl_event(e);
    }
    return NULL;
  }
  if (e->event_type == ROTATE_EVENT && !zm_follow(r, &e->event.rotate.filename)) {
    zm_replica_fail(r, 2008);
  } else if (confirm && !zm_confirm(r, e->next_event_pos)) {
    zm_replica_fail(r, mysql_errno(m));
  } else {
    e->ok = 1;
    return e;
  }
  if (event) {
    zsql_pool_free(&e->memroot);
  } else {
    mariadb_free_rpl_event(e);
  }
  return NULL;
}
#endif
