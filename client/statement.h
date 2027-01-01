#ifndef ZIRAN_MYSQL_STATEMENT_H
#define ZIRAN_MYSQL_STATEMENT_H

/* Prepared statements. */
#include "connect.h"
#include "convert.h"

/* Where the rows of a statement are. */
enum { ZM_NO_ROWS, ZM_ON_WIRE, ZM_AT_CURSOR, ZM_STORED };

struct MYSQL_STMT {
  MYSQL *client;
  MYSQL_STMT *next;
  unsigned int error_code;
  char sqlstate[8], error_text[512];
  uint32_t id;
  bool prepared, executed, bound;
  /* Parameters, and values that only have a name. */
  unsigned int params;
  MYSQL_BIND *in;
  ZmAttributes *named;
  /* The parameters whose values the server has already. */
  bool *sent;
  ZmColumns *columns;
  MYSQL_BIND *out;
  /* Rows that the client has, and the content of the present one. */
  int source;
  ZsqlPool pool;
  ZmRow *rows, *last, *at;
  uint64_t total;
  const unsigned char *row;
  size_t row_size;
  uint64_t affected_rows, insert_id;
  unsigned int warnings, status;
  /* Attributes. */
  bool longest;
  unsigned long cursor, prefetch;
  unsigned int array_size, prebind;
  /* The arguments of a function that goes on later. */
  ZmCall call;
  size_t array_step;
};

/* ---- errors ---- */

static inline bool zm_stmt_fail(MYSQL_STMT *stmt, unsigned int code) {
  stmt->error_code = code;
  strcpy(stmt->sqlstate, "HY000");
  snprintf(stmt->error_text, sizeof stmt->error_text, "%s", zm_error_text(code));
  return true;
}

static inline void zm_stmt_clear(MYSQL_STMT *stmt) {
  stmt->error_code = 0;
  stmt->sqlstate[0] = stmt->error_text[0] = 0;
}

