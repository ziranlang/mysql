#ifndef ZIRAN_MYSQL_CONVERT_H
#define ZIRAN_MYSQL_CONVERT_H

/* Values in binary rows, and their conversion to what the program wants. */
#include "value.h"
#include <math.h>

typedef enum { ZM_NOTHING, ZM_WHOLE, ZM_REAL, ZM_MOMENT, ZM_DATA } ZmKind;

typedef struct {
  ZmKind kind;
  int type;
  /* A whole number, and whether its highest bit is a sign. */
  uint64_t whole;
  bool negative, is_float;
  double real;
  MYSQL_TIME moment;
  const unsigned char *data;
  size_t size;
} ZmValue;

/* ---- reading ---- */

static inline bool zm_read_moment(ZmReader *r, int type, MYSQL_TIME *t) {
  size_t size = (size_t)zm_int(r, 1);
  ZmReader p = zm_reader(r->at, size <= zm_left(r) ? size : 0);
  memset(t, 0, sizeof *t);
  if (!zm_take(r, size)) {
    return false;
  }
  if (type == MYSQL_TYPE_TIME) {
    t->time_type = MYSQL_TIMESTAMP_TIME;
    if (size) {
      t->neg = zm_int(&p, 1) != 0;
      unsigned int days = (unsigned int)zm_int(&p, 4);
      t->hour = (unsigned int)zm_int(&p, 1) + (days > 99999 ? 99999 : days) * 24;
      t->minute = (unsigned int)zm_int(&p, 1);
      t->second = (unsigned int)zm_int(&p, 1);
    }
  } else {
    t->time_type =
        type == MYSQL_TYPE_DATE ? MYSQL_TIMESTAMP_DATE : MYSQL_TIMESTAMP_DATETIME;
    if (size) {
      t->year = (unsigned int)zm_int(&p, 2);
      t->month = (unsigned int)zm_int(&p, 1);
      t->day = (unsigned int)zm_int(&p, 1);
    }
    if (size > 4) {
      t->hour = (unsigned int)zm_int(&p, 1);
      t->minute = (unsigned int)zm_int(&p, 1);
      t->second = (unsigned int)zm_int(&p, 1);
    }
  }
  if (size > 8 || (size > 7 && type != MYSQL_TYPE_TIME)) {
    t->second_part = (unsigned long)zm_int(&p, 4);
  }
  return !p.bad;
}

/* Read the next value of a binary row. */
static inline bool zm_read_value(ZmReader *r, const MYSQL_FIELD *f, ZmValue *v) {
  int type = f->type, size = zm_fixed_size(type);
  memset(v, 0, sizeof *v);
  v->type = type;
  if (size) {
    uint64_t bits = zm_int(r, size);
    if (type == MYSQL_TYPE_FLOAT) {
      float real;
      uint32_t half = (uint32_t)bits;
      memcpy(&real, &half, 4);
      v->kind = ZM_REAL;
      v->is_float = true;
      v->real = (double)real;
    } else if (type == MYSQL_TYPE_DOUBLE) {
      v->kind = ZM_REAL;
      memcpy(&v->real, &bits, 8);
    } else {
      v->kind = ZM_WHOLE;
      if (!(f->flags & UNSIGNED_FLAG) && size < 8 && bits >> (8 * size - 1)) {
        bits |= ~(uint64_t)0 << (8 * size);
      }
      v->whole = bits;
      v->negative = !(f->flags & UNSIGNED_FLAG) && bits >> 63;
    }
    return !r->bad;
  }
  if (type == MYSQL_TYPE_TIME || zm_is_moment(type)) {
    v->kind = ZM_MOMENT;
    return zm_read_moment(r, type, &v->moment);
  }
  if (type == MYSQL_TYPE_NULL) {
    return true;
  }
  v->kind = ZM_DATA;
  v->data = zm_bytes(r, &v->size);
  return v->data != NULL;
}

/* ---- numbers as text ---- */

