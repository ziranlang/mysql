#ifndef ZIRAN_MYSQL_VALUE_H
#define ZIRAN_MYSQL_VALUE_H

/* Values of parameters, as the protocol writes them in packets. */
#include "channel.h"

static inline bool zm_is_text(int type) {
  switch (type) {
  case MYSQL_TYPE_DECIMAL:
  case MYSQL_TYPE_NEWDECIMAL:
  case MYSQL_TYPE_VARCHAR:
  case MYSQL_TYPE_BIT:
  case MYSQL_TYPE_ENUM:
  case MYSQL_TYPE_SET:
  case MYSQL_TYPE_JSON:
  case MYSQL_TYPE_TINY_BLOB:
  case MYSQL_TYPE_MEDIUM_BLOB:
  case MYSQL_TYPE_LONG_BLOB:
  case MYSQL_TYPE_BLOB:
  case MYSQL_TYPE_VAR_STRING:
  case MYSQL_TYPE_STRING:
  case MYSQL_TYPE_GEOMETRY:
    return true;
  default:
    return false;
  }
}

/* The size of a type that always has the same one, or 0. */
static inline int zm_fixed_size(int type) {
  switch (type) {
  case MYSQL_TYPE_TINY:
  case MYSQL_TYPE_BOOL:
    return 1;
  case MYSQL_TYPE_SHORT:
  case MYSQL_TYPE_YEAR:
    return 2;
  case MYSQL_TYPE_LONG:
  case MYSQL_TYPE_INT24:
  case MYSQL_TYPE_FLOAT:
    return 4;
  case MYSQL_TYPE_LONGLONG:
  case MYSQL_TYPE_DOUBLE:
    return 8;
  default:
    return 0;
  }
}

static inline bool zm_is_moment(int type) {
  return type == MYSQL_TYPE_DATE || type == MYSQL_TYPE_DATETIME ||
         type == MYSQL_TYPE_TIMESTAMP || type == MYSQL_TYPE_NEWDATE;
}

/* The bits of a number of 1, 2, 4 or 8 bytes in memory. */
static inline uint64_t zm_bits(const void *data, int size) {
  uint8_t one;
  uint16_t two;
  uint32_t four;
  uint64_t eight;
  switch (size) {
  case 1:
    memcpy(&one, data, 1);
    return one;
  case 2:
    memcpy(&two, data, 2);
    return two;
  case 4:
    memcpy(&four, data, 4);
    return four;
  default:
    memcpy(&eight, data, 8);
    return eight;
  }
}

static inline void zm_set_bits(void *to, uint64_t bits, int size) {
  uint8_t one = (uint8_t)bits;
  uint16_t two = (uint16_t)bits;
  uint32_t four = (uint32_t)bits;
  switch (size) {
  case 1:
    memcpy(to, &one, 1);
    break;
  case 2:
    memcpy(to, &two, 2);
    break;
  case 4:
    memcpy(to, &four, 4);
    break;
  default:
    memcpy(to, &bits, 8);
  }
}

/* Parts of a date and time that are zero at the end are left out. */
static inline void zm_put_moment(ZsqlBuffer *b, const MYSQL_TIME *t, int type) {
  bool date = type == MYSQL_TYPE_DATE || type == MYSQL_TYPE_NEWDATE;
  bool time = !date && (t->hour || t->minute || t->second);
  int size = !date && t->second_part         ? 11
             : time                          ? 7
             : t->year || t->month || t->day ? 4
                                             : 0;
  zm_put_int(b, (uint64_t)size, 1);
  if (size >= 4) {
    zm_put_int(b, t->year, 2);
    zm_put_int(b, t->month, 1);
    zm_put_int(b, t->day, 1);
  }
  if (size >= 7) {
    zm_put_int(b, t->hour, 1);
    zm_put_int(b, t->minute, 1);
    zm_put_int(b, t->second, 1);
  }
  if (size == 11) {
    zm_put_int(b, t->second_part, 4);
  }
}

static inline void zm_put_duration(ZsqlBuffer *b, const MYSQL_TIME *t) {
  uint64_t days = (uint64_t)t->day + t->hour / 24;
  int size = t->second_part ? 12 : days || t->hour || t->minute || t->second ? 8 : 0;
  zm_put_int(b, (uint64_t)size, 1);
  if (size) {
    zm_put_int(b, t->neg, 1);
    zm_put_int(b, days, 4);
    zm_put_int(b, t->hour % 24, 1);
    zm_put_int(b, t->minute, 1);
    zm_put_int(b, t->second, 1);
  }
  if (size == 12) {
    zm_put_int(b, t->second_part, 4);
  }
}

/* Whether the client can send a parameter of this type. */
static inline bool zm_can_send(int type) {
  return type == MYSQL_TYPE_NULL || type == MYSQL_TYPE_TIME || zm_is_moment(type) ||
         zm_fixed_size(type) || zm_is_text(type);
}

