#ifndef ZIRAN_MYSQL_QUERY_H
#define ZIRAN_MYSQL_QUERY_H

/* Commands and their results. */
#include "charset.h"
#include "files.h"
#include "value.h"

typedef struct ZmRow {
  struct ZmRow *next;
  unsigned long *lengths;
  char *values[];
} ZmRow;

typedef ZmRow *MYSQL_ROW_OFFSET;

/* The columns of a statement, which its results share. */
typedef struct {
  int uses;
  unsigned int count;
  MYSQL_FIELD *fields;
  ZsqlPool pool;
} ZmColumns;

static inline void zm_columns_free(ZmColumns **own) {
  if (*own && !--(*own)->uses) {
    zsql_pool_free(&(*own)->pool);
    free(*own);
  }
  *own = NULL;
}

struct MYSQL_RES {
  /* The connection that still has rows of this result, or NULL. */
  MYSQL *client;
  ZsqlPool pool;
  ZmColumns *shared;
  MYSQL_FIELD *fields;
  unsigned int count, field_at;
  bool ended;
  uint64_t total;
  /* The rows, the one that comes next, and the present one. */
  ZmRow *rows, *last, *next, *row;
  /* The present row of a result that is not stored. */
  ZsqlBuffer bytes;
};

/* Make the connection ready for a command. Connects again if the program wants that. */
static inline ZmStatus zm_start(MYSQL *m);

/* ---- simple commands ---- */

/* Send a command and wait for the first packet of its answer. */
static inline ZmStatus zm_ask(MYSQL *m, int command, const void *data, size_t size) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_command);
  ZM_STEP(l->at_command, zm_start(m));
  zsql_put(zm_command(m, command), data, size);
  ZM_STEP(l->at_command, zm_send(m));
  ZM_STEP(l->at_command, zm_reply(m));
  ZM_END(l->at_command);
}

/* Send a command that has no result. */
static inline ZmStatus zm_tell(MYSQL *m, int command, const void *data, size_t size) {
  ZmStatus status = zm_ask(m, command, data, size);
  if (status == NET_ASYNC_COMPLETE) {
    int first = zm_first(m);
    status = first == 254 ? zm_finish(m, true)
             : first == 0 ? zm_finish(m, false)
                          : zm_lost(m, 2027);
  }
  return status;
}

/* ---- the content of files for LOAD DATA LOCAL ---- */

typedef struct ZmFile {
  ZmHandle handle;
  void *custom;
  bool opened;
  int failed;
  char *name;
  char problem[512];
} ZmFile;

/* The program's own way to read the files. */
static inline bool zm_file_custom(const MYSQL *m) {
  return m->infile.open && m->infile.read && m->infile.close && m->infile.error;
}

static inline void zm_file_problem(MYSQL *m, ZmFile *f, int code) {
  if (zm_file_custom(m)) {
    f->failed = m->infile.error(f->custom, f->problem, sizeof f->problem);
    return;
  }
  char *reason = zm_about_error(code);
  f->failed = 2;
  snprintf(f->problem, sizeof f->problem, "File '%.300s' not found (OS errno %d - %s)",
           f->name, code, reason ? reason : "");
  free(reason);
}

static inline ZmStatus zm_file_open(MYSQL *m) {
  size_t size = zm_left(&m->link.packet) - 1;
  ZmFile *f = calloc(1, sizeof *f);
  char *name = zm_copy(m->link.packet.at + 1, size);
  const char *folder = zm_text_of(m, MYSQL_OPT_LOAD_DATA_LOCAL_DIR);
  bool any = m->settings[MYSQL_OPT_LOCAL_INFILE].number || !folder;
  if (!f || !name) {
    free(f);
    free(name);
    return zm_lost(m, 2008);
  }
  m->file = f;
  f->name = name;
  if (!(m->client_flag & CLIENT_LOCAL_FILES)) {
    f->failed = 2068;
    snprintf(f->problem, sizeof f->problem, "%s", zm_error_text(2068));
  } else if (zm_file_custom(m)) {
    f->opened = true;
    if (m->infile.open(&f->custom, name, m->infile.data)) {
      zm_file_problem(m, f, 0);
    }
  } else {
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&f->handle), ZSQL_ADDRESS(name),
                            ZSQL_ADDRESS(any ? NULL : folder)};
    int code = (int)zm_host(ZM_OP_FILE_OPEN, at);
    f->opened = !code;
    if (code && !any && code == EACCES) {
      f->failed = 2068;
      snprintf(f->problem, sizeof f->problem, "%s", zm_error_text(2068));
    } else if (code) {
      zm_file_problem(m, f, code);
    }
  }
  return NET_ASYNC_COMPLETE;
}

/* Compose the next packet with content. The last one is empty. */
static inline bool zm_file_part(MYSQL *m) {
  enum { PART = 65536 };

  ZmFile *f = m->file;
  ZsqlBuffer *b = zm_compose(m);
  unsigned char *room = f->failed ? NULL : zsql_room(b, PART);
  int64_t count = 0;
  if (room && zm_file_custom(m)) {
    count = m->infile.read(f->custom, (char *)room, PART);
  } else if (room) {
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&f->handle), ZSQL_ADDRESS(room), PART};
    count = zm_host(ZM_OP_FILE_READ, at);
  }
  if (count < 0 || count > PART) {
    zm_file_problem(m, f, (int)-count);
    count = 0;
  }
  b->size += (size_t)count;
  return count > 0;
}