static inline char *zm_put_digits(char *to, uint64_t value, int width) {
  char digits[20];
  int count = 0;
  do {
    digits[count++] = (char)('0' + value % 10);
    value /= 10;
  } while (value);
  while (width-- > count) {
    *to++ = '0';
  }
  while (count) {
    *to++ = digits[--count];
  }
  return to;
}

/* The digits of a finite number that is not zero, without zeros around them. The
 * number is 0.DIGITS * 10^exponent. */
static inline int zm_digits(double value, char *digits, int *exponent) {
#ifdef ZM_GUEST
  char *own = zxv_utf8(zxv_to_string(zxv_number(value)));
  const char *text = own ? own : "";
#else
  char text[40];
  for (int precision = 1; precision <= 17; precision++) {
    snprintf(text, sizeof text, "%.*g", precision, value);
    if (strtod(text, NULL) == value) {
      break;
    }
  }
#endif
  int count = 0, point = 0, power = 0;
  bool after = false;
  for (const char *c = text; *c; c++) {
    if (*c == 'e') {
      power = (int)strtol(c + 1, NULL, 10);
      break;
    }
    if (*c == '.') {
      after = true;
    } else if (*c >= '0' && *c <= '9') {
      if (count || *c != '0') {
        if (count < 24) {
          digits[count++] = *c;
        }
        point += !after;
      } else {
        point -= after;
      }
    }
  }
#ifdef ZM_GUEST
  free(own);
#endif
  while (count && digits[count - 1] == '0') {
    count--;
  }
  *exponent = point + power;
  return count;
}

/* The six digits that the servers show of a float. */
static inline int zm_float_digits(double value, char *digits, int *exponent) {
  int count = zm_digits(value, digits, exponent);
  if (count > 6) {
    bool up = digits[6] >= '5';
    for (count = 6; up && count && digits[count - 1] == '9';) {
      count--;
    }
    if (up && count) {
      digits[count - 1]++;
    } else if (up) {
      digits[count++] = '1';
      ++*exponent;
    }
  }
  while (count && digits[count - 1] == '0') {
    count--;
  }
  return count;
}

/* Write a number the way the servers do in text results. */
static inline char *zm_put_real(char *to, double value, bool is_float) {
  char digits[24];
  int exponent, count;
  if (value == 0) {
    if (signbit(value)) {
      *to++ = '-';
    }
    *to++ = '0';
    return to;
  }
  if (value < 0) {
    *to++ = '-';
    value = -value;
  }
  count = is_float ? zm_float_digits(value, digits, &exponent)
                   : zm_digits(value, digits, &exponent);
  if (exponent > 15 || exponent < -4) {
    *to++ = digits[0];
    if (count > 1) {
      *to++ = '.';
      memcpy(to, digits + 1, (size_t)count - 1);
      to += count - 1;
    }
    *to++ = 'e';
    if (exponent < 1) {
      *to++ = '-';
    }
    return zm_put_digits(to, (uint64_t)(exponent < 1 ? 1 - exponent : exponent - 1), 1);
  }
  if (exponent <= 0) {
    *to++ = '0';
    *to++ = '.';
    for (int i = exponent; i < 0; i++) {
      *to++ = '0';
    }
  }
  for (int i = 0; i < count || i < exponent; i++) {
    if (i && i == exponent) {
      *to++ = '.';
    }
    *to++ = i < count ? digits[i] : '0';
  }
  return to;
}

