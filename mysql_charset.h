#ifndef ZIRAN_MYSQL_CHARSET_H
#define ZIRAN_MYSQL_CHARSET_H
#include "../text/ziran_text.h"
#include <stdio.h>

/* Primary collation metadata observed through the 8.4.4 client API. */
static const MY_CHARSET_INFO zx_mysql_charsets[] = {
    {8, 66337, "latin1", "latin1_swedish_ci", "cp1252 West European", NULL, 1, 1},
    {255, 82913, "utf8mb4", "utf8mb4_0900_ai_ci", "UTF-8 Unicode", NULL, 1, 4},
    {33, 66529, "utf8mb3", "utf8mb3_general_ci", "UTF-8 Unicode", NULL, 1, 3},
    {11, 4897, "ascii", "ascii_general_ci", "US ASCII", NULL, 1, 1},
    {63, 66353, "binary", "binary", "Binary pseudo charset", NULL, 1, 1},
    {28, 66401, "gbk", "gbk_chinese_ci", "GBK Simplified Chinese", NULL, 1, 2},
    {1, 66401, "big5", "big5_chinese_ci", "Big5 Traditional Chinese", NULL, 1, 2},
    {13, 74593, "sjis", "sjis_japanese_ci", "Shift-JIS Japanese", NULL, 1, 2},
    {95, 66401, "cp932", "cp932_japanese_ci", "SJIS for Windows Japanese", NULL, 1, 2},
    {24, 66337, "gb2312", "gb2312_chinese_ci", "GB2312 Simplified Chinese", NULL, 1, 2},
    {19, 66337, "euckr", "euckr_korean_ci", "EUC-KR Korean", NULL, 1, 2},
    {248, 66401, "gb18030", "gb18030_chinese_ci", "China National Standard GB18030",
     NULL, 1, 4},
    {12, 66337, "ujis", "ujis_japanese_ci", "EUC-JP Japanese", NULL, 1, 3},
    {97, 66337, "eucjpms", "eucjpms_japanese_ci", "UJIS for Windows Japanese", NULL, 1,
     3},
    {32, 801, "armscii8", "armscii8_general_ci", "ARMSCII-8 Armenian", NULL, 1, 1},
    {26, 801, "cp1250", "cp1250_general_ci", "Windows Central European", NULL, 1, 1},
    {51, 801, "cp1251", "cp1251_general_ci", "Windows Cyrillic", NULL, 1, 1},
    {57, 801, "cp1256", "cp1256_general_ci", "Windows Arabic", NULL, 1, 1},
    {59, 801, "cp1257", "cp1257_general_ci", "Windows Baltic", NULL, 1, 1},
    {4, 801, "cp850", "cp850_general_ci", "DOS West European", NULL, 1, 1},
    {40, 801, "cp852", "cp852_general_ci", "DOS Central European", NULL, 1, 1},
    {36, 801, "cp866", "cp866_general_ci", "DOS Russian", NULL, 1, 1},
    {3, 801, "dec8", "dec8_swedish_ci", "DEC West European", NULL, 1, 1},
    {92, 801, "geostd8", "geostd8_general_ci", "GEOSTD8 Georgian", NULL, 1, 1},
    {25, 801, "greek", "greek_general_ci", "ISO 8859-7 Greek", NULL, 1, 1},
    {16, 801, "hebrew", "hebrew_general_ci", "ISO 8859-8 Hebrew", NULL, 1, 1},
    {6, 801, "hp8", "hp8_english_ci", "HP West European", NULL, 1, 1},
    {37, 801, "keybcs2", "keybcs2_general_ci", "DOS Kamenicky Czech-Slovak", NULL, 1,
     1},
    {7, 801, "koi8r", "koi8r_general_ci", "KOI8-R Relcom Russian", NULL, 1, 1},
    {22, 801, "koi8u", "koi8u_general_ci", "KOI8-U Ukrainian", NULL, 1, 1},
    {9, 801, "latin2", "latin2_general_ci", "ISO 8859-2 Central European", NULL, 1, 1},
    {30, 801, "latin5", "latin5_turkish_ci", "ISO 8859-9 Turkish", NULL, 1, 1},
    {41, 801, "latin7", "latin7_general_ci", "ISO 8859-13 Baltic", NULL, 1, 1},
    {38, 801, "macce", "macce_general_ci", "Mac Central European", NULL, 1, 1},
    {39, 801, "macroman", "macroman_general_ci", "Mac West European", NULL, 1, 1},
    {10, 8993, "swe7", "swe7_swedish_ci", "7bit Swedish", NULL, 1, 1},
    {18, 66401, "tis620", "tis620_thai_ci", "TIS620 Thai", NULL, 1, 1},
    {35, 74721, "ucs2", "ucs2_general_ci", "UCS-2 Unicode", NULL, 2, 2},
    {54, 74721, "utf16", "utf16_general_ci", "UTF-16 Unicode", NULL, 2, 4},
    {56, 74721, "utf16le", "utf16le_general_ci", "UTF-16LE Unicode", NULL, 2, 4},
    {60, 91105, "utf32", "utf32_general_ci", "UTF-32 Unicode", NULL, 4, 4},
};