/* Give the error of the connection to the statement too. */
static inline ZmStatus zm_stmt_end(MYSQL_STMT *stmt, MYSQL *m, ZmStatus status) {
  if (status == NET_ASYNC_ERROR && stmt->client) {
    stmt->error_code = m->error_code;
    memcpy(stmt->sqlstate, m->sqlstate, sizeof stmt->sqlstate);
    memcpy(stmt->error_text, m->error_text, sizeof stmt->error_text);
  }
  return status;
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

/* ---- the statement itself ---- */

static inline MYSQL_STMT *mysql_stmt_init(MYSQL *m) {
  MYSQL_STMT *stmt = m ? calloc(1, sizeof *stmt) : NULL;
  if (!m) {
    return NULL;
  }
  if (!stmt) {
    zm_fail(m, 2008);
    return NULL;
  }
  stmt->client = m;
  stmt->prefetch = 1;
  stmt->next = m->statements;
  m->statements = stmt;
  return stmt;
}

static inline void zm_stmt_leave(MYSQL_STMT *stmt) {
  for (MYSQL_STMT **at = stmt->client ? &stmt->client->statements : NULL; at && *at;
       at = &(*at)->next) {
    if (*at == stmt) {
      *at = stmt->next;
      break;
    }
  }
  if (stmt->client && stmt->client->executed == stmt) {
    stmt->client->executed = NULL;
  }
  stmt->client = NULL;
}

static inline void zm_forget_rows(MYSQL_STMT *stmt) {
  zsql_pool_free(&stmt->pool);
  stmt->rows = stmt->last = stmt->at = NULL;
  stmt->row = NULL;
  stmt->total = 0;
}

static inline void zm_detach_statements(MYSQL *m, const char *function) {
  while (m->statements) {
    MYSQL_STMT *stmt = m->statements;
    m->statements = stmt->next;
    stmt->client = NULL;
    stmt->prepared = false;
    if (stmt->source != ZM_STORED) {
      stmt->source = ZM_NO_ROWS;
      stmt->row = NULL;
    }
    zm_stmt_fail(stmt, 2056);
    snprintf(stmt->error_text, sizeof stmt->error_text, zm_error_text(2056), function);
  }
}

/* Whether the statement still has a connection. */
static inline bool zm_stmt_is_lost(MYSQL_STMT *stmt) {
  if (stmt->client) {
    return false;
  }
  if (stmt->error_code != 2056) {
    zm_stmt_fail(stmt, 2013);
  }
  return true;
}

static inline bool mysql_stmt_attr_set(MYSQL_STMT *stmt, enum enum_stmt_attr_type attr,
                                       const void *value) {
  unsigned long cursor;
  switch (attr) {
  case STMT_ATTR_UPDATE_MAX_LENGTH:
    stmt->longest = value && *(const bool *)value;
    return false;
  case STMT_ATTR_CURSOR_TYPE:
    cursor = value ? *(const unsigned long *)value : 0;
    if (cursor > CURSOR_TYPE_READ_ONLY) {
      break;
    }
    stmt->cursor = cursor;
    return false;
  case STMT_ATTR_PREFETCH_ROWS:
    if (value) {
      stmt->prefetch = *(const unsigned long *)value;
    }
    return !value;
  case STMT_ATTR_PREBIND_PARAMS:
    stmt->prebind = value ? *(const unsigned int *)value : 0;
    return false;
  case STMT_ATTR_ARRAY_SIZE:
    stmt->array_size = value ? *(const unsigned int *)value : 0;
    return false;
  case STMT_ATTR_ROW_SIZE:
    stmt->array_step = value ? *(const size_t *)value : 0;
    return false;
  default:
    break;
  }
  return zm_stmt_fail(stmt, 2054);
}

static inline bool mysql_stmt_attr_get(MYSQL_STMT *stmt, enum enum_stmt_attr_type attr,
                                       void *value) {
  if (!value) {
    return true;
  }
  switch (attr) {
  case STMT_ATTR_UPDATE_MAX_LENGTH:
    *(bool *)value = stmt->longest;
    return false;
  case STMT_ATTR_CURSOR_TYPE:
    *(unsigned long *)value = stmt->cursor;
    return false;
  case STMT_ATTR_PREFETCH_ROWS:
    *(unsigned long *)value = stmt->prefetch;
    return false;
  case STMT_ATTR_PREBIND_PARAMS:
    *(unsigned int *)value = stmt->prebind;
    return false;
  case STMT_ATTR_ARRAY_SIZE:
    *(unsigned int *)value = stmt->array_size;
    return false;
  case STMT_ATTR_ROW_SIZE:
    *(size_t *)value = stmt->array_step;
    return false;
  case STMT_ATTR_STATE:
    *(enum mysql_stmt_state *)value =
        !stmt->prepared                    ? MYSQL_STMT_INITTED
        : stmt->source == ZM_STORED        ? MYSQL_STMT_USE_OR_STORE_CALLED
        : stmt->source != ZM_NO_ROWS       ? MYSQL_STMT_WAITING_USE_OR_STORE
        : stmt->executed && !stmt->columns ? MYSQL_STMT_EXECUTED
        : stmt->executed                   ? MYSQL_STMT_FETCH_DONE
                                           : MYSQL_STMT_PREPARED;
    return false;
  default:
    return true;
  }
}

static inline unsigned long mysql_stmt_param_count(MYSQL_STMT *stmt) {
  return stmt->params;
}

static inline unsigned int mysql_stmt_field_count(MYSQL_STMT *stmt) {
  return stmt->columns ? stmt->columns->count : 0;
}

static inline uint64_t mysql_stmt_affected_rows(MYSQL_STMT *stmt) {
  return stmt->affected_rows;
}

static inline uint64_t mysql_stmt_insert_id(MYSQL_STMT *stmt) {
  return stmt->insert_id;
}

static inline uint64_t mysql_stmt_num_rows(MYSQL_STMT *stmt) {
  return stmt->total;
}

static inline unsigned int mysql_stmt_warning_count(MYSQL_STMT *stmt) {
  return stmt->warnings;
}

/* Send a packet that the server does not answer. It can go out between the rows of
 * another result, whose packets have their own numbers. */
static inline ZmStatus zm_stmt_note(MYSQL *m) {
  ZmLink *l = &m->link;
  unsigned char sequence = l->sequence_before;
  ZmStatus status = zm_send(m);
  if (status == NET_ASYNC_COMPLETE) {
    l->sequence = sequence;
  }
  return status;
}

static inline ZsqlBuffer *zm_stmt_compose(MYSQL_STMT *stmt, int command) {
  ZmLink *l = &stmt->client->link;
  l->sequence_before = l->sequence;
  ZsqlBuffer *b = zm_command(stmt->client, command);
  zm_put_int(b, stmt->id, 4);
  return b;
}

/* ---- prepare ---- */

/* Forget everything that belongs to the text of the statement. */
static inline void zm_stmt_forget(MYSQL_STMT *stmt) {
  zm_forget_rows(stmt);
  zm_columns_free(&stmt->columns);
  zm_attributes_free(&stmt->named);
  free(stmt->in);
  free(stmt->sent);
  free(stmt->out);
  stmt->in = stmt->out = NULL;
  stmt->sent = NULL;
  stmt->params = 0;
  stmt->prepared = stmt->executed = stmt->bound = false;
  stmt->source = ZM_NO_ROWS;
}

/* Read the rest of the rows that the connection has for the statement. */
static inline ZmStatus zm_stmt_drain(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  ZmStatus status = NET_ASYNC_COMPLETE;
  if (stmt->source == ZM_ON_WIRE && m && m->reading == stmt) {
    status = zm_skip_rows(m);
    if (status == NET_ASYNC_NOT_READY) {
      return status;
    }
  }
  zm_forget_rows(stmt);
  if (stmt->source != ZM_AT_CURSOR) {
    stmt->source = ZM_NO_ROWS;
  }
  return status;
}

/* Take the columns that the connection read. The ones of the statement stay where they
 * are if they have the same number, because the program can look at them. */
static inline bool zm_stmt_columns(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  unsigned int count = (unsigned int)m->columns;
  if (!m->metadata && stmt->columns && stmt->columns->count == count) {
    zm_forget_fields(m);
    return true;
  }
  if (stmt->columns && stmt->columns->count == count && stmt->columns->fields &&
      m->fields) {
    for (unsigned int i = 0; i < count; i++) {
      MYSQL_FIELD *to = &stmt->columns->fields[i];
      const MYSQL_FIELD *from = &m->fields[i];
      to->type = from->type;
      to->length = from->length;
      to->flags = from->flags;
      to->decimals = from->decimals;
      to->charsetnr = from->charsetnr;
    }
    zm_forget_fields(m);
    return true;
  }
  zm_columns_free(&stmt->columns);
  if (count) {
    stmt->columns = zm_take_columns(m);
    free(stmt->out);
    stmt->out = NULL;
  }
  return !count || stmt->columns;
}

static inline ZmStatus zm_prepare_statement(MYSQL_STMT *stmt, const char *sql,
                                            unsigned long size) {
  MYSQL *m = stmt->client;
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_stmt);
  zm_stmt_clear(stmt);
  ZM_STEP(l->at_stmt, zm_stmt_drain(stmt));
  if (stmt->prepared) {
    zm_stmt_compose(stmt, 0x19);
    ZM_STEP(l->at_stmt, zm_stmt_note(m));
  }
  {
    MYSQL_BIND *before = stmt->prebind ? stmt->in : NULL;
    stmt->in = before ? NULL : stmt->in;
    zm_stmt_forget(stmt);
    stmt->in = before;
  }
  ZM_STEP(l->at_stmt, zm_ask(m, 0x16, sql, (size_t)size));
  {
    ZmReader *r = &l->packet;
    bool good = zm_int(r, 1) == 0;
    stmt->id = (uint32_t)zm_int(r, 4);
    m->field_count = (unsigned int)zm_int(r, 2);
    stmt->params = (unsigned int)zm_int(r, 2);
    zm_int(r, 1);
    m->warning_count = (unsigned int)zm_int(r, 2);
    m->metadata = true;
    if ((m->client_flag & CLIENT_OPTIONAL_RESULTSET_METADATA) && zm_left(r)) {
      m->metadata = zm_int(r, 1) != RESULTSET_METADATA_NONE;
    }
    if (!good || r->bad) {
      ZM_LEAVE(l->at_stmt, zm_lost(m, 2027));
    }
  }
  if (stmt->params) {
    ZM_STEP(l->at_stmt, zm_read_fields(m, stmt->params));
    zm_forget_fields(m);
  }
  if (m->field_count) {
    ZM_STEP(l->at_stmt, zm_read_fields(m, m->field_count));
    if (!zm_stmt_columns(stmt)) {
      ZM_LEAVE(l->at_stmt, zm_refuse(m, 2008));
    }
  }
  m->field_count = 0;
  stmt->sent = calloc(stmt->params + 1u, sizeof *stmt->sent);
  if (!stmt->sent) {
    ZM_LEAVE(l->at_stmt, zm_refuse(m, 2008));
  }
  if (stmt->in && stmt->prebind != stmt->params) {
    free(stmt->in);
    stmt->in = NULL;
  }
  stmt->warnings = m->warning_count;
  stmt->affected_rows = (uint64_t)-1;
  stmt->prepared = true;
  ZM_END(l->at_stmt);
}

