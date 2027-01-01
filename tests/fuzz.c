/* Give the client answers that no server would send. fuzz.py builds this twice: once
 * with RECORD, which saves what a real server answers, and once with libFuzzer, which
 * changes those answers. An input begins with the number of the program below and its
 * flags. Then come packets as two bytes for the size and the content, or with RAW the
 * bytes of the socket. */
#include "../client/client.h"
#include "../host.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

enum { SLOW = 1, ZLIB = 2, ZSTANDARD = 4, RAW = 8 };

static const uint8_t *input;
static size_t left;
static int program, flags;
static volatile unsigned sink;

/* Every byte that the client hands out has to be there. */
static void look(const void *data, size_t size) {
  const uint8_t *p = data;
  for (size_t i = 0; p && i < size; i++) {
    sink += p[i];
  }
}

static void look_text(const char *text) {
  look(text, text ? strlen(text) + 1 : 0);
}

#ifdef RECORD
int64_t real_host_call(int operation, int64_t *at);

static uint8_t *saved;
static size_t saved_size;

int64_t zm_host_call(int operation, int64_t *at) {
  const uint8_t *to = (const uint8_t *)(uintptr_t)at[1];
  int64_t result = real_host_call(operation, at);
  if (operation == ZM_OP_READ && result > 0) {
    saved = realloc(saved, saved_size + (size_t)result);
    memcpy(saved + saved_size, to, (size_t)result);
    saved_size += (size_t)result;
  }
  return result;
}
#else
static uint8_t head[4];
static size_t head_left, body_left;
static unsigned sequence, turns;

static int64_t fake_read(uint8_t *to, size_t size) {
  if (flags & SLOW) {
    size = size > 61 ? 61 : size;
    if (turns++ % 3 == 1) {
      return ZM_WAIT_READ;
    }
  }
  if (flags & RAW) {
    size = size < left ? size : left;
    memcpy(to, input, size);
    input += size;
    left -= size;
    return (int64_t)size;
  }
  if (!head_left && !body_left) {
    if (left < 2) {
      return 0;
    }
    body_left = input[0] | (size_t)input[1] << 8;
    input += 2;
    left -= 2;
    body_left = body_left < left ? body_left : left;
    head[0] = (uint8_t)body_left;
    head[1] = (uint8_t)(body_left >> 8);
    head[2] = 0;
    head[3] = (uint8_t)sequence++;
    head_left = 4;
  }
  if (head_left) {
    size = size < head_left ? size : head_left;
    memcpy(to, head + 4 - head_left, size);
    head_left -= size;
  } else {
    size = size < body_left ? size : body_left;
    memcpy(to, input, size);
    input += size;
    left -= size;
    body_left -= size;
  }
  return (int64_t)size;
}

static int64_t copy(const void *data, size_t size, int64_t *length) {
  uint8_t *result = malloc(size + 1);
  memcpy(result, data, size);
  result[size] = 0;
  if (length) {
    *length = (int64_t)size;
  }
  return (int64_t)(uintptr_t)result;
}

int64_t zm_host_call(int operation, int64_t *at) {
  static int64_t now;
  static unsigned pieces;
  uint8_t key[256] = {0};
  uint8_t *data = (uint8_t *)(uintptr_t)at[1];
  size_t size = (size_t)at[2];
  switch (operation) {
  case ZM_OP_READ:
    at[0] = fake_read(data, size);
    break;
  case ZM_OP_WRITE:
    look(data, size);
    for (size_t i = 0; i + 4 <= size;) {
      sequence = data[i + 3] + 1u;
      i += 4 + (data[i] | (size_t)data[i + 1] << 8 | (size_t)data[i + 2] << 16);
    }
    at[0] = at[2];
    break;
  case ZM_OP_WAIT:
    at[0] = at[1];
    break;
  case ZM_OP_CLOCK:
    at[0] = ++now;
    break;
  case ZM_OP_ENCRYPT:
    at[0] = copy(key, sizeof key, &at[1]);
    break;
  case ZM_OP_ABOUT:
  case ZM_OP_PASSWORD:
    at[0] = copy("text", 4, NULL);
    break;
  case ZM_OP_PROBLEM:
    at[0] = 104;
    at[1] = copy("ended", 5, NULL);
    break;
  case ZM_OP_FILE_READ:
    size = ++pieces % 3 && size > 9 ? 9 : 0;
    memcpy(data, "4\tfour\n5\t", size);
    at[0] = (int64_t)size;
    break;
  default:
    at[0] = at[1] = 0;
  }
  return at[0];
}
#endif

