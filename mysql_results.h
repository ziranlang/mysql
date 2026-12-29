#ifndef ZIRAN_MYSQL_RESULTS_H
#define ZIRAN_MYSQL_RESULTS_H

#include <limits.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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

typedef struct MYSQL_ROWS {
  struct MYSQL_ROWS *next;
  MYSQL_ROW data;
  unsigned long length;
} MYSQL_ROWS;

typedef MYSQL_ROWS *MYSQL_ROW_OFFSET;

typedef struct MYSQL_DATA {
  MYSQL_ROWS *data;
  struct MEM_ROOT *alloc;
  uint64_t rows;
  unsigned int fields;
} MYSQL_DATA;

enum net_async_status {
  NET_ASYNC_COMPLETE,
  NET_ASYNC_NOT_READY,
  NET_ASYNC_ERROR,
  NET_ASYNC_COMPLETE_NO_MORE_RESULTS
};

/* Caller-assembled views leave owned false and tail NULL. */
typedef struct MYSQL_RES {
  uint64_t row_count;
  MYSQL_FIELD *fields;
  MYSQL_DATA *data;
  MYSQL_ROWS *data_cursor;
  unsigned long *lengths;
  MYSQL_ROW current_row;
  unsigned int field_count, current_field;
  bool eof;
  enum enum_resultset_metadata metadata;
  bool owned;
  MYSQL_ROWS *tail;
  /* What the provider set: the memory of its results, and functions for rows that are
   * still on their way from the server. */
  void *block;
  enum net_async_status (*fetch)(struct MYSQL_RES *, bool nonblocking);
  enum net_async_status (*release)(struct MYSQL_RES *, bool nonblocking);
  struct st_mysql *handle;
  struct MYSQL_STMT *statement;
  struct MYSQL_RES *sibling;
} MYSQL_RES;

static inline uint64_t mysql_num_rows(MYSQL_RES *res) {
  return res->row_count;
}

static inline unsigned int mysql_num_fields(MYSQL_RES *res) {
  return res->field_count;
}

static inline bool mysql_eof(MYSQL_RES *res) {
  return res->eof;
}

static inline enum enum_resultset_metadata mysql_result_metadata(MYSQL_RES *res) {
  return res->metadata;
}

static inline MYSQL_FIELD *mysql_fetch_fields(MYSQL_RES *res) {
  return res->fields;
}

static inline MYSQL_FIELD *mysql_fetch_field_direct(MYSQL_RES *res,
                                                    unsigned int index) {
  if (!res->fields || index >= res->field_count) {
    return NULL;
  }
  return &res->fields[index];
}

static inline MYSQL_FIELD *mysql_fetch_field(MYSQL_RES *res) {
  MYSQL_FIELD *field = mysql_fetch_field_direct(res, res->current_field);
  if (field) {
    ++res->current_field;
  }
  return field;
}

static inline MYSQL_FIELD_OFFSET mysql_field_tell(MYSQL_RES *res) {
  return res->current_field;
}

static inline MYSQL_FIELD_OFFSET mysql_field_seek(MYSQL_RES *res,
                                                  MYSQL_FIELD_OFFSET pos) {
  MYSQL_FIELD_OFFSET previous = res->current_field;
  res->current_field = pos;
  return previous;
}

static inline MYSQL_ROW_OFFSET mysql_row_tell(MYSQL_RES *res) {
  return res->data_cursor;
}

static inline MYSQL_ROW_OFFSET mysql_row_seek(MYSQL_RES *res, MYSQL_ROW_OFFSET pos) {
  MYSQL_ROW_OFFSET previous = res->data_cursor;
  res->data_cursor = pos;
  res->current_row = NULL;
  return previous;
}

static inline void mysql_data_seek(MYSQL_RES *res, uint64_t index) {
  MYSQL_ROWS *pos = res->data ? res->data->data : NULL;
  while (pos && index) {
    pos = pos->next;
    --index;
  }
  mysql_row_seek(res, pos);
}

static inline MYSQL_ROW mysql_fetch_row(MYSQL_RES *res) {
  if (res->fetch) {
    res->fetch(res, false);
    return res->current_row;
  }
  MYSQL_ROWS *pos = res->data_cursor;
  res->current_row = pos ? pos->data : NULL;
  if (pos) {
    res->data_cursor = pos->next;
  }
  return res->current_row;
}

static inline unsigned long *mysql_fetch_lengths(MYSQL_RES *res) {
  MYSQL_ROW row = res->current_row;
  if (!row) {
    return NULL;
  }
  /* The extra pointer marks the end of packed data. SQL NULL uses no bytes. */
  char *end = row[res->field_count];
  for (unsigned int i = res->field_count; i > 0; --i) {
    char *start = row[i - 1];
    res->lengths[i - 1] = start ? (unsigned long)(end - start - 1) : 0;
    if (start) {
      end = start;
    }
  }
  return res->lengths;
}

static inline enum net_async_status mysql_fetch_row_nonblocking(MYSQL_RES *res,
                                                                MYSQL_ROW *row) {
  if (!row) {
    return NET_ASYNC_ERROR;
  }
  *row = NULL;
  if (res && res->fetch) {
    enum net_async_status status = res->fetch(res, true);
    *row = status == NET_ASYNC_COMPLETE ? res->current_row : NULL;
    return status;
  }
  if (!res || !res->data) {
    return NET_ASYNC_ERROR;
  }
  /* Unlike blocking fetch, buffered EOF leaves current_row intact. */
  if (res->data_cursor) {
    *row = mysql_fetch_row(res);
  }
  return NET_ASYNC_COMPLETE;
}