static inline void zm_file_close(MYSQL *m) {
  ZmFile *f = m->file;
  if (!f) {
    return;
  }
  if (f->opened && zm_file_custom(m)) {
    m->infile.close(f->custom);
  } else if (f->opened) {
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&f->handle)};
    zm_host(ZM_OP_FILE_CLOSE, at);
  }
  free(f->name);
  free(f);
  m->file = NULL;
}

/* Send the file that the server asked for, and read what the server did with it. */
static inline ZmStatus zm_send_file(MYSQL *m) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_file);
  if (zm_file_open(m) != NET_ASYNC_COMPLETE) {
    ZM_LEAVE(l->at_file, NET_ASYNC_ERROR);
  }
  while (zm_file_part(m)) {
    ZM_STEP(l->at_file, zm_send(m));
  }
  ZM_STEP(l->at_file, zm_send(m));
  ZM_PLACE(l->at_file);
  ZmStatus status = zm_reply(m);
  if (status == NET_ASYNC_NOT_READY) {
    return status;
  }
  /* A problem of the client is the reason for whatever the server says. */
  if (l->open && m->file->failed) {
    zm_fail_as(m, (unsigned)m->file->failed, "%s", m->file->problem);
    status = NET_ASYNC_ERROR;
  }
  zm_file_close(m);
  ZM_LEAVE(l->at_file, status);
  ZM_END(l->at_file);
}

static inline void
mysql_set_local_infile_handler(MYSQL *m, int (*open)(void **, const char *, void *),
                               int (*read)(void *, char *, unsigned int),
                               void (*close)(void *),
                               int (*error)(void *, char *, unsigned int), void *data) {
  m->infile.open = open;
  m->infile.read = read;
  m->infile.close = close;
  m->infile.error = error;
  m->infile.data = data;
}

static inline void mysql_set_local_infile_default(MYSQL *m) {
  memset(&m->infile, 0, sizeof m->infile);
}

/* ---- the columns of a result ---- */

typedef struct {
  const char *text[2];
  size_t size[2];
} ZmFieldMore;

/* MariaDB tells more about a column, such as the name of a type of a plugin. */
static inline bool zm_read_more(MYSQL *m, ZmReader *all, MYSQL_FIELD *f) {
  size_t size;
  const unsigned char *data = zm_bytes(all, &size);
  if (!data) {
    return false;
  }
  ZmReader r = zm_reader(data, size);
  while (!r.bad && zm_left(&r)) {
    unsigned int kind = (unsigned int)zm_int(&r, 1);
    ZmFieldMore *more = f->extension;
    data = zm_bytes(&r, &size);
    if (data && kind < 2) {
      if (!more) {
        f->extension = more = zsql_pool_take(&m->pool, sizeof *more);
        if (!more) {
          return false;
        }
        memset(more, 0, sizeof *more);
      }
      more->text[kind] = zsql_pool_copy(&m->pool, data, size);
      more->size[kind] = size;
    }
  }
  return !r.bad;
}

static inline bool zm_read_field(MYSQL *m, MYSQL_FIELD *f, bool with_default) {
  ZmReader *r = &m->link.packet;
  char **texts[] = {&f->catalog,   &f->db,   &f->table,
                    &f->org_table, &f->name, &f->org_name};
  unsigned int *sizes[] = {&f->catalog_length,   &f->db_length,   &f->table_length,
                           &f->org_table_length, &f->name_length, &f->org_name_length};
  size_t size;
  memset(f, 0, sizeof *f);
  for (int i = 0; i < 6; i++) {
    const unsigned char *data = zm_bytes(r, &size);
    *texts[i] = data ? zsql_pool_copy(&m->pool, data, size) : NULL;
    *sizes[i] = (unsigned int)size;
    if (!*texts[i]) {
      return false;
    }
  }
  if ((m->extended_capabilities & 8) && !zm_read_more(m, r, f)) {
    return false;
  }
  size = (size_t)zm_length(r, NULL);
  if (r->bad || size < 10 || size > zm_left(r)) {
    return false;
  }
  f->charsetnr = (unsigned int)zm_int(r, 2);
  f->length = (unsigned long)zm_int(r, 4);
  f->type = (enum enum_field_types)zm_int(r, 1);
  f->flags = (unsigned int)zm_int(r, 2);
  f->decimals = (unsigned int)zm_int(r, 1);
  zm_take(r, size - 10);
  if (IS_NUM(f->type)) {
    f->flags |= NUM_FLAG;
  }
  if (with_default && zm_left(r)) {
    const unsigned char *data = zm_bytes(r, &size);
    if (data) {
      f->def = zsql_pool_copy(&m->pool, data, size);
      f->def_length = (unsigned int)size;
    }
  }
  return !r->bad;
}

