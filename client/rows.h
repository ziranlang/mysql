#ifndef ZIRAN_MYSQL_ROWS_H
#define ZIRAN_MYSQL_ROWS_H

/* The rows in events of the binary log. Members of the two records have the names of
 * MariaDB's public header. What they hold follows the answers of its library. */
#include "replica.h"
#include "../../sql/number.h"

/* A whole number is in LL or ULL, and the seconds of a TIMESTAMP in the lower half of
 * ULL with the microseconds above them. ENUM has its number and SET its bits there.
 * Decimal numbers, BIT, texts and bytes are in STR. */
typedef struct st_mariadb_rpl_value {
  enum enum_field_types field_type;
  uint8_t is_null;
  uint8_t is_signed;

  union {
    int64_t ll;
    uint64_t ull;
    float f;
    double d;
    MYSQL_TIME tm;
    MARIADB_STRING str;
  } val;
} MARIADB_RPL_VALUE;

typedef struct st_rpl_mariadb_row {
  uint32_t column_count;
  MARIADB_RPL_VALUE *columns;
  struct st_rpl_mariadb_row *next;
} MARIADB_RPL_ROW;

/* Columns that the server packs. */
enum { ZM_PACKED_BLOB = 140, ZM_PACKED_VARCHAR = 141 };

/* What a table map tells of a column. SIZE is the largest size of a text, or the size
 * of a value or of its length. A decimal number has SIZE digits, SCALE after the point.
 */
typedef struct {
  int type;
  unsigned int size, scale;
  bool has_sign;
} ZmColumn;

static inline bool zm_read_column(ZmReader *details, int type, ZmColumn *c) {
  *c = (ZmColumn){type, 0, 0, false};
  switch (type) {
  case MYSQL_TYPE_STRING:
  case MYSQL_TYPE_ENUM:
  case MYSQL_TYPE_SET: {
    /* The first byte has the real type and, turned, two more bits of the size. */
    unsigned int kind = (unsigned int)zm_int(details, 1);
    c->type = (int)(kind | 0x30);
    c->size = (unsigned int)zm_int(details, 1) | ((kind & 0x30) ^ 0x30) << 4;
    break;
  }
  case MYSQL_TYPE_NEWDECIMAL:
    c->size = (unsigned int)zm_int(details, 1);
    c->scale = (unsigned int)zm_int(details, 1);
    return !details->bad && c->size <= 81 && c->scale <= c->size;
  case MYSQL_TYPE_BIT:
    c->scale = (unsigned int)zm_int(details, 1);
    c->size = (unsigned int)zm_int(details, 1) + (c->scale != 0);
    break;
  case MYSQL_TYPE_VARCHAR:
  case MYSQL_TYPE_VAR_STRING:
  case ZM_PACKED_VARCHAR:
    c->size = (unsigned int)zm_int(details, 2);
    break;
  case MYSQL_TYPE_FLOAT:
  case MYSQL_TYPE_DOUBLE:
  case MYSQL_TYPE_TIMESTAMP2:
  case MYSQL_TYPE_DATETIME2:
  case MYSQL_TYPE_TIME2:
  case MYSQL_TYPE_JSON:
  case MYSQL_TYPE_TINY_BLOB:
  case MYSQL_TYPE_MEDIUM_BLOB:
  case MYSQL_TYPE_LONG_BLOB:
  case MYSQL_TYPE_BLOB:
  case MYSQL_TYPE_GEOMETRY:
  case ZM_PACKED_BLOB:
    c->size = (unsigned int)zm_int(details, 1);
    break;
  default:
    break;
  }
  return !details->bad;
}