static inline int mysql_stmt_prepare(MYSQL_STMT *stmt, const char *sql,
                                     unsigned long size) {
  MYSQL *m = stmt->client;
  if (zm_stmt_is_lost(stmt)) {
    return 1;
  }
  zm_block(m);
  /* MariaDB programs give -1 for a text that ends with a zero byte. */
  size = size == (unsigned long)-1 ? (unsigned long)strlen(sql) : size;
  return zm_stmt_end(stmt, m, zm_prepare_statement(stmt, sql, size)) !=
         NET_ASYNC_COMPLETE;
}

/* ---- parameters ---- */

static inline bool mysql_stmt_bind_named_param(MYSQL_STMT *stmt, MYSQL_BIND *binds,
                                               unsigned int count, const char **names) {
  unsigned int params = stmt->prepared ? stmt->params : stmt->prebind;
  if (!stmt->prepared && !stmt->prebind) {
    return zm_stmt_fail(stmt, 2030);
  }
  if (count < params) {
    return zm_stmt_fail(stmt, 2034);
  }
  for (unsigned int i = 0; i < count; i++) {
    if (!zm_is_parameter(binds[i].buffer_type)) {
      zm_stmt_fail(stmt, 2036);
      snprintf(stmt->error_text, sizeof stmt->error_text, zm_error_text(2036),
               binds[i].buffer_type, i + 1);
      return true;
    }
  }
  zm_attributes_free(&stmt->named);
  free(stmt->in);
  stmt->in = malloc((params + 1u) * sizeof *stmt->in);
  if (count > params) {
    stmt->named = zm_attributes_new(count - params, binds + params,
                                    names ? (const char *const *)names + params : NULL);
  }
  if (!stmt->in || (count > params && !stmt->named)) {
    free(stmt->in);
    stmt->in = NULL;
    return zm_stmt_fail(stmt, 2008);
  }
  memcpy(stmt->in, binds, params * sizeof *stmt->in);
  if (stmt->sent) {
    memset(stmt->sent, 0, params);
  }
  return false;
}

static inline bool mysql_stmt_bind_param(MYSQL_STMT *stmt, MYSQL_BIND *binds) {
  return mysql_stmt_bind_named_param(
      stmt, binds, stmt->prepared ? stmt->params : stmt->prebind, NULL);
}

static inline ZmStatus zm_send_long(MYSQL_STMT *stmt, unsigned int param,
                                    const char *data, unsigned long size) {
  MYSQL *m = stmt->client;
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_stmt);
  if (!stmt->sent[param] || size) {
    ZsqlBuffer *b = zm_stmt_compose(stmt, 0x18);
    zm_put_int(b, param, 2);
    zsql_put(b, data, (size_t)size);
    ZM_STEP(l->at_stmt, zm_stmt_note(m));
    stmt->sent[param] = true;
  }
  ZM_END(l->at_stmt);
}