/* The types that the servers take for a parameter. */
static inline bool zm_is_parameter(int type) {
  return zm_can_send(type) && type != MYSQL_TYPE_ENUM && type != MYSQL_TYPE_SET &&
         type != MYSQL_TYPE_GEOMETRY && type != MYSQL_TYPE_BIT;
}

/* Write a value that is not NULL. Texts have SIZE bytes. */
static inline void zm_put_value(ZsqlBuffer *b, int type, const void *data,
                                unsigned long size) {
  int fixed = zm_fixed_size(type);
  if (fixed) {
    zm_put_int(b, zm_bits(data, fixed), fixed);
  } else if (type == MYSQL_TYPE_TIME) {
    zm_put_duration(b, data);
  } else if (zm_is_moment(type)) {
    zm_put_moment(b, data, type);
  } else if (type != MYSQL_TYPE_NULL) {
    zm_put_length(b, size);
    if (size <= SIZE_MAX / 2) {
      zsql_put(b, data, (size_t)size);
    } else {
      b->failed = true;
    }
  }
}

/* The type of a parameter in a packet. */
static inline void zm_put_type(ZsqlBuffer *b, const MYSQL_BIND *bind) {
  int type =
      bind->buffer_type == MYSQL_TYPE_BOOL ? MYSQL_TYPE_TINY : (int)bind->buffer_type;
  zm_put_int(b, (uint64_t)type, 1);
  zm_put_int(b, bind->is_unsigned ? 128 : 0, 1);
}

static inline bool zm_is_null(const MYSQL_BIND *bind) {
  return bind->buffer_type == MYSQL_TYPE_NULL || (bind->is_null && *bind->is_null);
}

static inline unsigned long zm_size(const MYSQL_BIND *bind) {
  return bind->length         ? *bind->length
         : bind->length_value ? bind->length_value
                              : bind->buffer_length;
}

/* ---- values that go with a query and are not in its text ---- */

typedef struct ZmAttributes {
  unsigned int count;
  MYSQL_BIND *binds;
  char **names;
  ZsqlPool pool;
} ZmAttributes;

static inline void zm_attributes_free(ZmAttributes **own) {
  if (*own) {
    zsql_pool_free(&(*own)->pool);
    free(*own);
    *own = NULL;
  }
}

/* Keep pointers to the program's values, which it can change before the next query. */
static inline ZmAttributes *zm_attributes_new(unsigned int count,
                                              const MYSQL_BIND *binds,
                                              const char *const *names) {
  ZmAttributes *a = count < 65536 ? calloc(1, sizeof *a) : NULL;
  if (!a) {
    return NULL;
  }
  a->count = count;
  a->binds = zsql_pool_take(&a->pool, count * sizeof *binds);
  a->names = zsql_pool_take(&a->pool, count * sizeof *a->names);
  bool failed = !a->binds || !a->names;
  for (unsigned int i = 0; i < count && !failed; i++) {
    const char *name = names && names[i] ? names[i] : "";
    a->binds[i] = binds[i];
    a->names[i] = zsql_pool_copy(&a->pool, name, strlen(name));
    failed = !a->names[i];
  }
  if (failed) {
    zm_attributes_free(&a);
  }
  return a;
}

/* Write the null bits, the types with names, and the values. The first COUNT ones have
 * no name. The server has the values already that are SENT. */
static inline void zm_put_parameters(ZsqlBuffer *b, const MYSQL_BIND *first,
                                     const bool *sent, unsigned int count,
                                     const ZmAttributes *a, bool named) {
  unsigned int all = count + (a ? a->count : 0);
  size_t bits = b->size;
  zm_put_zeros(b, (all + 7) / 8);
  zm_put_int(b, 1, 1);
  for (unsigned int i = 0; i < all; i++) {
    const MYSQL_BIND *bind = i < count ? &first[i] : &a->binds[i - count];
    zm_put_type(b, bind);
    if (named) {
      const char *name = i < count ? "" : a->names[i - count];
      zm_put_bytes(b, name, strlen(name));
    }
  }
  for (unsigned int i = 0; i < all; i++) {
    const MYSQL_BIND *bind = i < count ? &first[i] : &a->binds[i - count];
    if (i < count && sent[i]) {
      continue;
    }
    if (!zm_is_null(bind)) {
      zm_put_value(b, bind->buffer_type, bind->buffer, zm_size(bind));
    } else if (!b->failed) {
      b->data[bits + i / 8] |= (unsigned char)(1u << i % 8);
    }
  }
}

static inline bool mysql_bind_param(MYSQL *m, unsigned int count, MYSQL_BIND *binds,
                                    const char **names) {
  zm_attributes_free(&m->attributes);
  if (!count || !binds) {
    return false;
  }
  for (unsigned int i = 0; i < count; i++) {
    if (!zm_is_parameter(binds[i].buffer_type)) {
      zm_fail_as(m, 2036, zm_error_text(2036), binds[i].buffer_type, i);
      return true;
    }
  }
  m->attributes = zm_attributes_new(count, binds, names);
  return !m->attributes && zm_fail(m, 2008);
}
#endif
