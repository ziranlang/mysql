#ifndef ZIRAN_MYSQL_CHARSET_H
#define ZIRAN_MYSQL_CHARSET_H

/* The character sets that MySQL and MariaDB have, and texts that are safe in SQL. */
#include "../../bytes/ziran_bytes.h"
#include "../../text/ziran_text.h"
#include "connection.h"

/* Each character set has the number of its usual collation. The client starts with the
 * first one and asks a server for utf8mb4 if the program does not choose another one.
 */
static const MY_CHARSET_INFO zm_charsets[] = {
    {8, 0, "latin1", "latin1_swedish_ci", "cp1252 West European", NULL, 1, 1},
    {255, 0, "utf8mb4", "utf8mb4_0900_ai_ci", "UTF-8 Unicode", NULL, 1, 4},
    {33, 0, "utf8mb3", "utf8mb3_general_ci", "UTF-8 Unicode", NULL, 1, 3},
    {11, 0, "ascii", "ascii_general_ci", "US ASCII", NULL, 1, 1},
    {63, 0, "binary", "binary", "Binary pseudo charset", NULL, 1, 1},
    {28, 0, "gbk", "gbk_chinese_ci", "GBK Simplified Chinese", NULL, 1, 2},
    {1, 0, "big5", "big5_chinese_ci", "Big5 Traditional Chinese", NULL, 1, 2},
    {13, 0, "sjis", "sjis_japanese_ci", "Shift-JIS Japanese", NULL, 1, 2},
    {95, 0, "cp932", "cp932_japanese_ci", "SJIS for Windows Japanese", NULL, 1, 2},
    {24, 0, "gb2312", "gb2312_chinese_ci", "GB2312 Simplified Chinese", NULL, 1, 2},
    {19, 0, "euckr", "euckr_korean_ci", "EUC-KR Korean", NULL, 1, 2},
    {248, 0, "gb18030", "gb18030_chinese_ci", "China National Standard GB18030", NULL,
     1, 4},
    {12, 0, "ujis", "ujis_japanese_ci", "EUC-JP Japanese", NULL, 1, 3},
    {97, 0, "eucjpms", "eucjpms_japanese_ci", "UJIS for Windows Japanese", NULL, 1, 3},
    {32, 0, "armscii8", "armscii8_general_ci", "ARMSCII-8 Armenian", NULL, 1, 1},
    {26, 0, "cp1250", "cp1250_general_ci", "Windows Central European", NULL, 1, 1},
    {51, 0, "cp1251", "cp1251_general_ci", "Windows Cyrillic", NULL, 1, 1},
    {57, 0, "cp1256", "cp1256_general_ci", "Windows Arabic", NULL, 1, 1},
    {59, 0, "cp1257", "cp1257_general_ci", "Windows Baltic", NULL, 1, 1},
    {4, 0, "cp850", "cp850_general_ci", "DOS West European", NULL, 1, 1},
    {40, 0, "cp852", "cp852_general_ci", "DOS Central European", NULL, 1, 1},
    {36, 0, "cp866", "cp866_general_ci", "DOS Russian", NULL, 1, 1},
    {3, 0, "dec8", "dec8_swedish_ci", "DEC West European", NULL, 1, 1},
    {92, 0, "geostd8", "geostd8_general_ci", "GEOSTD8 Georgian", NULL, 1, 1},
    {25, 0, "greek", "greek_general_ci", "ISO 8859-7 Greek", NULL, 1, 1},
    {16, 0, "hebrew", "hebrew_general_ci", "ISO 8859-8 Hebrew", NULL, 1, 1},
    {6, 0, "hp8", "hp8_english_ci", "HP West European", NULL, 1, 1},
    {37, 0, "keybcs2", "keybcs2_general_ci", "DOS Kamenicky Czech-Slovak", NULL, 1, 1},
    {7, 0, "koi8r", "koi8r_general_ci", "KOI8-R Relcom Russian", NULL, 1, 1},
    {22, 0, "koi8u", "koi8u_general_ci", "KOI8-U Ukrainian", NULL, 1, 1},
    {9, 0, "latin2", "latin2_general_ci", "ISO 8859-2 Central European", NULL, 1, 1},
    {30, 0, "latin5", "latin5_turkish_ci", "ISO 8859-9 Turkish", NULL, 1, 1},
    {41, 0, "latin7", "latin7_general_ci", "ISO 8859-13 Baltic", NULL, 1, 1},
    {38, 0, "macce", "macce_general_ci", "Mac Central European", NULL, 1, 1},
    {39, 0, "macroman", "macroman_general_ci", "Mac West European", NULL, 1, 1},
    {10, 0, "swe7", "swe7_swedish_ci", "7bit Swedish", NULL, 1, 1},
    {18, 0, "tis620", "tis620_thai_ci", "TIS620 Thai", NULL, 1, 1},
    {35, 0, "ucs2", "ucs2_general_ci", "UCS-2 Unicode", NULL, 2, 2},
    {54, 0, "utf16", "utf16_general_ci", "UTF-16 Unicode", NULL, 2, 4},
    {56, 0, "utf16le", "utf16le_general_ci", "UTF-16LE Unicode", NULL, 2, 4},
    {60, 0, "utf32", "utf32_general_ci", "UTF-32 Unicode", NULL, 4, 4},
    /* MariaDB has another usual collation for this one. */
    {45, 0, "utf8mb4", "utf8mb4_general_ci", "UTF-8 Unicode", NULL, 1, 4},
};