/* A decimal number has nine digits in four bytes, and fewer digits at both ends. */
static inline MARIADB_STRING zm_row_decimal(ZsqlPool *pool, ZmReader *r,
                                            const ZmColumn *c) {
  static const unsigned char sizes[] = {0, 1, 1, 2, 2, 3, 3, 4, 4, 4};
  unsigned int whole = c->size - c->scale;
  unsigned int parts[] = {whole % 9, whole / 9, c->scale / 9, c->scale % 9};
  unsigned char copy[48];
  char text[100], *to = text;
  size_t size = (size_t)sizes[parts[0]] + 4u * (parts[1] + parts[2]) + sizes[parts[3]];
  const unsigned char *data = zm_take(r, size);
  if (!data || !size) {
    r->bad = true;
    return (MARIADB_STRING){NULL, 0};
  }
  /* The highest bit is set unless the number is negative, which turns every bit. */
  bool negative = !(data[0] & 0x80);
  for (size_t i = 0; i < size; i++) {
    copy[i] = negative ? (unsigned char)~data[i] : data[i];
  }
  copy[0] ^= 0x80;
  if (negative) {
    *to++ = '-';
  }
  ZmReader digits = zm_reader(copy, size);
  char *start = to;
  for (unsigned int i = 0; i < parts[1] + 1; i++) {
    unsigned int width = i ? 9 : parts[0];
    uint64_t part = zm_big(&digits, i ? 4 : sizes[width]);
    if (part || to > start) {
      to = zsql_put_digits(to, part, to > start ? (int)width : 1);
    }
  }
  if (c->scale) {
    *to++ = '.';
  } else if (to == start) {
    *to++ = '0';
  }
  for (unsigned int i = 0; i < parts[2] + 1; i++) {
    unsigned int width = i < parts[2] ? 9 : parts[3];
    if (width) {
      to = zsql_put_digits(to, zm_big(&digits, sizes[width]), (int)width);
    }
  }
  MARIADB_STRING value = {NULL, (size_t)(to - text)};
  /* Ten digits in four bytes are no decimal number. */
  if (value.length > c->size + 2u) {
    r->bad = true;
  } else {
    value.str = zsql_pool_copy(pool, text, value.length);
    r->bad = r->bad || !value.str;
  }
  return value;
}

/* Parts of a second with DIGITS decimals, as microseconds. */
static inline unsigned long zm_row_fraction(uint64_t value, unsigned int digits) {
  static const unsigned int units[] = {0, 10000, 100, 1};
  return (unsigned long)(value * units[(digits + 1) / 2 & 3]);
}

static inline void zm_row_clock(MYSQL_TIME *t, uint64_t seconds) {
  t->hour = (unsigned int)(seconds >> 12);
  t->minute = (unsigned int)(seconds >> 6 & 63);
  t->second = (unsigned int)(seconds & 63);
}

static inline void zm_row_time(ZmReader *r, const ZmColumn *c, MYSQL_TIME *t) {
  enum { TIME_BYTES = 3, DATE_BYTES = 5 };

  unsigned int more = (c->size + 1) / 2;
  if (c->size > 6) {
    r->bad = true;
  } else if (c->type == MYSQL_TYPE_TIME2) {
    /* The time and its parts are one number, moved so that it is never negative. */
    uint64_t zero = (uint64_t)0x800000 << 8 * more;
    uint64_t moved = zm_big(r, TIME_BYTES + more);
    t->time_type = MYSQL_TIMESTAMP_TIME;
    t->neg = moved < zero;
    moved = t->neg ? zero - moved : moved - zero;
    zm_row_clock(t, moved >> 8 * more);
    t->second_part = zm_row_fraction(moved & (((uint64_t)1 << 8 * more) - 1), c->size);
  } else {
    uint64_t moved = zm_big(r, DATE_BYTES) & 0x7fffffffff;
    uint64_t months = moved >> 22;
    t->time_type = MYSQL_TIMESTAMP_DATETIME;
    t->year = (unsigned int)(months / 13);
    t->month = (unsigned int)(months % 13);
    t->day = (unsigned int)(moved >> 17 & 31);
    zm_row_clock(t, moved & 0x1ffff);
    t->second_part = zm_row_fraction(zm_big(r, more), c->size);
  }
}

/* Times of servers before MariaDB 10.1 and MySQL 5.6, and dates. */
static inline void zm_row_old_time(ZmReader *r, int type, MYSQL_TIME *t) {
  uint64_t value = zm_int(r, type == MYSQL_TYPE_DATETIME ? 8 : 3);
  if (type != MYSQL_TYPE_TIME && type != MYSQL_TYPE_DATETIME) {
    t->time_type = MYSQL_TIMESTAMP_DATE;
    t->day = (unsigned int)(value & 31);
    t->month = (unsigned int)(value >> 5 & 15);
    t->year = (unsigned int)(value >> 9);
    return;
  }
  t->time_type = MYSQL_TIMESTAMP_TIME;
  if (type == MYSQL_TYPE_DATETIME) {
    uint64_t date = value / 1000000;
    value %= 1000000;
    t->time_type = MYSQL_TIMESTAMP_DATETIME;
    t->year = (unsigned int)(date / 10000);
    t->month = (unsigned int)(date / 100 % 100);
    t->day = (unsigned int)(date % 100);
  } else if (value & 0x800000) {
    t->neg = true;
    value = 0x1000000 - value;
  }
  t->hour = (unsigned int)(value / 10000);
  t->minute = (unsigned int)(value / 100 % 100);
  t->second = (unsigned int)(value % 100);
}