static inline void mysql_free_result(MYSQL_RES *res) {
  if (!res || !res->owned) {
    return;
  }
  if (res->release) {
    res->release(res, false);
  }
  if (res->block) {
    free(res->block);
  } else {
    MYSQL_ROWS *row = res->data->data;
    while (row) {
      MYSQL_ROWS *next = row->next;
      free(row);
      row = next;
    }
    free(res->fields);
    free(res->data);
  }
  free(res->lengths);
  free(res);
}

static inline enum net_async_status mysql_free_result_nonblocking(MYSQL_RES *res) {
  if (res && res->release) {
    enum net_async_status status = res->release(res, true);
    if (status == NET_ASYNC_NOT_READY) {
      return status;
    }
  }
  mysql_free_result(res);
  return NET_ASYNC_COMPLETE;
}

/* Store metadata and all of its length-delimited strings in one allocation.
   Private extensions have no portable size or ownership contract. */
static inline MYSQL_FIELD *zx_mysql_copy_fields(const MYSQL_FIELD *fields,
                                                size_t count) {
  if (count > SIZE_MAX / sizeof(MYSQL_FIELD)) {
    return NULL;
  }
  size_t size = count * sizeof(MYSQL_FIELD);
  for (size_t i = 0; i < count; ++i) {
    const MYSQL_FIELD *f = &fields[i];
    if (f->extension) {
      return NULL;
    }
    const char *strings[] = {f->name, f->org_name, f->table, f->org_table,
                             f->db,   f->catalog,  f->def};
    unsigned int lengths[] = {
        f->name_length, f->org_name_length, f->table_length, f->org_table_length,
        f->db_length,   f->catalog_length,  f->def_length};
    for (int j = 0; j < 7; ++j) {
      if (!strings[j]) {
        if (lengths[j]) {
          return NULL;
        }
        continue;
      }
      if (lengths[j] >= SIZE_MAX - size) {
        return NULL;
      }
      size += (size_t)lengths[j] + 1;
    }
  }
  MYSQL_FIELD *copy = malloc(size);
  if (!copy) {
    return NULL;
  }
  memcpy(copy, fields, count * sizeof(*copy));
  char *dest = (char *)(copy + count);
  for (size_t i = 0; i < count; ++i) {
    MYSQL_FIELD *f = &copy[i];
    char **strings[] = {&f->name, &f->org_name, &f->table, &f->org_table,
                        &f->db,   &f->catalog,  &f->def};
    unsigned int lengths[] = {
        f->name_length, f->org_name_length, f->table_length, f->org_table_length,
        f->db_length,   f->catalog_length,  f->def_length};
    for (int j = 0; j < 7; ++j) {
      if (!*strings[j]) {
        continue;
      }
      memcpy(dest, *strings[j], lengths[j]);
      *strings[j] = dest;
      dest += lengths[j];
      *dest++ = 0;
    }
  }
  return copy;
}

/* Import caller-provided metadata and binary rows without a server handle. */
static inline MYSQL_RES *zx_mysql_buffer_create(unsigned int count,
                                                const MYSQL_FIELD *fields) {
  if (!count) {
    return NULL;
  }
  MYSQL_RES *res = calloc(1, sizeof(*res));
  if (!res) {
    return NULL;
  }
  res->data = calloc(1, sizeof(MYSQL_DATA));
  if (!res->data) {
    free(res);
    return NULL;
  }
  res->owned = true;
  res->eof = true;
  res->field_count = res->data->fields = count;
  res->lengths = calloc(count, sizeof(unsigned long));
  if (fields) {
    res->fields = zx_mysql_copy_fields(fields, count);
    res->metadata = RESULTSET_METADATA_FULL;
  }
  if (!res->lengths || (fields && !res->fields)) {
    mysql_free_result(res);
    return NULL;
  }
  return res;
}

static inline int zx_mysql_buffer_append(MYSQL_RES *res, const char *const *values,
                                         const unsigned long *lengths) {
  if (!res || !res->owned || !values || !lengths || res->row_count == UINT64_MAX) {
    return 1;
  }
  size_t count = res->field_count;
  if (count >= (SIZE_MAX - sizeof(MYSQL_ROWS)) / sizeof(char *)) {
    return 1;
  }
  size_t size = sizeof(MYSQL_ROWS) + (count + 1) * sizeof(char *);
  for (size_t i = 0; i < count; ++i) {
    if (!values[i]) {
      continue;
    }
    if (lengths[i] >= SIZE_MAX - size) {
      return 1;
    }
    size += (size_t)lengths[i] + 1;
  }
  if (size > PTRDIFF_MAX || size > ULONG_MAX) {
    return 1;
  }
  /* One allocation keeps row offsets stable and failed appends atomic. */
  MYSQL_ROWS *node = malloc(size);
  if (!node) {
    return 1;
  }
  node->next = NULL;
  node->data = (char **)(node + 1);
  char *packed = (char *)(node->data + count + 1);
  char *dest = packed;
  for (size_t i = 0; i < count; ++i) {
    node->data[i] = values[i] ? dest : NULL;
    if (!values[i]) {
      continue;
    }
    memcpy(dest, values[i], lengths[i]);
    dest += lengths[i];
    *dest++ = 0;
  }
  node->data[count] = dest;
  node->length = (unsigned long)(dest - packed);
  if (res->tail) {
    res->tail->next = node;
  } else {
    res->data->data = node;
  }
  res->tail = node;
  if (!res->data_cursor) {
    res->data_cursor = node;
  }
  res->data->rows = ++res->row_count;
  return 0;
}

#endif