/* Forget columns that no result has taken. */
static inline void zm_forget_fields(MYSQL *m) {
  zsql_pool_free(&m->pool);
  m->fields = NULL;
  m->columns = m->got = 0;
}

/* Read the definitions of COUNT columns into the pool of the connection. */
static inline ZmStatus zm_read_fields(MYSQL *m, uint64_t count) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_fields);
  zm_forget_fields(m);
  m->columns = count;
  if (m->metadata) {
    m->fields = zsql_pool_take(&m->pool, (size_t)count * sizeof *m->fields);
    if (!m->fields) {
      ZM_LEAVE(l->at_fields, zm_lost(m, 2008));
    }
    for (; m->got < m->columns; m->got++) {
      ZM_STEP(l->at_fields, zm_reply(m));
      if (!zm_read_field(m, &m->fields[m->got], false)) {
        ZM_LEAVE(l->at_fields, zm_lost(m, 2027));
      }
    }
  }
  if (!(m->client_flag & CLIENT_DEPRECATE_EOF)) {
    ZM_STEP(l->at_fields, zm_reply(m));
    if (!zm_is_end(m)) {
      ZM_LEAVE(l->at_fields, zm_lost(m, 2027));
    }
    if (zm_finish(m, true)) {
      ZM_LEAVE(l->at_fields, NET_ASYNC_ERROR);
    }
  }
  ZM_END(l->at_fields);
}

/* Read the number of columns. The packets of the two servers differ. */
static inline ZmStatus zm_read_count(MYSQL *m) {
  ZmReader *r = &m->link.packet;
  m->metadata = true;
  if (m->client_flag & CLIENT_OPTIONAL_RESULTSET_METADATA) {
    m->metadata = zm_int(r, 1) == RESULTSET_METADATA_FULL;
  }
  m->columns = zm_length(r, NULL);
  if ((m->extended_capabilities & 16) && zm_left(r)) {
    m->metadata = zm_int(r, 1) != 0;
  }
  return r->bad || !m->columns || m->columns > 65535 ? zm_lost(m, 2027)
                                                     : NET_ASYNC_COMPLETE;
}

/* Whether the present packet ends a command without a result. The number of columns
 * can also begin with a zero byte, but only in a shorter packet. */
static inline bool zm_is_done(const MYSQL *m) {
  return zm_first(m) == 0 && zm_left(&m->link.packet) >= 7;
}

/* Read the answer to a query up to its first row. */
static inline ZmStatus zm_read_answer(MYSQL *m) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_result);
  l->state = ZM_IDLE;
  m->field_count = 0;
  m->server_status &= ~(unsigned)SERVER_MORE_RESULTS_EXISTS;
  ZM_STEP(l->at_result, zm_reply(m));
  if (zm_first(m) == 251) {
    ZM_STEP(l->at_result, zm_send_file(m));
  }
  if (zm_is_done(m)) {
    ZM_LEAVE(l->at_result, zm_finish(m, false));
  }
  if (zm_read_count(m) != NET_ASYNC_COMPLETE) {
    ZM_LEAVE(l->at_result, NET_ASYNC_ERROR);
  }
  ZM_STEP(l->at_result, zm_read_fields(m, m->columns));
  l->state = ZM_FIELDS;
  m->field_count = (unsigned int)m->columns;
  ZM_END(l->at_result);
}

/* ---- queries ---- */

/* Whether the connection can take a command now. */
static inline bool zm_is_free(MYSQL *m) {
  if (m->link.state != ZM_IDLE || (m->server_status & SERVER_MORE_RESULTS_EXISTS)) {
    zm_fail(m, 2014);
    return false;
  }
  return true;
}

static inline void zm_put_query(MYSQL *m, const ZmAttributes *a, const char *sql,
                                unsigned long size) {
  ZsqlBuffer *b = zm_command(m, 3);
  if (m->client_flag & CLIENT_QUERY_ATTRIBUTES) {
    zm_put_length(b, a ? a->count : 0);
    zm_put_length(b, 1);
    if (a) {
      zm_put_parameters(b, NULL, NULL, 0, a, true);
    }
  }
  if (size <= SIZE_MAX / 2) {
    zsql_put(b, sql, (size_t)size);
  } else {
    b->failed = true;
  }
}

static inline ZmStatus zm_send_query(MYSQL *m, const char *sql, unsigned long size) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_command);
  ZM_STEP(l->at_command, zm_start(m));
  zm_put_query(m, m->attributes, sql, size);
  zm_attributes_free(&m->attributes);
  ZM_STEP(l->at_command, zm_send(m));
  l->state = ZM_SENT;
  ZM_END(l->at_command);
}

static inline ZmStatus zm_query(MYSQL *m, const char *sql, unsigned long size) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_query);
  /* A query that was only sent can go on here in nonblocking calls. */
  if (l->state != ZM_SENT || !l->quick) {
    ZM_STEP(l->at_query, zm_send_query(m, sql, size));
  }
  ZM_STEP(l->at_query, zm_read_answer(m));
  ZM_END(l->at_query);
}