/* Whether the program can send a long value for the parameter now. */
static inline bool zm_can_send_long(MYSQL_STMT *stmt, unsigned int param) {
  if (zm_stmt_is_lost(stmt)) {
    return false;
  }
  zm_stmt_clear(stmt);
  if (!stmt->prepared || !stmt->client->link.open) {
    return !zm_stmt_fail(stmt, stmt->prepared ? 2006 : 2030);
  }
  if (param >= stmt->params) {
    return !zm_stmt_fail(stmt, 2034);
  }
  if (stmt->in && !zm_is_text(stmt->in[param].buffer_type)) {
    zm_stmt_fail(stmt, 2035);
    snprintf(stmt->error_text, sizeof stmt->error_text, zm_error_text(2035), param + 1);
    return false;
  }
  return true;
}

static inline bool mysql_stmt_send_long_data(MYSQL_STMT *stmt, unsigned int param,
                                             const char *data, unsigned long size) {
  MYSQL *m = stmt->client;
  if (!zm_can_send_long(stmt, param)) {
    return true;
  }
  zm_block(m);
  return zm_stmt_end(stmt, m, zm_send_long(stmt, param, data, size)) !=
         NET_ASYNC_COMPLETE;
}

/* ---- execute ---- */

static inline void zm_put_execute(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  bool names = (m->client_flag & CLIENT_QUERY_ATTRIBUTES) != 0;
  const ZmAttributes *a = names ? stmt->named : NULL;
  unsigned int all = stmt->params + (a ? a->count : 0);
  ZsqlBuffer *b = zm_stmt_compose(stmt, 0x17);
  zm_put_int(b, stmt->cursor | (names ? PARAMETER_COUNT_AVAILABLE : 0), 1);
  zm_put_int(b, 1, 4);
  if (names) {
    zm_put_length(b, all);
  }
  if (all) {
    zm_put_parameters(b, stmt->in, stmt->sent, stmt->params, a, names);
  }
}

/* ---- many rows at once, for MariaDB ---- */

/* The value of a parameter in one row of an array. */
static inline int zm_array_value(const MYSQL_STMT *stmt, const MYSQL_BIND *in,
                                 unsigned int row, const void **data,
                                 unsigned long *size) {
  size_t step = stmt->array_step;
  int fixed = zm_fixed_size(in->buffer_type);
  bool moment = in->buffer_type == MYSQL_TYPE_TIME || zm_is_moment(in->buffer_type);
  const char *base = in->buffer;
  int indicator = STMT_INDICATOR_NONE;
  if (in->u.indicator) {
    indicator = (signed char)in->u.indicator[step ? row * step : row];
  }
  if (in->buffer_type == MYSQL_TYPE_NULL ||
      (in->is_null && *(const bool *)((const char *)in->is_null + row * step))) {
    indicator = STMT_INDICATOR_NULL;
  }
  if (indicator > 0) {
    return indicator;
  }
  if (step) {
    base += row * step;
  } else if (fixed || moment) {
    base += row * (fixed ? (size_t)fixed : sizeof(MYSQL_TIME));
  } else {
    base = ((const char *const *)in->buffer)[row];
  }
  *data = base;
  if (!base) {
    return STMT_INDICATOR_NULL;
  }
  if (fixed || moment) {
    return STMT_INDICATOR_NONE;
  }
  if (indicator == STMT_INDICATOR_NTS || !in->length) {
    *size = (unsigned long)strlen(base);
  } else {
    *size = step ? *(const unsigned long *)(const void *)((const char *)in->length +
                                                          row * step)
                 : in->length[row];
    *size = *size == (unsigned long)-1 ? (unsigned long)strlen(base) : *size;
  }
  return STMT_INDICATOR_NONE;
}

static inline void zm_put_bulk(MYSQL_STMT *stmt) {
  ZsqlBuffer *b = zm_stmt_compose(stmt, 0xfa);
  zm_put_int(b, 128, 2);
  for (unsigned int i = 0; i < stmt->params; i++) {
    zm_put_type(b, &stmt->in[i]);
  }
  for (unsigned int row = 0; row < stmt->array_size && !b->failed; row++) {
    for (unsigned int i = 0; i < stmt->params; i++) {
      const void *data = NULL;
      unsigned long size = 0;
      int indicator = zm_array_value(stmt, &stmt->in[i], row, &data, &size);
      zm_put_int(b, (uint64_t)indicator, 1);
      if (!indicator) {
        zm_put_value(b, stmt->in[i].buffer_type, data, size);
      }
    }
  }
}

/* Take what the connection read about the result of the statement. */
static inline ZmStatus zm_stmt_result(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  ZmLink *l = &m->link;
  bool rows;
  ZM_BEGIN(l->at_cursor);
  m->executed = stmt;
  stmt->affected_rows = m->affected_rows;
  stmt->insert_id = m->insert_id;
  stmt->executed = true;
  stmt->source = ZM_NO_ROWS;
  if (!m->field_count) {
    zm_columns_free(&stmt->columns);
    stmt->warnings = m->warning_count;
    stmt->status = m->server_status;
    ZM_LEAVE(l->at_cursor, NET_ASYNC_COMPLETE);
  }
  if (!zm_stmt_columns(stmt)) {
    ZM_LEAVE(l->at_cursor, zm_lost(m, 2008));
  }
  l->state = ZM_ROWS;
  m->field_count = 0;
  m->reading = stmt;
  stmt->source = ZM_ON_WIRE;
  if (stmt->cursor) {
    /* Without a cursor, the rows begin here. */
    if (m->client_flag & CLIENT_DEPRECATE_EOF) {
      ZM_STEP(l->at_cursor, zm_next_packet(m, &rows));
      if (rows) {
        l->again = true;
        ZM_LEAVE(l->at_cursor, NET_ASYNC_COMPLETE);
      }
    }
    if (m->server_status & SERVER_STATUS_CURSOR_EXISTS) {
      stmt->source = ZM_AT_CURSOR;
      zm_end_rows(m);
    }
    stmt->status = m->server_status;
  }
  ZM_END(l->at_cursor);
}

