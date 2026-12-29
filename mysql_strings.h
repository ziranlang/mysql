#ifndef ZIRAN_MYSQL_STRINGS_H
#define ZIRAN_MYSQL_STRINGS_H

#include "../bytes/ziran_bytes.h"

/* Both functions require 2 * length + 1 writable bytes, including the NUL. */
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

static inline char zx_mysql_escape_byte(char c) {
  switch (c) {
  case 0:
    c = '0';
    break;
  case '\n':
    c = 'n';
    break;
  case '\r':
    c = 'r';
    break;
  case 26:
    c = 'Z';
    break;
  case '\\':
  case '\'':
  case '"':
    break;
  default:
    return 0;
  }
  return c;
}

static inline unsigned long mysql_escape_string(char *to, const char *from,
                                                unsigned long length) {
  unsigned long used = 0;
  for (unsigned long i = 0; i < length; ++i) {
    char c = from[i];
    char escaped = zx_mysql_escape_byte(c);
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