static inline int mysql_send_query(MYSQL *m, const char *sql, unsigned long size) {
  zm_block(m);
  return zm_send_query(m, sql, size) != NET_ASYNC_COMPLETE;
}

static inline enum net_async_status
mysql_send_query_nonblocking(MYSQL *m, const char *sql, unsigned long size) {
  m->link.quick = true;
  return zm_send_query(m, sql, size);
}

static inline bool mysql_read_query_result(MYSQL *m) {
  zm_block(m);
  if (m->link.state != ZM_SENT && !m->link.at_result) {
    return zm_fail(m, 2014);
  }
  return zm_read_answer(m) != NET_ASYNC_COMPLETE;
}

static inline int mysql_real_query(MYSQL *m, const char *sql, unsigned long size) {
  zm_block(m);
  return zm_query(m, sql, size) != NET_ASYNC_COMPLETE;
}

static inline enum net_async_status
mysql_real_query_nonblocking(MYSQL *m, const char *sql, unsigned long size) {
  m->link.quick = true;
  return zm_query(m, sql, size);
}

static inline int mysql_query(MYSQL *m, const char *sql) {
  return mysql_real_query(m, sql, (unsigned long)strlen(sql));
}

/* ---- rows ---- */

/* The memory that a row needs: its packet has a length before each value, so that the
 * values fit in the same size with a zero byte after them. */
static inline size_t zm_row_size(const MYSQL *m, unsigned int count) {
  return sizeof(ZmRow) + count * (sizeof(char *) + sizeof(unsigned long)) +
         zm_left(&m->link.packet);
}

static inline bool zm_read_row(MYSQL *m, ZmRow *row, unsigned int count) {
  ZmReader *r = &m->link.packet;
  row->next = NULL;
  row->lengths = (unsigned long *)(void *)(row->values + count);
  char *to = (char *)(row->lengths + count);
  for (unsigned int i = 0; i < count; i++) {
    bool null;
    uint64_t size = zm_length(r, &null);
    const unsigned char *data = null ? NULL : zm_take(r, size);
    row->values[i] = data ? to : NULL;
    row->lengths[i] = data ? (unsigned long)size : 0;
    if (data) {
      memcpy(to, data, (size_t)size);
      to += size;
      *to++ = 0;
    }
  }
  return !r->bad && !zm_left(r);
}

/* Give the columns that the connection read to a new result. */
static inline MYSQL_RES *zm_take_result(MYSQL *m) {
  MYSQL_RES *res = calloc(1, sizeof *res);
  if (!res) {
    return NULL;
  }
  res->client = m;
  res->fields = m->fields;
  res->count = (unsigned int)m->columns;
  res->pool = m->pool;
  m->pool.blocks = NULL;
  zm_forget_fields(m);
  m->result = res;
  m->link.state = ZM_ROWS;
  return res;
}

/* Give the columns that the connection read to a statement. */
static inline ZmColumns *zm_take_columns(MYSQL *m) {
  ZmColumns *c = calloc(1, sizeof *c);
  if (c) {
    c->uses = 1;
    c->count = (unsigned int)m->columns;
    c->fields = m->fields;
    c->pool = m->pool;
    m->pool.blocks = NULL;
    zm_forget_fields(m);
  }
  return c;
}

/* The rows of a result ended, or cannot be read. */
static inline void zm_end_rows(MYSQL *m) {
  if (m->result) {
    m->result->client = NULL;
    m->result->ended = true;
    m->result = NULL;
  }
  m->reading = NULL;
  m->link.state = ZM_IDLE;
}

/* Read the next packet of the rows. ROW is false at their end. */
static inline ZmStatus zm_next_packet(MYSQL *m, bool *row) {
  ZmStatus status = zm_receive(m);
  *row = false;
  if (status == NET_ASYNC_COMPLETE && zm_first(m) == 255) {
    status = zm_server_error(m);
  }
  if (status == NET_ASYNC_COMPLETE) {
    *row = !zm_is_end(m);
    if (!*row) {
      status = zm_finish(m, true);
    }
  }
  if (status != NET_ASYNC_NOT_READY && !*row) {
    zm_end_rows(m);
  }
  return status;
}

/* Read the next row of a result that is not stored. */
static inline ZmStatus zm_next_row(MYSQL_RES *res) {
  MYSQL *m = res->client;
  bool row;
  ZmStatus status = zm_next_packet(m, &row);
  if (status == NET_ASYNC_NOT_READY) {
    return status;
  }
  res->row = NULL;
  if (status != NET_ASYNC_COMPLETE || !row) {
    return status;
  }
  res->bytes.size = 0;
  res->row = (ZmRow *)(void *)zsql_room(&res->bytes, zm_row_size(m, res->count));
  if (!res->row || !zm_read_row(m, res->row, res->count)) {
    status = zm_lost(m, res->row ? 2027 : 2008);
    res->row = NULL;
    zm_end_rows(m);
    return status;
  }
  res->total++;
  return NET_ASYNC_COMPLETE;
}