static inline ZmStatus zm_execute(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_stmt);
  zm_stmt_clear(stmt);
  ZM_STEP(l->at_stmt, zm_stmt_drain(stmt));
  ZM_STEP(l->at_stmt, zm_start(m));
  if (!stmt->client) {
    /* The connection is a new one, which does not know the statement. */
    ZM_LEAVE(l->at_stmt, NET_ASYNC_ERROR);
  }
  if (stmt->array_size) {
    if (!(m->extended_capabilities & ZM_MARIADB_BULK) || !stmt->params) {
      ZM_LEAVE(l->at_stmt, zm_refuse(m, 2054));
    }
    zm_put_bulk(stmt);
  } else {
    zm_put_execute(stmt);
  }
  ZM_STEP(l->at_stmt, zm_send(m));
  memset(stmt->sent, 0, stmt->params);
  ZM_STEP(l->at_stmt, zm_read_answer(m));
  ZM_STEP(l->at_stmt, zm_stmt_result(stmt));
  ZM_END(l->at_stmt);
}

/* Whether the statement can be executed. */
static inline bool zm_can_execute(MYSQL_STMT *stmt) {
  if (zm_stmt_is_lost(stmt)) {
    return false;
  }
  if (!stmt->prepared || (stmt->params && !stmt->in)) {
    return !zm_stmt_fail(stmt, stmt->prepared ? 2031 : 2030);
  }
  return true;
}

static inline int mysql_stmt_execute(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  if (!zm_can_execute(stmt)) {
    return 1;
  }
  zm_block(m);
  return zm_stmt_end(stmt, m, zm_execute(stmt)) != NET_ASYNC_COMPLETE;
}

/* ---- rows ---- */

static inline MYSQL_RES *mysql_stmt_result_metadata(MYSQL_STMT *stmt) {
  if (!stmt->columns) {
    return NULL;
  }
  MYSQL_RES *res = calloc(1, sizeof *res);
  if (!res) {
    zm_stmt_fail(stmt, 2008);
    return NULL;
  }
  res->shared = stmt->columns;
  res->shared->uses++;
  res->fields = stmt->columns->fields;
  res->count = stmt->columns->count;
  res->ended = true;
  return res;
}

/* No server tells anything useful about its parameters. */
static inline MYSQL_RES *mysql_stmt_param_metadata(MYSQL_STMT *stmt) {
  (void)stmt;
  return NULL;
}

/* Whether a value can go to a buffer of this type. */
static inline bool zm_can_give(int type) {
  return zm_can_send(type) && type != MYSQL_TYPE_ENUM && type != MYSQL_TYPE_SET &&
         type != MYSQL_TYPE_GEOMETRY;
}

/* Let missing pointers lead to the members for them. */
static inline void zm_complete_bind(MYSQL_BIND *b) {
  b->length = b->length ? b->length : &b->length_value;
  b->is_null = b->is_null ? b->is_null : &b->is_null_value;
  b->error = b->error ? b->error : &b->error_value;
}

static inline bool mysql_stmt_bind_result(MYSQL_STMT *stmt, MYSQL_BIND *binds) {
  unsigned int count = mysql_stmt_field_count(stmt);
  if (!count) {
    return zm_stmt_fail(stmt, stmt->prepared ? 2053 : 2030);
  }
  for (unsigned int i = 0; i < count; i++) {
    if (!zm_can_give(binds[i].buffer_type)) {
      zm_stmt_fail(stmt, 2036);
      snprintf(stmt->error_text, sizeof stmt->error_text, zm_error_text(2036),
               binds[i].buffer_type, i + 1);
      return true;
    }
  }
  MYSQL_BIND *out = malloc(count * sizeof *out);
  if (!out) {
    return zm_stmt_fail(stmt, 2008);
  }
  memcpy(out, binds, count * sizeof *out);
  for (unsigned int i = 0; i < count; i++) {
    zm_complete_bind(&out[i]);
  }
  free(stmt->out);
  stmt->out = out;
  return false;
}

/* Keep a packet with a row. */
static inline bool zm_keep_row(MYSQL_STMT *stmt) {
  const ZmReader *r = &stmt->client->link.packet;
  size_t size = zm_left(r);
  ZmRow *row = zsql_pool_take(&stmt->pool, sizeof *row + sizeof(char *) +
                                               sizeof(unsigned long) + size);
  if (!row) {
    return false;
  }
  row->next = NULL;
  row->lengths = (unsigned long *)(void *)(row->values + 1);
  row->values[0] = (char *)(row->lengths + 1);
  row->lengths[0] = (unsigned long)size;
  memcpy(row->values[0], r->at, size);
  if (stmt->last) {
    stmt->last->next = row;
  } else {
    stmt->rows = stmt->at = row;
  }
  stmt->last = row;
  return true;
}