/* Write a date, a time or both. DECIMALS digits of a second follow. */
static inline char *zm_put_time(char *to, const MYSQL_TIME *t, unsigned int decimals) {
  if (t->time_type != MYSQL_TIMESTAMP_TIME) {
    to = zm_put_digits(to, t->year, 4);
    *to++ = '-';
    to = zm_put_digits(to, t->month, 2);
    *to++ = '-';
    to = zm_put_digits(to, t->day, 2);
    if (t->time_type == MYSQL_TIMESTAMP_DATE) {
      return to;
    }
    *to++ = ' ';
  } else if (t->neg) {
    *to++ = '-';
  }
  to = zm_put_digits(to, t->hour, 2);
  *to++ = ':';
  to = zm_put_digits(to, t->minute, 2);
  *to++ = ':';
  to = zm_put_digits(to, t->second, 2);
  if (decimals && decimals <= 6) {
    unsigned long part = t->second_part;
    for (unsigned int i = decimals; i < 6; i++) {
      part /= 10;
    }
    *to++ = '.';
    to = zm_put_digits(to, part, (int)decimals);
  }
  return to;
}

/* ---- text as numbers and times ---- */

static inline bool zm_is_space(int c) {
  return c == ' ' || (c >= 9 && c <= 13);
}

/* Read the whole number at the start of a text. EXACT is false if there is none, or if
 * it is too large. */
static inline void zm_parse_whole(const unsigned char *data, size_t size, ZmValue *to,
                                  bool *exact) {
  size_t i = 0;
  uint64_t value = 0;
  bool negative = false, over = false, any = false;
  while (i < size && zm_is_space(data[i])) {
    i++;
  }
  if (i < size && (data[i] == '-' || data[i] == '+')) {
    negative = data[i++] == '-';
  }
  for (; i < size && data[i] >= '0' && data[i] <= '9'; i++) {
    unsigned int digit = data[i] - '0';
    any = true;
    if (value > (UINT64_MAX - digit) / 10) {
      over = true;
    } else {
      value = value * 10 + digit;
    }
  }
  if (over) {
    value = UINT64_MAX;
  }
  if (negative && value > (uint64_t)1 << 63) {
    value = (uint64_t)1 << 63;
    over = true;
  }
  to->kind = ZM_WHOLE;
  to->whole = negative ? 0 - value : value;
  to->negative = negative && value;
  *exact = any && !over;
}

/* Copy digits to TO, as many as there is room for. Returns how many there are. */
static inline size_t zm_copy_digits(const unsigned char *data, size_t size, char **to,
                                    const char *end) {
  size_t count = 0;
  while (count < size && data[count] >= '0' && data[count] <= '9') {
    if (*to < end) {
      *(*to)++ = (char)data[count];
    }
    count++;
  }
  return count;
}

/* Read the number at the start of a text, or zero. */
static inline double zm_parse_real(const unsigned char *data, size_t size) {
  char text[420], *to = text;
  const char *whole_end = text + 330, *part_end = text + 400;
  size_t i = 0, digits;
  while (i < size && zm_is_space(data[i])) {
    i++;
  }
  if (i < size && (data[i] == '-' || data[i] == '+')) {
    if (data[i++] == '-') {
      *to++ = '-';
    }
  }
  while (i + 1 < size && data[i] == '0' && data[i + 1] >= '0' && data[i + 1] <= '9') {
    i++;
  }
  digits = zm_copy_digits(data + i, size - i, &to, whole_end);
  i += digits;
  if (!digits) {
    *to++ = '0';
  }
  if (i + 1 < size && data[i] == '.' && data[i + 1] >= '0' && data[i + 1] <= '9') {
    *to++ = '.';
    i++;
    digits = 1;
    i += zm_copy_digits(data + i, size - i, &to, part_end);
  } else if (i < size && data[i] == '.') {
    i++;
  }
  if (digits && i + 1 < size && (data[i] == 'e' || data[i] == 'E')) {
    size_t sign = data[i + 1] == '-' || data[i + 1] == '+';
    char *before = to;
    *to++ = 'e';
    if (sign) {
      *to++ = (char)data[i + 1];
    }
    if (!zm_copy_digits(data + i + 1 + sign, size - i - 1 - sign, &to, text + 408)) {
      to = before;
    }
  }
  *to = 0;
#ifdef ZM_GUEST
  /* The number parser of JavaScript rounds correctly. */
  return zxv_as_number(
      zxv_get(zxv_json_parse_safe(zxv_string(text)), zxv_string("value")));
#else
  return strtod(text, NULL);
#endif
}