static void look_fields(const MYSQL_FIELD *f, unsigned count) {
  for (unsigned i = 0; f && i < count; i++) {
    MARIADB_CONST_STRING attr = {0};
    look_text(f[i].name);
    look_text(f[i].org_name);
    look_text(f[i].table);
    look_text(f[i].org_table);
    look_text(f[i].db);
    look_text(f[i].def);
    look(f[i].name, f[i].name_length);
    look(f[i].def, f[i].def_length);
    if (!mariadb_field_attr(&attr, &f[i], MARIADB_FIELD_ATTR_DATA_TYPE_NAME)) {
      look(attr.str, attr.length);
    }
  }
}

static void look_connection(MYSQL *m) {
  look_text(mysql_error(m));
  look_text(mysql_sqlstate(m));
  look_text(mysql_info(m));
  look_text(mysql_get_server_info(m));
  look_text(mysql_character_set_name(m));
  for (int kind = SESSION_TRACK_BEGIN; kind <= SESSION_TRACK_END; kind++) {
    const char *data;
    size_t size;
    int more = mysql_session_track_get_first(m, kind, &data, &size);
    while (!more) {
      look(data, size);
      more = mysql_session_track_get_next(m, kind, &data, &size);
    }
  }
}

static void look_result(MYSQL_RES *res) {
  if (!res) {
    return;
  }
  unsigned count = mysql_num_fields(res);
  MYSQL_ROW row;
  look_fields(mysql_fetch_fields(res), count);
  while ((row = mysql_fetch_row(res))) {
    unsigned long *lengths = mysql_fetch_lengths(res);
    for (unsigned i = 0; i < count; i++) {
      look(row[i], row[i] ? lengths[i] + 1 : 0);
    }
  }
  mysql_free_result(res);
}

/* Take all results of a query, stored and row by row in turn. */
static void query(MYSQL *m, const char *sql) {
  if (mysql_query(m, sql)) {
    look_connection(m);
    return;
  }
  int status, turn = 0;
  do {
    look_result(turn++ % 2 ? mysql_use_result(m) : mysql_store_result(m));
    look_connection(m);
    status = mysql_next_result(m);
  } while (!status);
}

static void login(MYSQL *m) {
  query(m, "SELECT CURRENT_USER()");
  look_text(mysql_stat(m));
  mysql_ping(m);
  mysql_change_user(m, "tester", "other", "test");
  look_connection(m);
  mysql_reset_connection(m);
  mysql_select_db(m, "test");
  look_connection(m);
}

static void texts(MYSQL *m) {
  query(m, "SELECT 1, 'text', NULL, 2.5; SELECT * FROM listed; SET @a = 1; "
           "SELECT 'x' UNION SELECT REPEAT('y', 300)");
  query(m, "SET session_track_schema = ON");
  query(m, "SET session_track_state_change = ON");
  query(m, "USE information_schema");
  query(m, "USE test");
  look_result(mysql_list_tables(m, "%"));
  look_result(mysql_list_fields(m, "listed", "%"));
  look_result(mysql_list_dbs(m, "t%"));
  look_result(mysql_list_processes(m));
  query(m, "SELECT * FROM nowhere");
}

