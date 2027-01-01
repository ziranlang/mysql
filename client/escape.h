#ifndef ZIRAN_MYSQL_ESCAPE_H
#define ZIRAN_MYSQL_ESCAPE_H

/* Texts for SQL without a connection. */
#include "../../bytes/ziran_bytes.h"

/* The letter that follows a backslash in place of each character, or 0 if it can stay.
 */
static const char zm_escapes[128] = {
    [0] = '0',   ['\n'] = 'n',  ['\r'] = 'r', [26] = 'Z',
    ['"'] = '"', ['\''] = '\'', ['\\'] = '\\'};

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
    unsigned char c = (unsigned char)from[i];
    char escaped = c < 128 ? zm_escapes[c] : 0;
    if (escaped) {
      to[used++] = '\\';
    }
    to[used++] = escaped ? escaped : from[i];
  }
  to[used] = 0;
  return used;
}
#endif