static inline const MY_CHARSET_INFO *zm_charset_named(const char *name) {
  name = zm_same(name, "utf8") ? "utf8mb3" : name;
  for (size_t i = 0; i < sizeof zm_charsets / sizeof *zm_charsets; i++) {
    if (zm_same(zm_charsets[i].csname, name)) {
      return &zm_charsets[i];
    }
  }
  return NULL;
}

static inline const MY_CHARSET_INFO *zm_active_charset(const MYSQL *m) {
  return m->charset || m->charset_invalid ? m->charset : &zm_charsets[0];
}

static inline const char *mysql_character_set_name(MYSQL *m) {
  const MY_CHARSET_INFO *cs = zm_active_charset(m);
  return cs ? cs->csname : NULL;
}

static inline void mysql_get_character_set_info(MYSQL *m, MY_CHARSET_INFO *info) {
  const MY_CHARSET_INFO *cs = zm_active_charset(m);
  memset(info, 0, sizeof *info);
  if (cs) {
    *info = *cs;
    info->dir = m->settings[MYSQL_SET_CHARSET_DIR].text;
  }
}

/* Choose the character set for texts to and from the server. */
static inline int zm_choose_charset(MYSQL *m, const char *name) {
  const MY_CHARSET_INFO *cs = zm_charset_named(name);
  if (cs && cs->number == 255 && m->mariadb) {
    cs = &zm_charsets[sizeof zm_charsets / sizeof *zm_charsets - 1];
  }
  if (cs && cs->mbminlen == 1) {
    m->charset = cs;
    m->charset_invalid = false;
    return 0;
  }
  if (cs) {
    return zm_fail_as(m, 2074, zm_error_text(2074), name);
  }
  const char *dir = zm_text_of(m, MYSQL_SET_CHARSET_DIR);
  size_t size = dir ? strlen(dir) : 0;
  zm_fail_as(m, 2019, zm_error_text(2019), name, dir ? dir : "compiled_in",
             size && dir[size - 1] != '/' ? "/" : "");
  return 2019;
}

/* ---- characters of several bytes ---- */

typedef struct {
  unsigned char low, high;
} ZmRange;

/* Encodings where two bytes make a character: what the first and the second can be. */
typedef struct {
  const char *names[3];
  ZmRange first[2], second[3];
} ZmPairs;

static const ZmPairs zm_pairs[] = {
    {{"gbk", "gb18030"}, {{0x81, 0xfe}}, {{0x40, 0x7e}, {0x80, 0xfe}}},
    {{"big5"}, {{0xa1, 0xf9}}, {{0x40, 0x7e}, {0xa1, 0xfe}}},
    {{"sjis", "cp932"}, {{0x81, 0x9f}, {0xe0, 0xfc}}, {{0x40, 0x7e}, {0x80, 0xfc}}},
    {{"euckr"}, {{0x81, 0xfe}}, {{0x41, 0x5a}, {0x61, 0x7a}, {0x81, 0xfe}}},
    {{"gb2312"}, {{0xa1, 0xf7}}, {{0xa1, 0xfe}}},
    {{"ujis", "eucjpms"}, {{0xa1, 0xfe}}, {{0xa1, 0xfe}}},
};