/* Read "2026-12-29", "2026-12-29 13:14:15.5" or "-838:59:59". */
static inline bool zm_parse_moment(const unsigned char *data, size_t size,
                                   MYSQL_TIME *t) {
  unsigned long part[7] = {0};
  int count = 0, digits = 0;
  size_t i = 0;
  bool date = memchr(data, '-', size) && (!size || data[0] != '-');
  memset(t, 0, sizeof *t);
  t->time_type = date ? MYSQL_TIMESTAMP_DATE : MYSQL_TIMESTAMP_TIME;
  if (size && data[0] == '-') {
    t->neg = true;
    i++;
  }
  count = date ? 0 : 3;
  while (i < size && count < 7) {
    size_t from = i;
    for (; i < size && data[i] >= '0' && data[i] <= '9' && i - from < 7; i++) {
      part[count] = part[count] * 10 + (data[i] - '0');
    }
    digits = (int)(i - from);
    if (!digits) {
      return false;
    }
    count++;
    if (i < size) {
      static const char after[] = "-- ::.";
      bool good = count < 7 && (data[i] == (unsigned char)after[count - 1] ||
                                (count == 3 && data[i] == 'T'));
      if (!good) {
        return false;
      }
      i++;
    }
  }
  if (i < size || (date ? count < 3 : count < 5)) {
    return false;
  }
  if (count == 7) {
    for (; digits < 6; digits++) {
      part[6] *= 10;
    }
    if (digits > 6) {
      return false;
    }
  }
  if (date && count > 3) {
    t->time_type = MYSQL_TIMESTAMP_DATETIME;
  }
  t->year = (unsigned int)part[0];
  t->month = (unsigned int)part[1];
  t->day = (unsigned int)part[2];
  t->hour = (unsigned int)part[3];
  t->minute = (unsigned int)part[4];
  t->second = (unsigned int)part[5];
  t->second_part = part[6];
  return t->month < 13 && t->day < 32 && t->minute < 60 && t->second < 60 &&
         t->hour < (date ? 24 : 839);
}

/* A number such as 20261229131415, which SQL also uses for dates and times. */
static inline uint64_t zm_moment_number(const MYSQL_TIME *t) {
  uint64_t date = (uint64_t)t->year * 10000 + t->month * 100 + t->day;
  uint64_t time = (uint64_t)t->hour * 10000 + t->minute * 100 + t->second;
  return t->time_type == MYSQL_TIMESTAMP_DATE   ? date
         : t->time_type == MYSQL_TIMESTAMP_TIME ? time
                                                : date * 1000000 + time;
}

/* Read such a number. */
static inline bool zm_number_moment(const ZmValue *v, MYSQL_TIME *t) {
  uint64_t value = v->whole, date = value, time = 0;
  memset(t, 0, sizeof *t);
  t->time_type = MYSQL_TIMESTAMP_ERROR;
  if (v->negative || value > 99991231235959) {
    return false;
  }
  if (!value) {
    t->time_type = MYSQL_TIMESTAMP_DATETIME;
    return true;
  }
  if (value > 99991231) {
    date = value / 1000000;
    time = value % 1000000;
  }
  t->year = (unsigned int)(date / 10000);
  if (date < 1000000) {
    t->year += date / 10000 < 70 ? 2000 : 1900;
  }
  t->month = (unsigned int)(date / 100 % 100);
  t->day = (unsigned int)(date % 100);
  t->hour = (unsigned int)(time / 10000);
  t->minute = (unsigned int)(time / 100 % 100);
  t->second = (unsigned int)(time % 100);
  bool good = t->month && t->month < 13 && t->day && t->day < 32 && t->hour < 24 &&
              t->minute < 60 && t->second < 60;
  if (!good) {
    memset(t, 0, sizeof *t);
  }
  t->time_type = !good           ? MYSQL_TIMESTAMP_ERROR
                 : value != date ? MYSQL_TIMESTAMP_DATETIME
                                 : MYSQL_TIMESTAMP_DATE;
  return good;
}