/* Take the values of a statement in every type and with buffers that are too small. */
static void take(MYSQL_STMT *stmt) {
  static const enum enum_field_types types[] = {
      MYSQL_TYPE_TINY,     MYSQL_TYPE_SHORT, MYSQL_TYPE_LONG,
      MYSQL_TYPE_LONGLONG, MYSQL_TYPE_FLOAT, MYSQL_TYPE_DOUBLE,
      MYSQL_TYPE_DATE,     MYSQL_TYPE_TIME,  MYSQL_TYPE_DATETIME,
      MYSQL_TYPE_STRING,   MYSQL_TYPE_BLOB,  MYSQL_TYPE_NEWDECIMAL,
      MYSQL_TYPE_BIT,      MYSQL_TYPE_YEAR,  MYSQL_TYPE_VAR_STRING,
      MYSQL_TYPE_NULL};

  enum { COLUMNS = 12, TYPES = sizeof types / sizeof *types };

  union {
    double number;
    MYSQL_TIME time;
    char text[24];
  } values[COLUMNS];

  MYSQL_BIND out[COLUMNS];
  unsigned count = mysql_stmt_field_count(stmt), turn = 0;
  unsigned long lengths[COLUMNS];
  bool nulls[COLUMNS], cut[COLUMNS];
  MYSQL_RES *metadata = mysql_stmt_result_metadata(stmt);
  if (metadata) {
    look_fields(mysql_fetch_fields(metadata), mysql_num_fields(metadata));
    mysql_free_result(metadata);
  }
  if (!count || count > COLUMNS) {
    return;
  }
  int status;
  do {
    memset(out, 0, sizeof out);
    for (unsigned i = 0; i < count; i++) {
      out[i].buffer_type = types[(i + turn) % TYPES];
      out[i].is_unsigned = turn / TYPES % 2;
      out[i].buffer = &values[i];
      out[i].buffer_length = turn % 5 ? sizeof values[i].text : turn % 3;
      out[i].length = &lengths[i];
      out[i].is_null = &nulls[i];
      out[i].error = &cut[i];
    }
    turn++;
    if (mysql_stmt_bind_result(stmt, out)) {
      return;
    }
    status = mysql_stmt_fetch(stmt);
    for (unsigned i = 0; i < count && (!status || status == MYSQL_DATA_TRUNCATED);
         i++) {
      for (unsigned type = 0; type < TYPES; type += 3) {
        out[i].buffer_type = types[(type + turn) % TYPES];
        out[i].buffer_length = sizeof values[i].text;
        mysql_stmt_fetch_column(stmt, &out[i], i, turn % 9);
      }
    }
  } while (!status || status == MYSQL_DATA_TRUNCATED);
}

static void prepared(MYSQL *m, const char *sql, unsigned long cursor, bool store) {
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  unsigned long rows = 2;
  bool longest = true;
  int id = 3;
  char text[] = "abc";
  unsigned long length = 3;
  MYSQL_BIND in[4];
  mysql_stmt_attr_set(stmt, STMT_ATTR_CURSOR_TYPE, &cursor);
  mysql_stmt_attr_set(stmt, STMT_ATTR_PREFETCH_ROWS, &rows);
  mysql_stmt_attr_set(stmt, STMT_ATTR_UPDATE_MAX_LENGTH, &longest);
  if (!mysql_stmt_prepare(stmt, sql, strlen(sql))) {
    unsigned long count = mysql_stmt_param_count(stmt);
    memset(in, 0, sizeof in);
    for (int i = 0; i < 4; i++) {
      in[i].buffer_type = i % 2 ? MYSQL_TYPE_STRING : MYSQL_TYPE_LONG;
      in[i].buffer = i % 2 ? (void *)text : (void *)&id;
      in[i].length = &length;
      in[i].buffer_length = 3;
    }
    if (count <= 4 && !mysql_stmt_bind_param(stmt, in)) {
      mysql_stmt_send_long_data(stmt, 1, "long", 4);
      if (!mysql_stmt_execute(stmt)) {
        int status;
        do {
          if (store) {
            mysql_stmt_store_result(stmt);
            mysql_stmt_data_seek(stmt, mysql_stmt_num_rows(stmt) / 2);
          }
          take(stmt);
          mysql_stmt_free_result(stmt);
          status = mysql_stmt_next_result(stmt);
        } while (!status);
        mysql_stmt_execute(stmt);
        mysql_stmt_reset(stmt);
      }
    }
  }
  look_text(mysql_stmt_error(stmt));
  mysql_stmt_close(stmt);
  look_connection(m);
}

