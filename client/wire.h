#ifndef ZIRAN_MYSQL_WIRE_H
#define ZIRAN_MYSQL_WIRE_H

/* The values that the protocol writes in packets. All of them have their lowest byte
 * first. A reader never leaves its packet: a value that does not fit sets BAD, and
 * every later value is then zero or empty. */
#include <stddef.h>
#include "../../sql/buffer.h"

typedef struct {
  const unsigned char *at, *end;
  bool bad;
} ZmReader;

static inline ZmReader zm_reader(const void *data, size_t size) {
  static const unsigned char nothing[1];
  ZmReader r = {data ? data : nothing, NULL, false};
  r.end = r.at + (data ? size : 0);
  return r;
}

static inline size_t zm_left(const ZmReader *r) {
  return (size_t)(r->end - r->at);
}

static inline const unsigned char *zm_take(ZmReader *r, uint64_t size) {
  const unsigned char *at = r->at;
  if (r->bad || size > zm_left(r)) {
    r->bad = true;
    r->at = r->end;
    return NULL;
  }
  r->at += (size_t)size;
  return at;
}

static inline uint64_t zm_load(const unsigned char *data, int bytes) {
  uint64_t value = 0;
  if (bytes == 1) {
    return data[0];
  }
  if (bytes == 4 || bytes == 8) {
    value = data[0] | (uint64_t)data[1] << 8 | (uint64_t)data[2] << 16 |
            (uint64_t)data[3] << 24;
    return bytes == 4 ? value : value | zm_load(data + 4, 4) << 32;
  }
  while (bytes-- > 0) {
    value = value << 8 | data[bytes];
  }
  return value;
}

static inline uint64_t zm_int(ZmReader *r, int bytes) {
  const unsigned char *data = zm_take(r, (uint64_t)bytes);
  return data ? zm_load(data, bytes) : 0;
}

/* A number that takes one to nine bytes. Its first byte can also mean SQL NULL. */
static inline uint64_t zm_length(ZmReader *r, bool *null) {
  unsigned first = (unsigned)zm_int(r, 1);
  if (null) {
    *null = first == 251 && !r->bad;
  }
  if (first < 251) {
    return first;
  }
  switch (first) {
  case 252:
    return zm_int(r, 2);
  case 253:
    return zm_int(r, 3);
  case 254:
    return zm_int(r, 8);
  case 251:
    if (null) {
      return 0;
    }
    break;
  }
  r->bad = true;
  return 0;
}

/* Bytes after their length, or NULL for SQL NULL and for a bad packet. */
static inline const unsigned char *zm_bytes(ZmReader *r, size_t *size) {
  bool null;
  uint64_t length = zm_length(r, &null);
  const unsigned char *data = null ? NULL : zm_take(r, length);
  *size = data ? (size_t)length : 0;
  return data;
}

/* A text that ends with a zero byte. */
static inline const char *zm_text(ZmReader *r) {
  const unsigned char *at = r->at;
  const unsigned char *end = r->bad ? NULL : memchr(at, 0, zm_left(r));
  if (!end) {
    r->bad = true;
    r->at = r->end;
    return "";
  }
  r->at = end + 1;
  return (const char *)at;
}

/* ---- buffers ---- */

static inline void zm_store(unsigned char *to, uint64_t value, int bytes) {
  for (int i = 0; i < bytes; i++) {
    to[i] = (unsigned char)(value >> (8 * i));
  }
}

static inline void zm_put_int(ZsqlBuffer *b, uint64_t value, int bytes) {
  unsigned char data[8];
  zm_store(data, value, bytes);
  zsql_put(b, data, (size_t)bytes);
}

static inline void zm_put_zeros(ZsqlBuffer *b, size_t count) {
  unsigned char *to = zsql_room(b, count);
  if (to) {
    memset(to, 0, count);
    b->size += count;
  }
}

static inline void zm_put_length(ZsqlBuffer *b, uint64_t value) {
  if (value < 251) {
    zm_put_int(b, value, 1);
  } else if (value < 65536) {
    zm_put_int(b, 252, 1);
    zm_put_int(b, value, 2);
  } else if (value < 16777216) {
    zm_put_int(b, 253, 1);
    zm_put_int(b, value, 3);
  } else {
    zm_put_int(b, 254, 1);
    zm_put_int(b, value, 8);
  }
}

static inline void zm_put_bytes(ZsqlBuffer *b, const void *data, size_t size) {
  zm_put_length(b, size);
  zsql_put(b, data, size);
}

/* A text with its zero byte. */
static inline void zm_put_text(ZsqlBuffer *b, const char *text) {
  zsql_put(b, text ? text : "", (text ? strlen(text) : 0) + 1);
}

/* ---- texts ---- */

static inline char *zm_copy(const void *data, size_t size) {
  char *to = data && size < SIZE_MAX ? malloc(size + 1) : NULL;
  if (to) {
    memcpy(to, data, size);
    to[size] = 0;
  }
  return to;
}

/* Replace a text that belongs to a record. Fails only without memory. */
static inline bool zm_keep(char **own, const char *text) {
  char *copy = text ? zm_copy(text, strlen(text)) : NULL;
  if (text && !copy) {
    return false;
  }
  free(*own);
  *own = copy;
  return true;
}

/* A secret is overwritten before its memory is used again. */
static inline void zm_forget(char **own) {
  if (*own) {
    zsql_wipe(*own, strlen(*own));
    free(*own);
    *own = NULL;
  }
}

static inline char zm_lower(char c) {
  return c >= 'A' && c <= 'Z' ? (char)(c + 32) : c;
}

static inline bool zm_same(const char *a, const char *b) {
  while (*a && zm_lower(*a) == zm_lower(*b)) {
    a++;
    b++;
  }
  return zm_lower(*a) == zm_lower(*b);
}

/* Whether a list such as "zlib,uncompressed" has a name. */
static inline bool zm_listed(const char *list, const char *name) {
  size_t length = strlen(name);
  while (list && *list) {
    size_t size = strcspn(list, ", ");
    if (size == length && !strncmp(list, name, size)) {
      return true;
    }
    list += size;
    list += strspn(list, ", ");
  }
  return false;
}
#endif