/* The default collation is first registered, then loaded on lookup. */
static unsigned int zx_mysql_latin1_state = 33;

static inline const MY_CHARSET_INFO *zx_mysql_active(MYSQL *m) {
  if (m->live) {
    return m->live->charset(m);
  }
  return m->charset || m->charset_invalid ? m->charset : &zx_mysql_charsets[0];
}

static inline const char *mysql_character_set_name(MYSQL *m) {
  const MY_CHARSET_INFO *cs = zx_mysql_active(m);
  return cs ? cs->csname : NULL;
}

static inline void mysql_get_character_set_info(MYSQL *m, MY_CHARSET_INFO *info) {
  const MY_CHARSET_INFO *cs = zx_mysql_active(m);
  if (!cs) {
    memset(info, 0, sizeof(*info));
    return;
  }
  *info = *cs;
  if (m->live) {
    return;
  }
  if (info->number == 8) {
    info->state = zx_mysql_latin1_state;
  }
  info->dir = m->settings[MYSQL_SET_CHARSET_DIR].text;
}

static inline int mysql_set_character_set(MYSQL *m, const char *name) {
  if (m->live) {
    return m->live->set_charset(m, name);
  }
  if (mysql_options(m, MYSQL_SET_CHARSET_NAME, name)) {
    return 1;
  }
  name = m->settings[MYSQL_SET_CHARSET_NAME].text;
  char lower[32];
  size_t i = 0;
  for (; i < sizeof lower - 1 && name[i]; i++) {
    char c = name[i];
    lower[i] = c >= 'A' && c <= 'Z' ? c + 32 : c;
  }
  lower[i] = 0;
  const char *key = !strcmp(lower, "utf8") ? "utf8mb3" : lower;
  if (zx_mysql_latin1_state == 33) {
    zx_mysql_latin1_state = 66081;
  }
  for (i = 0; i < sizeof zx_mysql_charsets / sizeof *zx_mysql_charsets; i++) {
    const MY_CHARSET_INFO *cs = &zx_mysql_charsets[i];
    if (strcmp(cs->csname, key)) {
      continue;
    }
    m->charset = cs;
    m->charset_invalid = cs->mbminlen != 1;
    if (cs->number == 8) {
      zx_mysql_latin1_state = cs->state;
    }
    if (cs->mbminlen == 1) {
      return 0;
    }
    snprintf(m->error_text, sizeof m->error_text,
             "'%s' character set is having more than 1 byte minimum character length, "
             "which cannot be used as a client character set. Please use any of the "
             "single byte minimum ones, e.g. utf8mb4, latin1 etc.",
             name);
    return zx_mysql_fail(m, 2074);
  }
  const char *dir = m->settings[MYSQL_SET_CHARSET_DIR].text;
  if (!dir) {
    dir = "/usr/share/mysql-8.4/charsets/";
  }
  size_t len = strlen(dir);
  snprintf(m->error_text, sizeof m->error_text,
           "Can't initialize character set %.64s (path: %.384s%s)", name, dir,
           len && dir[len - 1] == '/' ? "" : "/");
  m->charset = NULL;
  m->charset_invalid = true;
  zx_mysql_fail(m, 2019);
  return 2019;
}

