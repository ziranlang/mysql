#ifndef ZIRAN_MYSQL_WIRE_H
#define ZIRAN_MYSQL_WIRE_H

/* Memory of a connection, and the values that the protocol writes in packets. All of
 * them have their lowest byte first. A reader never leaves its packet: a value that
 * does not fit sets BAD, and every later value is then zero or empty. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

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

/* Bytes that grow. FAILED stays set when there was no memory. */
typedef struct {
  unsigned char *data;
  size_t size, room;
  bool failed;
} ZmBuffer;

/* A place in a buffer, which has no memory before its first content. */
static inline unsigned char *zm_at(const ZmBuffer *b, size_t offset) {
  return offset ? b->data + offset : b->data;
}

/* Space for MORE bytes at the end, which the caller fills and counts. */
static inline unsigned char *zm_room(ZmBuffer *b, size_t more) {
  if (b->failed || more > SIZE_MAX / 2 - b->size) {
    b->failed = true;
    return NULL;
  }
  if (b->size + more > b->room) {
    size_t room = b->room ? b->room : 256;
    while (room < b->size + more) {
      room *= 2;
    }
    unsigned char *data = realloc(b->data, room);
    if (!data) {
      b->failed = true;
      return NULL;
    }
    b->data = data;
    b->room = room;
  }
  return b->data + b->size;
}

static inline void zm_put(ZmBuffer *b, const void *data, size_t size) {
  unsigned char *to = zm_room(b, size);
  if (to && size) {
    memcpy(to, data, size);
    b->size += size;
  }
}

static inline void zm_store(unsigned char *to, uint64_t value, int bytes) {
  for (int i = 0; i < bytes; i++) {
    to[i] = (unsigned char)(value >> (8 * i));
  }
}

static inline void zm_put_int(ZmBuffer *b, uint64_t value, int bytes) {
  unsigned char data[8];
  zm_store(data, value, bytes);
  zm_put(b, data, (size_t)bytes);
}

static inline void zm_put_zeros(ZmBuffer *b, size_t count) {
  unsigned char *to = zm_room(b, count);
  if (to) {
    memset(to, 0, count);
    b->size += count;
  }
}

static inline void zm_put_length(ZmBuffer *b, uint64_t value) {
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

static inline void zm_put_bytes(ZmBuffer *b, const void *data, size_t size) {
  zm_put_length(b, size);
  zm_put(b, data, size);
}

/* A text with its zero byte. */
static inline void zm_put_text(ZmBuffer *b, const char *text) {
  zm_put(b, text ? text : "", (text ? strlen(text) : 0) + 1);
}

/* Overwrite memory that had a secret. */
static inline void zm_wipe(void *data, size_t size) {
  volatile unsigned char *p = data;
  while (size) {
    p[--size] = 0;
  }
}

static inline void zm_drop(ZmBuffer *b) {
  if (b->data) {
    zm_wipe(b->data, b->size);
  }
  free(b->data);
  memset(b, 0, sizeof *b);
}

/* ---- memory that is freed at once ---- */

typedef struct ZmBlock {
  struct ZmBlock *next;
  size_t used, room;
  uint64_t align;
} ZmBlock;

typedef struct {
  ZmBlock *blocks;
} ZmPool;

static inline void *zm_pool_take(ZmPool *p, size_t size) {
  ZmBlock *b = p->blocks;
  if (size > SIZE_MAX / 4) {
    return NULL;
  }
  size = (size + 15) & ~(size_t)15;
  if (!b || size > b->room - b->used) {
    size_t head = (sizeof(ZmBlock) + 15) & ~(size_t)15;
    size_t room = b ? b->room * 2 : 1024;
    room = room > 262144 ? 262144 : room;
    room = room < head + size ? head + size : room;
    ZmBlock *fresh = malloc(room);
    if (!fresh) {
      return NULL;
    }
    fresh->used = head;
    fresh->room = room;
    /* A block for one large value does not end the present block. */
    if (b && room - head == size) {
      fresh->next = b->next;
      b->next = fresh;
      fresh->used = room;
      return (char *)fresh + head;
    }
    fresh->next = b;
    p->blocks = b = fresh;
  }
  void *result = (char *)b + b->used;
  b->used += size;
  return result;
}

/* A copy of bytes with a zero byte after them. */
static inline char *zm_pool_copy(ZmPool *p, const void *data, size_t size) {
  char *to = size < SIZE_MAX ? zm_pool_take(p, size + 1) : NULL;
  if (to) {
    if (size) {
      memcpy(to, data, size);
    }
    to[size] = 0;
  }
  return to;
}

static inline void zm_pool_free(ZmPool *p) {
  while (p->blocks) {
    ZmBlock *b = p->blocks;
    p->blocks = b->next;
    free(b);
  }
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
    zm_wipe(*own, strlen(*own));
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