/* ---- conversion ---- */

static inline bool zm_is_digits(const ZmValue *v) {
  size_t i = 0;
  while (i < v->size && v->data[i] >= '0' && v->data[i] <= '9') {
    i++;
  }
  return i == v->size;
}

/* Copy a text from OFFSET on. Returns whether all of it fitted. */
static inline bool zm_give_text(MYSQL_BIND *b, const void *data, size_t size,
                                unsigned long offset) {
  size_t at = offset < size ? (size_t)offset : size, left = size - at;
  size_t part = b->buffer_length < left ? (size_t)b->buffer_length : left;
  if (part && b->buffer) {
    memcpy(b->buffer, (const char *)data + at, part);
  }
  if (b->buffer && part < b->buffer_length) {
    ((char *)b->buffer)[part] = 0;
  }
  *b->length = (unsigned long)size;
  return part == left;
}

/* Store a whole number in a number of the program. */
static inline bool zm_give_whole(MYSQL_BIND *b, uint64_t value, bool negative) {
  int size = zm_fixed_size(b->buffer_type), bits = 8 * size;
  *b->length = (unsigned long)size;
  zm_set_bits(b->buffer, value, size);
  if (b->is_unsigned) {
    return !negative && (bits == 64 || !(value >> bits));
  }
  uint64_t high = value >> (bits - 1);
  return negative ? high == ~(uint64_t)0 >> (bits - 1) : !high;
}

static inline bool zm_give_real(MYSQL_BIND *b, double value) {
  *b->length = b->buffer_type == MYSQL_TYPE_FLOAT ? 4 : 8;
  if (b->buffer_type == MYSQL_TYPE_FLOAT) {
    float real = (float)value;
    memcpy(b->buffer, &real, 4);
    return (double)real == value || value != value;
  }
  memcpy(b->buffer, &value, 8);
  return true;
}

/* Take the whole part of a number. Returns whether it is not too large. */
static inline bool zm_real_whole(double real, bool is_unsigned, uint64_t *value,
                                 bool *negative) {
  const double most = 18446744073709551616.0;
  *negative = false;
  *value = 0;
  if (!(real > -most / 2 - 1 && real < (is_unsigned ? most : most / 2))) {
    *negative = real < 0;
    *value = real < 0 ? (uint64_t)1 << 63 : is_unsigned ? UINT64_MAX : INT64_MAX;
    return false;
  }
  if (real < 0) {
    int64_t whole = (int64_t)real;
    *value = (uint64_t)whole;
    *negative = whole < 0;
    return true;
  }
  *value = (uint64_t)real;
  return true;
}

static inline bool zm_give_moment(MYSQL_BIND *b, const MYSQL_TIME *from) {
  MYSQL_TIME t = *from;
  bool whole = true;
  *b->length = sizeof t;
  if (b->buffer_type == MYSQL_TYPE_DATE && t.time_type != MYSQL_TIMESTAMP_ERROR) {
    whole = t.time_type == MYSQL_TIMESTAMP_DATE ||
            (t.time_type == MYSQL_TIMESTAMP_DATETIME && !t.hour && !t.minute &&
             !t.second && !t.second_part);
  } else if (b->buffer_type == MYSQL_TYPE_TIME) {
    whole = t.time_type == MYSQL_TIMESTAMP_TIME;
  }
  memcpy(b->buffer, &t, sizeof t);
  return whole;
}