/* Read all remaining rows and forget them. */
static inline ZmStatus zm_skip_rows(MYSQL *m) {
  bool row = true;
  ZmStatus status = NET_ASYNC_COMPLETE;
  while (row && status == NET_ASYNC_COMPLETE) {
    status = zm_next_packet(m, &row);
  }
  return status;
}

static inline void zm_add_row(MYSQL_RES *res, ZmRow *row) {
  if (res->last) {
    res->last->next = row;
  } else {
    res->rows = res->next = row;
  }
  res->last = row;
  res->total++;
  for (unsigned int i = 0; res->fields && i < res->count; i++) {
    MYSQL_FIELD *f = &res->fields[i];
    f->max_length = row->lengths[i] > f->max_length ? row->lengths[i] : f->max_length;
  }
}

static inline void zm_free_result(MYSQL_RES *res) {
  zsql_drop(&res->bytes);
  zm_columns_free(&res->shared);
  zsql_pool_free(&res->pool);
  free(res);
}

/* Read all rows into the result. */
static inline ZmStatus zm_read_rows(MYSQL *m, MYSQL_RES *res) {
  bool more = true;
  while (more) {
    ZmStatus status = zm_next_packet(m, &more);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
    if (!more) {
      break;
    }
    ZmRow *row = zsql_pool_take(&res->pool, zm_row_size(m, res->count));
    if (!row || !zm_read_row(m, row, res->count)) {
      zm_lost(m, row ? 2027 : 2008);
      zm_end_rows(m);
      return NET_ASYNC_ERROR;
    }
    zm_add_row(res, row);
  }
  m->affected_rows = res->total;
  return NET_ASYNC_COMPLETE;
}

static inline enum net_async_status mysql_store_result_nonblocking(MYSQL *m,
                                                                   MYSQL_RES **res) {
  m->link.quick = true;
  *res = NULL;
  if (!m->loading) {
    if (!m->field_count && m->link.state == ZM_IDLE) {
      return NET_ASYNC_COMPLETE;
    }
    if (m->link.state != ZM_FIELDS) {
      return zm_refuse(m, 2014);
    }
    m->loading = zm_take_result(m);
    if (!m->loading) {
      return zm_refuse(m, 2008);
    }
  }
  ZmStatus status = zm_read_rows(m, m->loading);
  if (status == NET_ASYNC_NOT_READY) {
    return status;
  }
  if (status == NET_ASYNC_COMPLETE) {
    *res = m->loading;
  } else {
    zm_free_result(m->loading);
  }
  m->loading = NULL;
  return status;
}

static inline MYSQL_RES *mysql_store_result(MYSQL *m) {
  MYSQL_RES *res;
  zm_block(m);
  if (!m->loading) {
    if (!m->field_count && m->link.state == ZM_IDLE) {
      return NULL;
    }
    if (m->link.state != ZM_FIELDS) {
      zm_fail(m, 2014);
      return NULL;
    }
    m->loading = zm_take_result(m);
    if (!m->loading) {
      zm_fail(m, 2008);
      return NULL;
    }
  }
  res = m->loading;
  ZmStatus status = zm_read_rows(m, res);
  if (status == NET_ASYNC_NOT_READY) {
    return NULL;
  }
  m->loading = NULL;
  if (status != NET_ASYNC_COMPLETE) {
    zm_free_result(res);
    return NULL;
  }
  return res;
}

static inline MYSQL_RES *mysql_use_result(MYSQL *m) {
  if (!m->field_count && m->link.state == ZM_IDLE) {
    return NULL;
  }
  if (m->link.state != ZM_FIELDS) {
    zm_fail(m, 2014);
    return NULL;
  }
  MYSQL_RES *res = zm_take_result(m);
  if (!res) {
    zm_fail(m, 2008);
  }
  return res;
}

static inline uint64_t mysql_num_rows(MYSQL_RES *res) {
  return res ? res->total : 0;
}

static inline unsigned int mysql_num_fields(MYSQL_RES *res) {
  return res->count;
}

static inline bool mysql_eof(MYSQL_RES *res) {
  return res->ended;
}

static inline enum enum_resultset_metadata mysql_result_metadata(MYSQL_RES *res) {
  return res->fields ? RESULTSET_METADATA_FULL : RESULTSET_METADATA_NONE;
}

static inline MYSQL_FIELD *mysql_fetch_fields(MYSQL_RES *res) {
  return res->fields;
}

static inline MYSQL_FIELD *mysql_fetch_field_direct(MYSQL_RES *res,
                                                    unsigned int index) {
  return res->fields && index < res->count ? &res->fields[index] : NULL;
}

static inline MYSQL_FIELD *mysql_fetch_field(MYSQL_RES *res) {
  MYSQL_FIELD *field = mysql_fetch_field_direct(res, res->field_at);
  res->field_at += field != NULL;
  return field;
}

static inline MYSQL_FIELD_OFFSET mysql_field_tell(MYSQL_RES *res) {
  return res->field_at;
}

static inline MYSQL_FIELD_OFFSET mysql_field_seek(MYSQL_RES *res,
                                                  MYSQL_FIELD_OFFSET to) {
  MYSQL_FIELD_OFFSET before = res->field_at;
  res->field_at = to;
  return before;
}