/* Read all rows that the server sends now. */
static inline ZmStatus zm_keep_rows(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  bool row = true;
  while (row) {
    ZmStatus status = zm_next_packet(m, &row);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
    if (row && !zm_keep_row(stmt)) {
      zm_lost(m, 2008);
      zm_end_rows(m);
      return NET_ASYNC_ERROR;
    }
    stmt->total += row;
  }
  stmt->warnings = m->warning_count;
  stmt->status = m->server_status;
  return NET_ASYNC_COMPLETE;
}

/* Ask for more rows of the cursor. */
static inline ZmStatus zm_fetch_more(MYSQL_STMT *stmt, unsigned long count) {
  MYSQL *m = stmt->client;
  ZmLink *l = &m->link;
  unsigned char data[8];
  ZM_BEGIN(l->at_cursor);
  zm_store(data, stmt->id, 4);
  zm_store(data + 4, count > UINT32_MAX ? UINT32_MAX : count ? count : 1, 4);
  ZM_STEP(l->at_cursor, zm_start(m));
  if (!stmt->client) {
    ZM_LEAVE(l->at_cursor, NET_ASYNC_ERROR);
  }
  zsql_put(zm_command(m, 0x1c), data, sizeof data);
  ZM_STEP(l->at_cursor, zm_send(m));
  l->state = ZM_ROWS;
  m->reading = stmt;
  ZM_STEP(l->at_cursor, zm_keep_rows(stmt));
  ZM_END(l->at_cursor);
}

/* Go to the next row. Without one, the present row is NULL afterwards. */
static inline ZmStatus zm_stmt_next(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  bool row;
  ZmStatus status;
  stmt->row = NULL;
  switch (stmt->source) {
  case ZM_ON_WIRE:
    if (!m || m->reading != stmt) {
      return NET_ASYNC_COMPLETE;
    }
    status = zm_next_packet(m, &row);
    if (status != NET_ASYNC_COMPLETE || !row) {
      stmt->warnings = m->warning_count;
      stmt->status = m->server_status;
      return status;
    }
    stmt->row = m->link.packet.at;
    stmt->row_size = zm_left(&m->link.packet);
    stmt->total++;
    return NET_ASYNC_COMPLETE;
  case ZM_AT_CURSOR:
    if (m->link.at_cursor ||
        (!stmt->at && !(stmt->status & SERVER_STATUS_LAST_ROW_SENT))) {
      if (!m->link.at_cursor) {
        zm_forget_rows(stmt);
      }
      status = zm_fetch_more(stmt, stmt->prefetch);
      if (status != NET_ASYNC_COMPLETE) {
        return status;
      }
    }
    break;
  default:
    break;
  }
  if (stmt->at) {
    stmt->row = (const unsigned char *)stmt->at->values[0];
    stmt->row_size = stmt->at->lengths[0];
    stmt->at = stmt->at->next;
  }
  return NET_ASYNC_COMPLETE;
}

typedef struct {
  ZmReader values;
  const unsigned char *nulls;
} ZmBinaryRow;

static inline bool zm_open_row(const unsigned char *row, size_t size,
                               unsigned int count, ZmBinaryRow *to) {
  to->values = zm_reader(row, size);
  bool good = zm_int(&to->values, 1) == 0;
  to->nulls = zm_take(&to->values, (count + 9) / 8);
  return good && to->nulls;
}

/* Read the value of the next column, which must be the one with this INDEX. */
static inline bool zm_next_value(ZmBinaryRow *row, const MYSQL_FIELD *f,
                                 unsigned int index, ZmValue *v) {
  if (row->nulls[(index + 2) / 8] >> (index + 2) % 8 & 1) {
    memset(v, 0, sizeof *v);
    return true;
  }
  return zm_read_value(&row->values, f, v);
}

/* Store a value where the program wants it. Returns whether something was lost. */
static inline bool zm_give(const ZmValue *v, const MYSQL_FIELD *f, MYSQL_BIND *b,
                           unsigned long offset) {
  *b->is_null = v->kind == ZM_NOTHING;
  *b->error = v->kind != ZM_NOTHING && !zm_convert(v, f, b, offset);
  return *b->error;
}

/* Store a number that the program keeps in the type of the column. Returns false if
 * there is none, or if it needs more care. */
static inline bool zm_give_same(ZmBinaryRow *row, const MYSQL_FIELD *f,
                                unsigned int index, MYSQL_BIND *b) {
  int size = f->type == b->buffer_type ? zm_fixed_size(f->type) : 0;
  if (!size || zm_left(&row->values) < (size_t)size ||
      !(f->flags & UNSIGNED_FLAG) != !b->is_unsigned ||
      row->nulls[(index + 2) / 8] >> (index + 2) % 8 & 1) {
    return false;
  }
  zm_set_bits(b->buffer, zm_load(row->values.at, size), size);
  row->values.at += size;
  *b->length = (unsigned long)size;
  *b->is_null = *b->error = false;
  return true;
}

static inline ZmStatus zm_bad_row(MYSQL_STMT *stmt) {
  stmt->row = NULL;
  zm_stmt_fail(stmt, 2027);
  if (stmt->client) {
    zm_lost(stmt->client, 2027);
    zm_end_rows(stmt->client);
  }
  return NET_ASYNC_ERROR;
}