/* Bytes with their size in front of them. */
static inline MARIADB_STRING zm_row_bytes(ZmReader *r, unsigned int size_bytes) {
  if (size_bytes < 1 || size_bytes > 4) {
    r->bad = true;
  }
  return zm_event_text(r, r->bad ? 0 : zm_int(r, (int)size_bytes));
}

static inline void zm_row_value(ZsqlPool *pool, ZmReader *r, const ZmColumn *c,
                                MARIADB_RPL_VALUE *v) {
  static const int blobs[] = {MYSQL_TYPE_TINY_BLOB, MYSQL_TYPE_BLOB,
                              MYSQL_TYPE_MEDIUM_BLOB, MYSQL_TYPE_LONG_BLOB};
  uint64_t bits;
  uint32_t half;
  int size = 0;
  switch (c->type) {
  case MYSQL_TYPE_TINY:
    size = 1;
    break;
  case MYSQL_TYPE_SHORT:
    size = 2;
    break;
  case MYSQL_TYPE_INT24:
    size = 3;
    break;
  case MYSQL_TYPE_LONG:
  case MYSQL_TYPE_TIMESTAMP:
    size = 4;
    break;
  case MYSQL_TYPE_LONGLONG:
    size = 8;
    break;
  case MYSQL_TYPE_YEAR:
    v->val.ull = zm_int(r, 1);
    v->val.ull += v->val.ull ? 1900 : 0;
    return;
  case MYSQL_TYPE_FLOAT:
    half = (uint32_t)zm_int(r, 4);
    memcpy(&v->val.f, &half, sizeof half);
    return;
  case MYSQL_TYPE_DOUBLE:
    bits = zm_int(r, 8);
    memcpy(&v->val.d, &bits, sizeof bits);
    return;
  case MYSQL_TYPE_NEWDECIMAL:
    v->val.str = zm_row_decimal(pool, r, c);
    return;
  case MYSQL_TYPE_DATE:
  case MYSQL_TYPE_NEWDATE:
  case MYSQL_TYPE_TIME:
  case MYSQL_TYPE_DATETIME:
    zm_row_old_time(r, c->type, &v->val.tm);
    return;
  case MYSQL_TYPE_TIME2:
  case MYSQL_TYPE_DATETIME2:
    zm_row_time(r, c, &v->val.tm);
    v->field_type = c->type == MYSQL_TYPE_TIME2 ? MYSQL_TYPE_TIME : MYSQL_TYPE_DATETIME;
    return;
  case MYSQL_TYPE_TIMESTAMP2:
    bits = zm_big(r, 4);
    v->val.ull = bits | (uint64_t)zm_row_fraction(
                            zm_big(r, c->size <= 6 ? (c->size + 1) / 2 : 9), c->size)
                            << 32;
    return;
  case MYSQL_TYPE_ENUM:
  case MYSQL_TYPE_SET:
    if (c->size < 1 || c->size > 8) {
      r->bad = true;
    }
    v->val.ull = r->bad ? 0 : zm_int(r, (int)c->size);
    return;
  case MYSQL_TYPE_BIT:
    v->val.str = zm_event_text(r, c->size);
    return;
  case MYSQL_TYPE_STRING:
  case MYSQL_TYPE_VARCHAR:
  case MYSQL_TYPE_VAR_STRING:
  case ZM_PACKED_VARCHAR:
    v->val.str = zm_row_bytes(r, c->size > 255 ? 2 : 1);
    break;
  case MYSQL_TYPE_JSON:
  case MYSQL_TYPE_GEOMETRY:
    v->val.str = zm_row_bytes(r, c->size);
    return;
  case MYSQL_TYPE_TINY_BLOB:
  case MYSQL_TYPE_MEDIUM_BLOB:
  case MYSQL_TYPE_LONG_BLOB:
  case MYSQL_TYPE_BLOB:
  case ZM_PACKED_BLOB:
    v->val.str = zm_row_bytes(r, c->size);
    if (!r->bad) {
      v->field_type = (enum enum_field_types)blobs[c->size - 1];
    }
    break;
  default:
    /* The size of other types is unknown. */
    r->bad = true;
    return;
  }
  if (size) {
    bits = zm_int(r, size);
    if (v->is_signed && size < 8 && bits >> (8 * size - 1)) {
      bits |= ~(uint64_t)0 << 8 * size;
    }
    v->val.ull = bits;
  } else if ((c->type == ZM_PACKED_VARCHAR || c->type == ZM_PACKED_BLOB) && !r->bad) {
    if (c->type == ZM_PACKED_VARCHAR) {
      v->field_type = MYSQL_TYPE_VARCHAR;
    }
    v->val.str = zm_unpack_text(pool, v->val.str, &r->bad);
  }
}