static inline MYSQL_ROW_OFFSET mysql_row_tell(MYSQL_RES *res) {
  return res->next;
}

static inline MYSQL_ROW_OFFSET mysql_row_seek(MYSQL_RES *res, MYSQL_ROW_OFFSET to) {
  MYSQL_ROW_OFFSET before = res->next;
  res->next = to;
  res->row = NULL;
  return before;
}

static inline void mysql_data_seek(MYSQL_RES *res, uint64_t index) {
  ZmRow *to = res->rows;
  while (to && index--) {
    to = to->next;
  }
  mysql_row_seek(res, to);
}

static inline MYSQL_ROW mysql_fetch_row(MYSQL_RES *res) {
  if (!res) {
    return NULL;
  }
  if (res->client) {
    zm_block(res->client);
    zm_next_row(res);
  } else {
    res->row = res->next;
    res->next = res->row ? res->row->next : NULL;
  }
  return res->row ? res->row->values : NULL;
}

static inline enum net_async_status mysql_fetch_row_nonblocking(MYSQL_RES *res,
                                                                MYSQL_ROW *row) {
  if (row) {
    *row = NULL;
  }
  if (!res || !row) {
    return NET_ASYNC_ERROR;
  }
  if (!res->client) {
    *row = mysql_fetch_row(res);
    return NET_ASYNC_COMPLETE;
  }
  res->client->link.quick = true;
  ZmStatus status = zm_next_row(res);
  if (status == NET_ASYNC_COMPLETE && res->row) {
    *row = res->row->values;
  }
  return status;
}

static inline unsigned long *mysql_fetch_lengths(MYSQL_RES *res) {
  return res && res->row ? res->row->lengths : NULL;
}

static inline void mysql_free_result(MYSQL_RES *res) {
  if (res) {
    if (res->client) {
      zm_block(res->client);
      if (zm_skip_rows(res->client) == NET_ASYNC_NOT_READY) {
        return;
      }
    }
    zm_free_result(res);
  }
}

static inline enum net_async_status mysql_free_result_nonblocking(MYSQL_RES *res) {
  if (res) {
    if (res->client) {
      res->client->link.quick = true;
      if (zm_skip_rows(res->client) == NET_ASYNC_NOT_READY) {
        return NET_ASYNC_NOT_READY;
      }
    }
    zm_free_result(res);
  }
  return NET_ASYNC_COMPLETE;
}

/* ---- results of the program ---- */

/* A stored result for rows of the program itself, with a copy of its columns. FIELDS
 * can be NULL. Returns NULL if there is no memory, no column, or a column without a
 * name. */
static inline MYSQL_RES *zx_mysql_buffer_create(unsigned int count,
                                                const MYSQL_FIELD *fields) {
  MYSQL_RES *res = count ? calloc(1, sizeof *res) : NULL;
  if (!res) {
    return NULL;
  }
  res->count = count;
  res->ended = true;
  if (!fields) {
    return res;
  }
  res->fields = zsql_pool_take(&res->pool, (size_t)count * sizeof *fields);
  for (unsigned int i = 0; res->fields && i < count; i++) {
    MYSQL_FIELD *f = &res->fields[i];
    *f = fields[i];
    f->extension = NULL;
    f->max_length = 0;
    char **texts[] = {&f->name, &f->org_name, &f->table, &f->org_table,
                      &f->db,   &f->catalog,  &f->def};
    const unsigned int sizes[] = {
        f->name_length, f->org_name_length, f->table_length, f->org_table_length,
        f->db_length,   f->catalog_length,  f->def_length};
    for (int k = 0; k < 7; k++) {
      const char *from = *texts[k];
      *texts[k] = from ? zsql_pool_copy(&res->pool, from, sizes[k]) : NULL;
      if (from ? !*texts[k] : sizes[k] || !k) {
        zm_free_result(res);
        return NULL;
      }
    }
  }
  if (!res->fields) {
    zm_free_result(res);
    return NULL;
  }
  return res;
}

/* Add a row: one value and its length for each column. A value of NULL is SQL NULL.
 * Returns 1 and changes nothing if there is no memory. */
static inline int zx_mysql_buffer_append(MYSQL_RES *res, const char *const *values,
                                         const unsigned long *lengths) {
  if (!res || res->client || !values || !lengths) {
    return 1;
  }
  uint64_t size =
      sizeof(ZmRow) + (uint64_t)res->count * (sizeof(char *) + sizeof(unsigned long));
  for (unsigned int i = 0; i < res->count; i++) {
    if (values[i]) {
      if (lengths[i] >= SIZE_MAX / 4 || size > SIZE_MAX / 4) {
        return 1;
      }
      size += (uint64_t)lengths[i] + 1;
    }
  }
  ZmRow *row = size <= SIZE_MAX / 4 ? zsql_pool_take(&res->pool, (size_t)size) : NULL;
  if (!row) {
    return 1;
  }
  row->next = NULL;
  row->lengths = (unsigned long *)(void *)(row->values + res->count);
  char *to = (char *)(row->lengths + res->count);
  for (unsigned int i = 0; i < res->count; i++) {
    row->values[i] = values[i] ? to : NULL;
    row->lengths[i] = values[i] ? lengths[i] : 0;
    if (values[i]) {
      memcpy(to, values[i], lengths[i]);
      to += lengths[i];
      *to++ = 0;
    }
  }
  if (!res->next) {
    res->next = row;
  }
  zm_add_row(res, row);
  return 0;
}