/* Fetch a row. RESULT is what mysql_stmt_fetch returns. */
static inline ZmStatus zm_fetch(MYSQL_STMT *stmt, int *result) {
  ZmStatus status = zm_stmt_next(stmt);
  const ZmColumns *c = stmt->columns;
  ZmBinaryRow row;
  *result = 1;
  if (status != NET_ASYNC_COMPLETE) {
    return status;
  }
  if (!stmt->row) {
    *result = MYSQL_NO_DATA;
    return NET_ASYNC_COMPLETE;
  }
  bool cut = false;
  if (stmt->out && c && c->fields) {
    bool good = zm_open_row(stmt->row, stmt->row_size, c->count, &row);
    for (unsigned int i = 0; good && i < c->count; i++) {
      ZmValue v;
      if (zm_give_same(&row, &c->fields[i], i, &stmt->out[i])) {
        continue;
      }
      good = zm_next_value(&row, &c->fields[i], i, &v);
      cut = (good && zm_give(&v, &c->fields[i], &stmt->out[i], 0)) || cut;
    }
    if (!good) {
      return zm_bad_row(stmt);
    }
  }
  bool told =
      !stmt->client || stmt->client->settings[MYSQL_REPORT_DATA_TRUNCATION].flag;
  *result = cut && told ? MYSQL_DATA_TRUNCATED : 0;
  return NET_ASYNC_COMPLETE;
}

/* Whether the statement has a result to read. */
static inline bool zm_can_fetch(MYSQL_STMT *stmt) {
  if (stmt->source == ZM_STORED) {
    return true;
  }
  if (zm_stmt_is_lost(stmt)) {
    return false;
  }
  if (stmt->source == ZM_NO_ROWS) {
    return !zm_stmt_fail(stmt, 2053);
  }
  return true;
}

static inline int mysql_stmt_fetch(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  int result;
  if (!zm_can_fetch(stmt)) {
    return 1;
  }
  if (m) {
    zm_block(m);
  }
  zm_stmt_end(stmt, m, zm_fetch(stmt, &result));
  return result;
}

static inline int mysql_stmt_fetch_column(MYSQL_STMT *stmt, MYSQL_BIND *bind,
                                          unsigned int column, unsigned long offset) {
  const ZmColumns *c = stmt->columns;
  ZmBinaryRow row;
  ZmValue v;
  if (!stmt->row || !c || !c->fields) {
    return zm_stmt_fail(stmt, 2051);
  }
  if (column >= c->count) {
    return zm_stmt_fail(stmt, 2034);
  }
  bool good = zm_open_row(stmt->row, stmt->row_size, c->count, &row);
  for (unsigned int i = 0; good && i <= column; i++) {
    good = zm_next_value(&row, &c->fields[i], i, &v);
  }
  if (!good) {
    zm_bad_row(stmt);
    return 1;
  }
  MYSQL_BIND b = *bind;
  zm_complete_bind(&b);
  zm_give(&v, &c->fields[column], &b, offset);
  bind->length_value = b.length_value;
  bind->is_null_value = b.is_null_value;
  bind->error_value = b.error_value;
  return 0;
}

/* Remember how long the texts of each column are. */
static inline bool zm_measure(MYSQL_STMT *stmt) {
  ZmColumns *c = stmt->columns;
  for (ZmRow *r = stmt->rows; r && c->fields; r = r->next) {
    ZmBinaryRow row;
    bool good =
        zm_open_row((const unsigned char *)r->values[0], r->lengths[0], c->count, &row);
    for (unsigned int i = 0; good && i < c->count; i++) {
      ZmValue v;
      good = zm_next_value(&row, &c->fields[i], i, &v);
      unsigned long size = good && v.kind ? zm_text_size(&v, &c->fields[i]) : 0;
      if (size > c->fields[i].max_length) {
        c->fields[i].max_length = size;
      }
    }
    if (!good) {
      return false;
    }
  }
  return true;
}

static inline ZmStatus zm_stmt_store(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  ZmStatus status;
  if (stmt->source == ZM_STORED) {
    return NET_ASYNC_COMPLETE;
  }
  if (stmt->source == ZM_ON_WIRE) {
    if (m->reading != stmt) {
      return zm_refuse(m, 2014);
    }
    status = zm_keep_rows(stmt);
  } else {
    if (!m->link.at_cursor) {
      zm_forget_rows(stmt);
    }
    status = zm_fetch_more(stmt, UINT32_MAX);
  }
  if (status == NET_ASYNC_NOT_READY) {
    return status;
  }
  if (status == NET_ASYNC_COMPLETE && stmt->longest && !zm_measure(stmt)) {
    status = zm_bad_row(stmt);
  }
  if (status != NET_ASYNC_COMPLETE) {
    zm_forget_rows(stmt);
    stmt->source = ZM_NO_ROWS;
    return status;
  }
  stmt->source = ZM_STORED;
  stmt->affected_rows = stmt->total;
  return NET_ASYNC_COMPLETE;
}

/* Whether mysql_stmt_store_result has something to do. */
static inline bool zm_can_store(MYSQL_STMT *stmt) {
  if (stmt->source == ZM_STORED) {
    return true;
  }
  if (zm_stmt_is_lost(stmt)) {
    return false;
  }
  return stmt->source != ZM_NO_ROWS || !zm_stmt_fail(stmt, 2014);
}

