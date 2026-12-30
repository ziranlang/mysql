#ifndef ZIRAN_MYSQL_ESCAPE_H
#define ZIRAN_MYSQL_ESCAPE_H

/* Texts for SQL without a connection. */
#include "../../bytes/ziran_bytes.h"

/* The letter that follows a backslash in place of C, or 0 if C can stay. */
static inline char zm_escape(char c) {
  switch (c) {
  case 0:
    return '0';
  case '\n':
    return 'n';
  case '\r':
    return 'r';
  case 26:
    return 'Z';
  case '\\':
  case '\'':
  case '"':
    return c;
  default:
    return 0;
  }
}

/* These functions need 2 * length + 1 bytes in TO. */
static inline unsigned long mysql_hex_string(char *to, const char *from,
                                             unsigned long length) {
  zx_hex_encode((const uint8_t *)from, to, length);
  for (unsigned long i = 0; i < 2 * length; ++i) {
    if (to[i] >= 'a' && to[i] <= 'f') {
      to[i] -= 'a' - 'A';
    }
  }
  to[2 * length] = 0;
  return 2 * length;
}

static inline unsigned long mysql_escape_string(char *to, const char *from,
                                                unsigned long length) {
  unsigned long used = 0;
  for (unsigned long i = 0; i < length; ++i) {
    char c = from[i], escaped = zm_escape(c);
    if (escaped) {
      to[used++] = '\\';
      c = escaped;
    }
    to[used++] = c;
  }
  to[used] = 0;
  return used;
}
#endif