static const char all_types[] =
    "SELECT CAST(1 AS SIGNED), CAST(2 AS UNSIGNED), 2.5e0, 1.25, 'text', NULL, "
    "DATE'2026-12-29', TIME'-101:02:03.5', TIMESTAMP'2026-12-29 01:02:03.25', "
    "CAST('b' AS BINARY(3)), b'101', ? UNION ALL SELECT -1, 0, -1e300, 0, '', 'x', "
    "'2000-01-01', '00:00:00', '2000-01-01', '', b'0', ?";

static void statements(MYSQL *m) {
  prepared(m, all_types, CURSOR_TYPE_NO_CURSOR, false);
  prepared(m, all_types, CURSOR_TYPE_NO_CURSOR, true);
  prepared(m, all_types, CURSOR_TYPE_READ_ONLY, false);
}

static void procedures(MYSQL *m) {
  prepared(m, "CALL pair(?, ?)", CURSOR_TYPE_NO_CURSOR, true);
  query(m, "SET @b = 4");
  query(m, "CALL pair(3, @b)");
  prepared(m, "SELECT table_name, ? FROM information_schema.tables LIMIT 7",
           CURSOR_TYPE_READ_ONLY, true);
}

static void many(MYSQL *m) {
  MYSQL_STMT *stmt = mysql_stmt_init(m);
  static const char sql[] = "INSERT INTO bulk VALUES (?) RETURNING id";
  int ids[] = {1, 2, 3};
  unsigned int rows = 3;
  MYSQL_BIND in;
  memset(&in, 0, sizeof in);
  in.buffer_type = MYSQL_TYPE_LONG;
  in.buffer = ids;
  query(m, "CREATE TEMPORARY TABLE bulk (id INT)");
  if (!mysql_stmt_prepare(stmt, sql, sizeof sql - 1) &&
      !mysql_stmt_attr_set(stmt, STMT_ATTR_ARRAY_SIZE, &rows) &&
      mysql_stmt_param_count(stmt) == 1 && !mysql_stmt_bind_param(stmt, &in) &&
      !mysql_stmt_execute(stmt)) {
    take(stmt);
  }
  look_text(mysql_stmt_error(stmt));
  mysql_stmt_close(stmt);
}

static void files(MYSQL *m) {
  const char *folder = getenv("MYSQL_TEST_FILES");
  char sql[600];
  snprintf(sql, sizeof sql, "LOAD DATA LOCAL INFILE '%s/rows.txt' INTO TABLE loaded",
           folder ? folder : "");
  query(m, "CREATE TEMPORARY TABLE loaded (n INT, t TEXT)");
  query(m, sql);
  query(m, "SELECT * FROM loaded");
}

static void change_much(MYSQL *m) {
  /* These change the rows and events of MariaDB only. */
  query(m, "SET GLOBAL binlog_row_metadata = 'FULL'");
  query(
      m,
      "CREATE OR REPLACE TABLE kinds (a TINYINT, b BIGINT UNSIGNED, c DECIMAL(20, 9), "
      "d DOUBLE, e FLOAT, f BIT(12), g YEAR, h DATE, i TIME(2), j TIMESTAMP(6) NULL, "
      "k CHAR(9), l BINARY(3), m VARCHAR(300), n SET('p', 'q'), o MEDIUMBLOB, "
      "p VARCHAR(300) COMPRESSED, q TEXT COMPRESSED, r UUID)");
  query(m, "INSERT INTO kinds VALUES (-1, 2, -3.5, 4, 5, 6, 2007, '2008-09-10', "
           "'-11:12:13.14', '2015-01-06 17:18:19.2', 'twenty', 'abc', 'text', 'p,q', "
           "'blob', REPEAT('packed', 40), REPEAT('more', 40), UUID())");
  query(m, "SET SESSION binlog_row_image = 'MINIMAL'");
  query(m, "UPDATE kinds SET a = 2, q = NULL");
  query(m, "SET SESSION binlog_row_image = 'FULL'");
  query(m, "CREATE OR REPLACE TABLE fuzzed (id INT PRIMARY KEY, t TEXT, d DATETIME(3), "
           "e ENUM('a', 'b'))");
  query(m, "INSERT INTO fuzzed VALUES (1, 'one', NOW(3), 'a'), (2, NULL, NULL, 'b')");
  query(m, "SET @v = 'value'");
  query(m, "SET SESSION binlog_format = 'STATEMENT'");
  query(m, "INSERT INTO fuzzed VALUES (3, @v, NULL, NULL)");
  query(m, "SET SESSION binlog_format = 'ROW'");
  query(m, "UPDATE fuzzed SET t = 'two' WHERE id = 2");
  query(m, "DROP TABLE fuzzed");
}