static inline bool zm_in(const ZmRange *ranges, int count, unsigned byte) {
  for (int i = 0; i < count; i++) {
    if (ranges[i].low && byte >= ranges[i].low && byte <= ranges[i].high) {
      return true;
    }
  }
  return false;
}

/* The size of the character at P, or 0 if it begins one that is not complete. */
static inline size_t zm_character(const char *charset, const unsigned char *p,
                                  size_t size) {
  unsigned a = p[0], b = size > 1 ? p[1] : 0;
  if (a < 128) {
    return 1;
  }
  if (!strncmp(charset, "utf8", 4)) {
    size_t at = 0;
    unsigned code;
    /* 110, 1110 and 11110 are the first bits of two, three and four bytes. */
    unsigned last = strcmp(charset, "utf8mb3") ? 0xf7 : 0xef;
    if (a < 0xc2 || a > last) {
      return 1;
    }
    return zx_text_utf8_next(p, size, &at, &code) == ZX_TEXT_OK ? at : 0;
  }
  const ZmPairs *pairs = NULL;
  for (size_t i = 0; i < sizeof zm_pairs / sizeof *zm_pairs && !pairs; i++) {
    for (int k = 0; k < 3 && zm_pairs[i].names[k]; k++) {
      pairs = strcmp(zm_pairs[i].names[k], charset) ? pairs : &zm_pairs[i];
    }
  }
  if (!pairs) {
    return 1;
  }
  if (!strcmp(pairs->names[0], "ujis") && (a == 0x8e || a == 0x8f)) {
    /* Half-width katakana take two bytes and the second set of kanji three. */
    ZmRange kana = {0xa1, 0xdf};
    return a == 0x8e ? (zm_in(&kana, 1, b) ? 2 : 0)
           : size > 2 && zm_in(pairs->second, 3, b) && zm_in(pairs->second, 3, p[2])
               ? 3
               : 0;
  }
  if (!zm_in(pairs->first, 2, a)) {
    return 1;
  }
  if (zm_in(pairs->second, 3, b)) {
    return 2;
  }
  /* GB18030 also has characters of four bytes, with a digit in every second one. */
  bool four = !strcmp(charset, "gb18030") && size > 3 && b >= '0' && b <= '9' &&
              zm_in(pairs->first, 2, p[2]) && p[3] >= '0' && p[3] <= '9';
  return four ? 4 : 0;
}

/* ---- escaping ---- */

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

static inline unsigned long mysql_real_escape_string_quote(MYSQL *m, char *to,
                                                           const char *from,
                                                           unsigned long length,
                                                           char quote) {
  const MY_CHARSET_INFO *cs = zm_active_charset(m);
  bool doubled =
      quote == '`' || (m->server_status & SERVER_STATUS_NO_BACKSLASH_ESCAPES);
  unsigned long used = 0;
  if (!cs) {
    return (unsigned long)-1;
  }
  for (unsigned long i = 0; i < length;) {
    size_t size = cs->mbmaxlen == 1
                      ? 1
                      : zm_character(cs->csname, (const unsigned char *)from + i,
                                     (size_t)(length - i));
    if (size > 1) {
      memcpy(to + used, from + i, size);
      used += size;
      i += size;
      continue;
    }
    char c = from[i++];
    /* A byte that begins a character without its end could hide the next escape. */
    char escaped = size ? zm_escape(c) : c;
    if (doubled && c == quote) {
      to[used++] = quote;
    } else if (!doubled && escaped) {
      to[used++] = '\\';
      c = escaped;
    }
    to[used++] = c;
  }
  to[used] = 0;
  return used;
}

static inline unsigned long
mysql_real_escape_string(MYSQL *m, char *to, const char *from, unsigned long length) {
  if (m->server_status & SERVER_STATUS_NO_BACKSLASH_ESCAPES) {
    /* The function cannot know which quotes the text will have. */
    zm_fail_as(m, 2062, "Insecure API function call: '%s' Use instead: '%s'",
               "mysql_real_escape_string", "mysql_real_escape_string_quote");
    return (unsigned long)-1;
  }
  return mysql_real_escape_string_quote(m, to, from, length, '\'');
}
#endif