/* Positive widths copy whole characters. A negative width marks an
   apparent lead byte that must itself be backslash-escaped. */
static inline int zx_mysql_width(unsigned id, const unsigned char *p, size_t n) {
  unsigned a = p[0], b = n > 1 ? p[1] : 0;
  if (a < 128) {
    return 1;
  }
  switch (id) {
  case 33:
  case 255: {
    if (a < 0xc2 || a > (id == 33 ? 0xef : 0xf7)) {
      return 1;
    }
    size_t at = 0;
    unsigned code;
    return zx_text_utf8_next(p, n, &at, &code) == ZX_TEXT_OK ? (int)at : -1;
  }
  case 28:
  case 248: /* GBK and GB18030 */
    if (a < 0x81 || a > 0xfe) {
      return 1;
    }
    if (b >= 0x40 && b <= 0xfe && b != 0x7f) {
      return 2;
    }
    if (id == 28) {
      return -1;
    }
    /* GB18030 needs the second byte to identify a four-byte lead. */
    if (b < '0' || b > '9') {
      return 1;
    }
    return n >= 4 && p[2] >= 0x81 && p[2] <= 0xfe && p[3] >= '0' && p[3] <= '9' ? 4
                                                                                : -1;
  case 1: /* Big5 */
    if (a < 0xa1 || a > 0xf9) {
      return 1;
    }
    return (b >= 0x40 && b <= 0x7e) || (b >= 0xa1 && b <= 0xfe) ? 2 : -1;
  case 13:
  case 95: /* Shift-JIS and CP932 */
    if (!((a >= 0x81 && a <= 0x9f) || (a >= 0xe0 && a <= 0xfc))) {
      return 1;
    }
    return b >= 0x40 && b <= 0xfc && b != 0x7f ? 2 : -1;
  case 19: /* EUC-KR */
    if (a < 0x81 || a > 0xfe) {
      return 1;
    }
    return (b >= 'A' && b <= 'Z') || (b >= 'a' && b <= 'z') || (b >= 0x81 && b <= 0xfe)
               ? 2
               : -1;
  case 12:
  case 97: /* EUC-JP */
    if (a == 0x8e) {
      return b >= 0xa1 && b <= 0xdf ? 2 : -1;
    }
    if (a == 0x8f) {
      return n >= 3 && b >= 0xa1 && b <= 0xfe && p[2] >= 0xa1 && p[2] <= 0xfe ? 3 : -1;
    }
    return a < 0xa1 || a > 0xfe ? 1 : (b >= 0xa1 && b <= 0xfe ? 2 : -1);
  case 24: /* GB2312 */
    if (a < 0xa1 || a > 0xf7) {
      return 1;
    }
    return b >= 0xa1 && b <= 0xfe ? 2 : -1;
  default:
    return 1;
  }
}

static inline unsigned long mysql_real_escape_string_quote(MYSQL *m, char *to,
                                                           const char *from,
                                                           unsigned long length,
                                                           char quote) {
  if (m->live) {
    return m->live->escape(m, to, from, length, quote);
  }
  const MY_CHARSET_INFO *cs = zx_mysql_active(m);
  if (m->charset_invalid) {
    return (unsigned long)-1;
  }
  unsigned long used = 0;
  for (unsigned long i = 0; i < length;) {
    int width =
        cs->mbmaxlen == 1
            ? 1
            : zx_mysql_width(cs->number, (const unsigned char *)from + i, length - i);
    if (width > 1) {
      memcpy(to + used, from + i, width);
      used += width;
      i += width;
      continue;
    }
    char c = from[i++];
    if (quote == '`') {
      if (c == quote) {
        to[used++] = quote;
      }
    } else {
      char escape = width < 0 ? c : zx_mysql_escape_byte(c);
      if (escape) {
        to[used++] = '\\';
        c = escape;
      }
    }
    to[used++] = c;
  }
  to[used] = 0;
  return (unsigned int)used;
}

static inline unsigned long
mysql_real_escape_string(MYSQL *m, char *to, const char *from, unsigned long length) {
  if (m->live) {
    return m->live->escape(m, to, from, length, 0);
  }
  return mysql_real_escape_string_quote(m, to, from, length, '\'');
}
#endif