/* Whether a bit is set in the bytes that tell of every column. */
static inline bool zm_bit(const unsigned char *bits, uint32_t at) {
  return bits && bits[at / 8] >> at % 8 & 1;
}

/* Read the columns of a table, and where the server tells it, which have a sign. */
static inline ZmColumn *
zm_read_columns(const struct st_mariadb_rpl_table_map_event *t) {
  ZmColumn *columns = calloc((size_t)t->column_count + 1, sizeof *columns);
  ZmReader details = zm_reader(t->metadata.str, t->metadata.length);
  uint32_t number = 0;
  for (uint32_t i = 0; columns && i < t->column_count; i++) {
    int type = (unsigned char)t->column_types.str[i];
    if (!zm_read_column(&details, type, &columns[i])) {
      columns[i].type = MYSQL_TYPE_INVALID;
    }
    if (zm_is_number(t->column_types.str[i])) {
      columns[i].has_sign = t->signed_indicator &&
                            !(t->signed_indicator[number / 8] >> (7 - number % 8) & 1);
      number++;
    }
  }
  return columns;
}

/* Read one row. A column that the event does not have is NULL. */
static inline MARIADB_RPL_ROW *zm_log_row(ZsqlPool *pool, ZmReader *r,
                                          const ZmColumn *columns, uint32_t count,
                                          const unsigned char *present) {
  MARIADB_RPL_ROW *row = zsql_pool_take(pool, sizeof *row);
  MARIADB_RPL_VALUE *values = zsql_pool_take(pool, (size_t)count * sizeof *values + 1);
  uint32_t used = 0;
  for (uint32_t i = 0; i < count; i++) {
    used += zm_bit(present, i);
  }
  const unsigned char *nulls = zm_take(r, (used + 7) / 8);
  if (!row || !values || !nulls) {
    return NULL;
  }
  *row = (MARIADB_RPL_ROW){count, values, NULL};
  used = 0;
  for (uint32_t i = 0; i < count; i++) {
    MARIADB_RPL_VALUE *v = &values[i];
    memset(v, 0, sizeof *v);
    v->field_type = (enum enum_field_types)columns[i].type;
    v->is_signed = columns[i].has_sign;
    v->is_null = !zm_bit(present, i) || zm_bit(nulls, used++);
    if (!v->is_null) {
      zm_row_value(pool, r, &columns[i], v);
    }
  }
  return r->bad ? NULL : row;
}

static inline MARIADB_RPL_ROW *zm_rows_fail(MARIADB_RPL *r, const char *reason) {
  zm_fail_as(r->client, 5021, "Binary log error (File: %s start_pos=%u): %s",
             r->file ? r->file : "", (unsigned int)r->log.start_position, reason);
  zm_replica_fail(r, 5021);
  return NULL;
}

/* The rows of an event that writes, updates or deletes them. TABLE is the last table
 * map before it. An update has two rows for each one that it changed: the old and the
 * new one. All of them belong to the event with the rows. */
static inline MARIADB_RPL_ROW *mariadb_rpl_extract_rows(MARIADB_RPL *r,
                                                        MARIADB_RPL_EVENT *table,
                                                        MARIADB_RPL_EVENT *rows) {
  if (!r || !table || !rows || table->event_type != TABLE_MAP_EVENT ||
      !zm_has_rows(rows->event_type)) {
    return r ? zm_rows_fail(r, "Event with wrong event type passed.") : NULL;
  }
  const struct st_mariadb_rpl_table_map_event *t = &table->event.table_map;
  const struct st_mariadb_rpl_rows_event *w = &rows->event.rows;
  if (t->table_id != w->table_id) {
    return zm_rows_fail(r, "table_id in table_map event differs.");
  }
  MARIADB_RPL_ROW *first = NULL, **next = &first;
  ZmReader data = zm_reader(w->row_data, w->row_data_size);
  ZmColumn *columns = t->column_count == w->column_count ? zm_read_columns(t) : NULL;
  bool good = columns != NULL;
  for (int image = 0; good && zm_left(&data); image ^= 1) {
    const unsigned char *present =
        image && w->type == UPDATE_ROWS ? w->column_update_bitmap : w->column_bitmap;
    size_t before = zm_left(&data);
    *next = zm_log_row(&rows->memroot, &data, columns, w->column_count, present);
    /* A row takes at least one byte. */
    good = *next && zm_left(&data) < before;
    next = good ? &(*next)->next : next;
  }
  free(columns);
  return good ? first : zm_rows_fail(r, "Malformed row data packet stream.");
}
#endif