/* ---- the next result ---- */

static inline ZmStatus zm_next_result(MYSQL *m) {
  if (!m->link.at_result) {
    if (m->link.state != ZM_IDLE) {
      return zm_refuse(m, 2014);
    }
    zm_clear(m);
    m->affected_rows = (uint64_t)-1;
    if (!mysql_more_results(m)) {
      return NET_ASYNC_COMPLETE_NO_MORE_RESULTS;
    }
  }
  return zm_read_answer(m);
}

static inline int mysql_next_result(MYSQL *m) {
  zm_block(m);
  ZmStatus status = zm_next_result(m);
  return status == NET_ASYNC_COMPLETE                   ? 0
         : status == NET_ASYNC_COMPLETE_NO_MORE_RESULTS ? -1
                                                        : 1;
}

static inline enum net_async_status mysql_next_result_nonblocking(MYSQL *m) {
  m->link.quick = true;
  return zm_next_result(m);
}

/* Read and forget everything that a command left. */
static inline ZmStatus zm_skip_results(MYSQL *m) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_drop);
  for (;;) {
    if (l->state == ZM_FIELDS) {
      l->state = ZM_ROWS;
      zm_forget_fields(m);
    }
    if (l->state == ZM_ROWS) {
      ZM_STEP(l->at_drop, zm_skip_rows(m));
    }
    if (!mysql_more_results(m)) {
      break;
    }
    ZM_STEP(l->at_drop, zm_read_answer(m));
  }
  ZM_END(l->at_drop);
}

/* ---- the columns of a table ---- */

/* Ask for the columns, and begin a result for them. */
static inline ZmStatus zm_ask_fields(MYSQL *m, const char *table, const char *wild) {
  ZsqlBuffer data = {0};
  zm_put_text(&data, table);
  zsql_put(&data, wild, wild ? strlen(wild) : 0);
  if (data.failed) {
    zsql_drop(&data);
    return zm_refuse(m, 2008);
  }
  ZmStatus status = zm_ask(m, 4, data.data, data.size);
  zsql_drop(&data);
  if (status == NET_ASYNC_COMPLETE) {
    zm_forget_fields(m);
    m->loading = calloc(1, sizeof *m->loading);
    status = m->loading ? status : zm_lost(m, 2008);
  }
  return status;
}

static inline MYSQL_RES *mysql_list_fields(MYSQL *m, const char *table,
                                           const char *wild) {
  zm_block(m);
  ZmStatus status = m->loading ? zm_reply(m) : zm_ask_fields(m, table, wild);
  MYSQL_RES *res = m->loading;
  while (status == NET_ASYNC_COMPLETE && !zm_is_end(m)) {
    /* The number of columns is not known before their end. */
    if (res->count % 64 == 0) {
      MYSQL_FIELD *more = zsql_pool_take(&m->pool, (res->count + 64) * sizeof *more);
      if (more && res->count) {
        memcpy(more, res->fields, res->count * sizeof *more);
      }
      res->fields = more;
    }
    if (!res->fields || res->count >= 65535 ||
        !zm_read_field(m, &res->fields[res->count++], true)) {
      status = zm_lost(m, res->fields ? 2027 : 2008);
      break;
    }
    status = zm_reply(m);
  }
  if (status == NET_ASYNC_NOT_READY) {
    return NULL;
  }
  if (status == NET_ASYNC_COMPLETE) {
    status = zm_finish(m, true);
  }
  m->loading = NULL;
  if (status != NET_ASYNC_COMPLETE) {
    zm_forget_fields(m);
    free(res);
    return NULL;
  }
  res->ended = true;
  res->pool = m->pool;
  m->pool.blocks = NULL;
  m->field_count = res->count;
  return res;
}

/* ---- commands that are SQL ---- */

static inline MYSQL_RES *zm_show(MYSQL *m, const char *what, const char *wild) {
  size_t size = wild ? strlen(wild) : 0;
  char *sql = malloc(strlen(what) + 2 * size + 10);
  if (!sql) {
    zm_fail(m, 2008);
    return NULL;
  }
  strcpy(sql, what);
  if (size) {
    char *to = sql + strlen(sql);
    strcpy(to, " LIKE '");
    to += 7;
    /* A backslash before % and _ belongs to the pattern, not to the text. */
    for (; *wild; wild++) {
      if (*wild == '\'') {
        *to++ = '\'';
      }
      *to++ = *wild;
    }
    strcpy(to, "'");
  }
  /* The query is done if this goes on with reading its rows. */
  int failed = m->loading ? 0 : mysql_query(m, sql);
  free(sql);
  return failed ? NULL : mysql_store_result(m);
}