static void reading_log(MYSQL *m) {
  MYSQL_RPL log;
  memset(&log, 0, sizeof log);
  log.start_position = 4;
  log.flags = MYSQL_RPL_SKIP_HEARTBEAT | 1;
  change_much(m);
  query(m, "SET @master_binlog_checksum = 'NONE', @source_binlog_checksum = 'NONE'");
  if (!mysql_binlog_open(m, &log)) {
    while (!mysql_binlog_fetch(m, &log) && log.size) {
      look(log.buffer, log.size);
    }
  }
  mysql_binlog_close(m, &log);
}

static void look_string(MARIADB_STRING text) {
  look(text.str, text.length);
}

static void look_rows(const MARIADB_RPL_ROW *row) {
  for (; row; row = row->next) {
    for (uint32_t i = 0; i < row->column_count; i++) {
      const MARIADB_RPL_VALUE *v = &row->columns[i];
      bool text = v->field_type == MYSQL_TYPE_VARCHAR ||
                  v->field_type == MYSQL_TYPE_BIT ||
                  v->field_type == MYSQL_TYPE_NEWDECIMAL ||
                  (v->field_type >= MYSQL_TYPE_TINY_BLOB &&
                   v->field_type <= MYSQL_TYPE_GEOMETRY);
      if (!v->is_null && text) {
        look_string(v->val.str);
      } else {
        look(&v->val, sizeof v->val);
      }
    }
  }
}

static void look_event(MARIADB_RPL_EVENT *e) {
  switch ((int)e->event_type) {
  case ROTATE_EVENT:
    look_string(e->event.rotate.filename);
    break;
  case QUERY_EVENT:
    look_string(e->event.query.database);
    look_string(e->event.query.statement);
    look_string(e->event.query.status);
    break;
  case FORMAT_DESCRIPTION_EVENT:
    look_text(e->event.format_description.server_version);
    look_string(e->event.format_description.post_header_lengths);
    break;
  case GTID_LIST_EVENT:
    look(e->event.gtid_list.gtid,
         e->event.gtid_list.gtid_cnt * sizeof *e->event.gtid_list.gtid);
    break;
  case GTID_EVENT:
    look_string(e->event.gtid.xid);
    break;
  case ANNOTATE_ROWS_EVENT:
    look_string(e->event.annotate_rows.statement);
    break;
  case TABLE_MAP_EVENT:
    look_string(e->event.table_map.database);
    look_string(e->event.table_map.table);
    look_string(e->event.table_map.column_types);
    look_string(e->event.table_map.metadata);
    look(e->event.table_map.null_indicator, (e->event.table_map.column_count + 7) / 8);
    look(e->event.table_map.column_names.data, e->event.table_map.column_names.length);
    break;
  case USER_VAR_EVENT:
    look_string(e->event.uservar.name);
    look_string(e->event.uservar.value);
    break;
  case WRITE_ROWS_EVENT_V1:
  case UPDATE_ROWS_EVENT_V1:
  case DELETE_ROWS_EVENT_V1:
  case WRITE_ROWS_EVENT:
  case UPDATE_ROWS_EVENT:
  case DELETE_ROWS_EVENT:
    look(e->event.rows.column_bitmap, (e->event.rows.column_count + 7) / 8);
    look(e->event.rows.column_update_bitmap,
         e->event.rows.column_update_bitmap ? (e->event.rows.column_count + 7) / 8 : 0);
    look(e->event.rows.row_data, e->event.rows.row_data_size);
    look(e->event.rows.extra_data, e->event.rows.extra_data_size);
    break;
  }
}