/* Store a value that is not NULL. Returns whether nothing of it was lost. */
static inline bool zm_convert(const ZmValue *v, const MYSQL_FIELD *f, MYSQL_BIND *b,
                              unsigned long offset) {
  char text[64], *end = text;
  int size = zm_fixed_size(b->buffer_type);
  bool exact = true, negative = v->negative;
  uint64_t whole = v->whole;
  if (b->buffer_type == MYSQL_TYPE_NULL) {
    *b->length = 0;
    return true;
  }
  if (b->buffer_type == MYSQL_TYPE_FLOAT || b->buffer_type == MYSQL_TYPE_DOUBLE) {
    double real = v->real;
    switch (v->kind) {
    case ZM_WHOLE:
      real = negative ? (double)(int64_t)whole : (double)whole;
      exact = negative
                  ? real >= -9223372036854775808.0 && (int64_t)real == (int64_t)whole
                  : real < 18446744073709551616.0 && (uint64_t)real == whole;
      break;
    case ZM_DATA:
      real = zm_parse_real(v->data, v->size);
      break;
    case ZM_MOMENT:
      real = (double)zm_moment_number(&v->moment);
      real = v->moment.neg ? -real : real;
      break;
    default:
      break;
    }
    return zm_give_real(b, real) && exact;
  }
  if (size) {
    ZmValue parsed;
    switch (v->kind) {
    case ZM_REAL:
      exact = zm_real_whole(v->real, b->is_unsigned, &whole, &negative);
      break;
    case ZM_DATA:
      zm_parse_whole(v->data, v->size, &parsed, &exact);
      whole = parsed.whole;
      negative = parsed.negative;
      break;
    case ZM_MOMENT:
      whole = zm_moment_number(&v->moment);
      negative = v->moment.neg && whole;
      whole = negative ? 0 - whole : whole;
      break;
    default:
      break;
    }
    return zm_give_whole(b, whole, negative) && exact;
  }
  if (b->buffer_type == MYSQL_TYPE_TIME || zm_is_moment(b->buffer_type)) {
    MYSQL_TIME t;
    memset(&t, 0, sizeof t);
    t.time_type = MYSQL_TIMESTAMP_ERROR;
    if (v->kind == ZM_MOMENT) {
      return zm_give_moment(b, &v->moment);
    }
    if (v->kind == ZM_DATA) {
      ZmValue number;
      zm_parse_whole(v->data, v->size, &number, &exact);
      if (zm_is_digits(v) && (v->size == 8 || v->size == 14)) {
        exact = zm_number_moment(&number, &t);
      } else {
        exact = zm_parse_moment(v->data, v->size, &t);
      }
      if (!exact) {
        memset(&t, 0, sizeof t);
        t.time_type = MYSQL_TIMESTAMP_ERROR;
      }
    } else {
      exact = v->kind == ZM_WHOLE && zm_number_moment(v, &t);
    }
    return zm_give_moment(b, &t) && exact;
  }
  switch (v->kind) {
  case ZM_DATA:
    return zm_give_text(b, v->data, v->size, offset);
  case ZM_WHOLE:
    if (negative) {
      *end++ = '-';
      whole = 0 - whole;
    }
    end = zm_put_digits(
        end, whole,
        f->flags & ZEROFILL_FLAG ? (int)(f->length < 40 ? f->length : 40) : 1);
    break;
  case ZM_REAL:
    end = zm_put_real(end, v->real, v->is_float);
    break;
  case ZM_MOMENT:
    end = zm_put_time(end, &v->moment, f->decimals);
    break;
  default:
    break;
  }
  return zm_give_text(b, text, (size_t)(end - text), offset);
}

/* The most characters that a value takes as text, for max_length. */
static inline unsigned long zm_text_size(const ZmValue *v, const MYSQL_FIELD *f) {
  char text[64];
  unsigned long size = 0;
  MYSQL_BIND b;
  if (v->kind == ZM_DATA) {
    return (unsigned long)v->size;
  }
  memset(&b, 0, sizeof b);
  b.buffer_type = MYSQL_TYPE_STRING;
  b.buffer = text;
  b.buffer_length = sizeof text;
  b.length = &size;
  zm_convert(v, f, &b, 0);
  return size;
}
#endif
