#ifndef ZIRAN_MYSQL_RESULTS_H
#define ZIRAN_MYSQL_RESULTS_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

enum enum_field_types {
  MYSQL_TYPE_DECIMAL, MYSQL_TYPE_TINY, MYSQL_TYPE_SHORT, MYSQL_TYPE_LONG,
  MYSQL_TYPE_FLOAT, MYSQL_TYPE_DOUBLE, MYSQL_TYPE_NULL, MYSQL_TYPE_TIMESTAMP,
  MYSQL_TYPE_LONGLONG, MYSQL_TYPE_INT24, MYSQL_TYPE_DATE, MYSQL_TYPE_TIME,
  MYSQL_TYPE_DATETIME, MYSQL_TYPE_YEAR, MYSQL_TYPE_NEWDATE, MYSQL_TYPE_VARCHAR,
  MYSQL_TYPE_BIT, MYSQL_TYPE_TIMESTAMP2, MYSQL_TYPE_DATETIME2, MYSQL_TYPE_TIME2,
  MYSQL_TYPE_TYPED_ARRAY, MYSQL_TYPE_INVALID = 243, MYSQL_TYPE_BOOL,
  MYSQL_TYPE_JSON, MYSQL_TYPE_NEWDECIMAL, MYSQL_TYPE_ENUM, MYSQL_TYPE_SET,
  MYSQL_TYPE_TINY_BLOB, MYSQL_TYPE_MEDIUM_BLOB, MYSQL_TYPE_LONG_BLOB,
  MYSQL_TYPE_BLOB, MYSQL_TYPE_VAR_STRING, MYSQL_TYPE_STRING, MYSQL_TYPE_GEOMETRY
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

/* Borrowed buffered storage only. No server or unbuffered read state. */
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
} MYSQL_RES;

static inline uint64_t mysql_num_rows(MYSQL_RES *res) { return res->row_count; }
static inline unsigned int mysql_num_fields(MYSQL_RES *res) { return res->field_count; }
static inline bool mysql_eof(MYSQL_RES *res) { return res->eof; }

static inline enum enum_resultset_metadata mysql_result_metadata(MYSQL_RES *res) {
  return res->metadata;
}

static inline MYSQL_FIELD *mysql_fetch_fields(MYSQL_RES *res) {
  return res->fields;
}

static inline MYSQL_FIELD *mysql_fetch_field_direct(MYSQL_RES *res, unsigned int index) {
  if (!res->fields || index >= res->field_count) return NULL;
  return &res->fields[index];
}

static inline MYSQL_FIELD *mysql_fetch_field(MYSQL_RES *res) {
  MYSQL_FIELD *field = mysql_fetch_field_direct(res, res->current_field);
  if (field) ++res->current_field;
  return field;
}

static inline MYSQL_FIELD_OFFSET mysql_field_tell(MYSQL_RES *res) {
  return res->current_field;
}

static inline MYSQL_FIELD_OFFSET mysql_field_seek(MYSQL_RES *res, MYSQL_FIELD_OFFSET pos) {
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
  MYSQL_ROWS *pos = res->data_cursor;
  res->current_row = pos ? pos->data : NULL;
  if (pos) res->data_cursor = pos->next;
  return res->current_row;
}

static inline unsigned long *mysql_fetch_lengths(MYSQL_RES *res) {
  MYSQL_ROW row = res->current_row;
  if (!row) return NULL;
  /* The extra pointer marks the end of packed data. SQL NULL uses no bytes. */
  char *end = row[res->field_count];
  for (unsigned int i = res->field_count; i > 0; --i) {
    char *start = row[i - 1];
    res->lengths[i - 1] = start ? (unsigned long)(end - start - 1) : 0;
    if (start) end = start;
  }
  return res->lengths;
}

#endif