static void replica(MYSQL *m) {
  MARIADB_RPL *r = mariadb_rpl_init(m);
  MARIADB_RPL_EVENT *e, *table = NULL;
  change_much(m);
  mariadb_rpl_optionsv(r, MARIADB_RPL_SERVER_ID, 77u);
  mariadb_rpl_optionsv(r, MARIADB_RPL_START, 4ul);
  mariadb_rpl_optionsv(r, MARIADB_RPL_FLAGS,
                       MARIADB_RPL_BINLOG_DUMP_NON_BLOCK |
                           MARIADB_RPL_BINLOG_SEND_ANNOTATE_ROWS);
  mariadb_rpl_optionsv(r, MARIADB_RPL_UNCOMPRESS, 1u);
  if (!mariadb_rpl_open(r)) {
    while ((e = mariadb_rpl_fetch(r, NULL))) {
      look_event(e);
      if (e->event_type == TABLE_MAP_EVENT) {
        mariadb_free_rpl_event(table);
        table = e;
        continue;
      }
      look_rows(mariadb_rpl_extract_rows(r, table, e));
      mariadb_free_rpl_event(e);
    }
  }
  mariadb_free_rpl_event(table);
  look_text(mariadb_rpl_error(r));
  mariadb_rpl_close(r);
}

static void (*const programs[])(MYSQL *) = {login, texts, statements,  procedures,
                                            many,  files, reading_log, replica};

enum { PROGRAMS = sizeof programs / sizeof *programs };

static void run(const char *user) {
  MYSQL *m = mysql_init(NULL);
  const char *port = getenv("MYSQL_TEST_PORT");
  unsigned int mode = SSL_MODE_DISABLED, yes = 1;
  mysql_options(m, MYSQL_OPT_SSL_MODE, &mode);
  mysql_options(m, MYSQL_OPT_LOCAL_INFILE, &yes);
  mysql_options(m, MYSQL_OPT_GET_SERVER_PUBLIC_KEY, &yes);
  mysql_options(m, MYSQL_ENABLE_CLEARTEXT_PLUGIN, &yes);
  if (flags & (ZLIB | ZSTANDARD)) {
    mysql_options(m, MYSQL_OPT_COMPRESSION_ALGORITHMS,
                  flags & ZLIB ? "zlib,uncompressed" : "zstd,uncompressed");
  }
  bool main_account = !strcmp(user, "tester");
  const char *path = main_account ? getenv("MYSQL_TEST") : NULL;
  if (mysql_real_connect(
          m, path ? NULL : "127.0.0.1", user, main_account ? "" : "correct horse",
          "test", port ? (unsigned)atoi(port) : 1, path, CLIENT_MULTI_STATEMENTS)) {
    programs[program](m);
  }
  look_connection(m);
  mysql_close(m);
}

#ifdef RECORD
int main(int argc, char **argv) {
  if (argc != 5) {
    return 2;
  }
  program = atoi(argv[1]);
  flags = atoi(argv[2]);
  run(argv[3]);
  FILE *out = fopen(argv[4], "wb");
  fputc(program, out);
  fputc(flags, out);
  if (flags & RAW) {
    fwrite(saved, 1, saved_size, out);
  }
  for (size_t at = 0; !(flags & RAW) && at + 4 <= saved_size;) {
    size_t size = saved[at] | (size_t)saved[at + 1] << 8 | (size_t)saved[at + 2] << 16;
    if (size > 65535 || size > saved_size - at - 4) {
      return 3;
    }
    fwrite(saved + at, 1, 2, out);
    fwrite(saved + at + 4, 1, size, out);
    at += 4 + size;
  }
  fclose(out);
  free(saved);
  return 0;
}
#else
int LLVMFuzzerTestOneInput(const uint8_t *data, size_t size) {
  if (size < 2) {
    return -1;
  }
  program = data[0] % PROGRAMS;
  flags = data[1];
  input = data + 2;
  left = size - 2;
  head_left = body_left = sequence = turns = 0;
  run("tester");
  /* A key that one server gave must not help the next input. */
  mysql_reset_server_public_key();
  return 0;
}
#endif