static inline MYSQL_RES *mysql_list_dbs(MYSQL *m, const char *wild) {
  return zm_show(m, "SHOW DATABASES", wild);
}

static inline MYSQL_RES *mysql_list_tables(MYSQL *m, const char *wild) {
  return zm_show(m, "SHOW TABLES", wild);
}

static inline MYSQL_RES *mysql_list_processes(MYSQL *m) {
  return zm_show(m, "SHOW PROCESSLIST", NULL);
}

static inline bool mysql_commit(MYSQL *m) {
  return mysql_query(m, "COMMIT") != 0;
}

static inline bool mysql_rollback(MYSQL *m) {
  return mysql_query(m, "ROLLBACK") != 0;
}

static inline bool mysql_autocommit(MYSQL *m, bool on) {
  return mysql_query(m, on ? "SET autocommit=1" : "SET autocommit=0") != 0;
}

static inline int mysql_kill(MYSQL *m, unsigned long id) {
  char sql[40];
  snprintf(sql, sizeof sql, "KILL %lu", id);
  return mysql_query(m, sql);
}

static inline int mysql_shutdown(MYSQL *m, enum mysql_enum_shutdown_level level) {
  (void)level;
  return mysql_query(m, "SHUTDOWN");
}

/* Each kind of thing that the server can write out or read again has a statement. */
static inline int mysql_refresh(MYSQL *m, unsigned int options) {
  const struct {
    unsigned int option;
    const char *mysql, *mariadb;
  } all[] = {
      {REFRESH_GRANT, "FLUSH PRIVILEGES", NULL},
      {REFRESH_LOG, "FLUSH LOGS", NULL},
      {REFRESH_TABLES, "FLUSH TABLES", NULL},
      {REFRESH_STATUS, "FLUSH STATUS", NULL},
      {REFRESH_REPLICA, "RESET REPLICA", NULL},
      {REFRESH_SOURCE, "RESET BINARY LOGS AND GTIDS", "RESET MASTER"},
      {REFRESH_ERROR_LOG, "FLUSH ERROR LOGS", NULL},
      {REFRESH_ENGINE_LOG, "FLUSH ENGINE LOGS", NULL},
      {REFRESH_BINARY_LOG, "FLUSH BINARY LOGS", NULL},
      {REFRESH_RELAY_LOG, "FLUSH RELAY LOGS", NULL},
      {REFRESH_GENERAL_LOG, "FLUSH GENERAL LOGS", NULL},
      {REFRESH_SLOW_LOG, "FLUSH SLOW LOGS", NULL},
  };

  int failed = 0;
  for (size_t i = 0; i < sizeof all / sizeof *all && !failed; i++) {
    if (options & all[i].option & ~m->call.done) {
      failed =
          mysql_query(m, m->mariadb && all[i].mariadb ? all[i].mariadb : all[i].mysql);
      m->call.done |= failed ? 0 : all[i].option;
    }
  }
  if (failed && m->link.paused) {
    return failed;
  }
  options &= ~m->call.done;
  m->call.done = 0;
  return failed ? failed : options ? zm_fail(m, 2054) : 0;
}

static inline int mysql_set_character_set(MYSQL *m, const char *name) {
  const MY_CHARSET_INFO *before = m->charset;
  int failed = zm_choose_charset(m, name);
  if (failed) {
    return failed;
  }
  if (m->link.open) {
    char sql[80];
    snprintf(sql, sizeof sql, "SET NAMES %s", m->charset->csname);
    const MY_CHARSET_INFO *chosen = m->charset;
    m->charset = before;
    failed = mysql_query(m, sql);
    m->charset = failed ? before : chosen;
  }
  if (!failed) {
    m->charset_invalid = false;
  }
  return failed;
}

/* ---- commands of the protocol ---- */

static inline int mysql_select_db(MYSQL *m, const char *db) {
  zm_block(m);
  if (zm_tell(m, 2, db, strlen(db)) != NET_ASYNC_COMPLETE) {
    return 1;
  }
  return !zm_keep(&m->db, db) && zm_fail(m, 2008);
}

static inline int mysql_set_server_option(MYSQL *m, enum enum_mysql_set_option option) {
  unsigned char data[2];
  zm_store(data, (uint64_t)option, 2);
  zm_block(m);
  return zm_tell(m, 0x1b, data, 2) != NET_ASYNC_COMPLETE;
}

static inline int mysql_dump_debug_info(MYSQL *m) {
  zm_block(m);
  return zm_tell(m, 13, NULL, 0) != NET_ASYNC_COMPLETE;
}

static inline const char *mysql_stat(MYSQL *m) {
  zm_block(m);
  if (zm_ask(m, 9, NULL, 0) != NET_ASYNC_COMPLETE) {
    return m->error_text;
  }
  free(m->stat);
  m->stat = zm_copy(m->link.packet.at, zm_left(&m->link.packet));
  if (!m->stat) {
    zm_fail(m, 2008);
    return m->error_text;
  }
  return m->stat;
}
#endif