static inline int mysql_stmt_store_result(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  if (!stmt->columns && stmt->executed) {
    return 0;
  }
  if (!zm_can_store(stmt)) {
    return 1;
  }
  if (m) {
    zm_block(m);
  }
  return zm_stmt_end(stmt, m, zm_stmt_store(stmt)) != NET_ASYNC_COMPLETE;
}

static inline MYSQL_ROW_OFFSET mysql_stmt_row_tell(MYSQL_STMT *stmt) {
  return stmt->at;
}

static inline MYSQL_ROW_OFFSET mysql_stmt_row_seek(MYSQL_STMT *stmt,
                                                   MYSQL_ROW_OFFSET to) {
  MYSQL_ROW_OFFSET before = stmt->at;
  stmt->at = to;
  return before;
}

static inline void mysql_stmt_data_seek(MYSQL_STMT *stmt, uint64_t index) {
  ZmRow *to = stmt->rows;
  while (to && index--) {
    to = to->next;
  }
  stmt->at = to;
}

/* ---- the end of a result ---- */

/* Bring the statement back to where it was after its preparation. */
static inline ZmStatus zm_stmt_back(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  ZmLink *l = &m->link;
  unsigned char data[4];
  ZM_BEGIN(l->at_stmt);
  ZM_STEP(l->at_stmt, zm_stmt_drain(stmt));
  zm_store(data, stmt->id, 4);
  stmt->source = ZM_NO_ROWS;
  memset(stmt->sent, 0, stmt->params);
  ZM_STEP(l->at_stmt, zm_tell(m, 0x1a, data, sizeof data));
  ZM_END(l->at_stmt);
}

static inline bool mysql_stmt_reset(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  if (!m) {
    return zm_stmt_fail(stmt, 2013);
  }
  if (!stmt->prepared) {
    return false;
  }
  zm_stmt_clear(stmt);
  zm_block(m);
  return zm_stmt_end(stmt, m, zm_stmt_back(stmt)) != NET_ASYNC_COMPLETE;
}

static inline ZmStatus zm_stmt_free(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  ZmStatus status = NET_ASYNC_COMPLETE;
  if (m && stmt->source == ZM_AT_CURSOR) {
    status = zm_stmt_back(stmt);
  } else {
    status = zm_stmt_drain(stmt);
  }
  if (status != NET_ASYNC_NOT_READY) {
    zm_forget_rows(stmt);
    stmt->source = ZM_NO_ROWS;
  }
  return status;
}

static inline bool mysql_stmt_free_result(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  if (m) {
    zm_block(m);
  }
  return zm_stmt_end(stmt, m, zm_stmt_free(stmt)) != NET_ASYNC_COMPLETE;
}

static inline bool mysql_stmt_more_results(MYSQL_STMT *stmt) {
  return stmt->client && mysql_more_results(stmt->client);
}

static inline ZmStatus zm_stmt_next_result(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  ZmLink *l = &m->link;
  ZmStatus status;
  ZM_BEGIN(l->at_stmt);
  zm_stmt_clear(stmt);
  ZM_STEP(l->at_stmt, zm_stmt_drain(stmt));
  ZM_PLACE(l->at_stmt);
  status = zm_next_result(m);
  if (status != NET_ASYNC_COMPLETE) {
    if (status != NET_ASYNC_NOT_READY) {
      l->at_stmt = 0;
      stmt->source = ZM_NO_ROWS;
    }
    return status;
  }
  ZM_STEP(l->at_stmt, zm_stmt_result(stmt));
  ZM_END(l->at_stmt);
}

static inline int mysql_stmt_next_result(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  if (zm_stmt_is_lost(stmt)) {
    return 1;
  }
  zm_block(m);
  ZmStatus status = zm_stmt_end(stmt, m, zm_stmt_next_result(stmt));
  return status == NET_ASYNC_COMPLETE                   ? 0
         : status == NET_ASYNC_COMPLETE_NO_MORE_RESULTS ? -1
                                                        : 1;
}

/* Tell the server to forget the statement. */
static inline ZmStatus zm_stmt_say_close(MYSQL_STMT *stmt) {
  MYSQL *m = stmt->client;
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_stmt);
  ZM_PLACE(l->at_stmt);
  if (m->executed == stmt && l->open) {
    /* An error in a result that nobody reads does not matter. */
    if (zm_skip_results(m) == NET_ASYNC_NOT_READY) {
      return NET_ASYNC_NOT_READY;
    }
    if (!l->open) {
      ZM_LEAVE(l->at_stmt, NET_ASYNC_ERROR);
    }
    zm_clear(m);
  }
  ZM_STEP(l->at_stmt, zm_stmt_drain(stmt));
  if (stmt->prepared && l->open) {
    zm_stmt_compose(stmt, 0x19);
    ZM_STEP(l->at_stmt, zm_stmt_note(m));
  }
  ZM_END(l->at_stmt);
}

static inline bool mysql_stmt_close(MYSQL_STMT *stmt) {
  if (!stmt) {
    return true;
  }
  bool failed = false;
  if (stmt->client) {
    if (!stmt->client->link.at_stmt) {
      zm_clear(stmt->client);
    }
    zm_block(stmt->client);
    ZmStatus status = zm_stmt_say_close(stmt);
    if (status == NET_ASYNC_NOT_READY) {
      return true;
    }
    failed = status == NET_ASYNC_ERROR;
    zm_stmt_leave(stmt);
  }
  zm_stmt_forget(stmt);
  free(stmt);
  return failed;
}
#endif
