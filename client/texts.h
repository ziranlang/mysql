#ifndef ZIRAN_MYSQL_TEXTS_H
#define ZIRAN_MYSQL_TEXTS_H

/* Texts from one character set of the servers to another one. */
#include "charset.h"
#include "../../text/web_multibyte.h"
#include "../../text/web_single.h"
#include <errno.h>

/* Characters 128 to 255 of sets that ziran/text does not have, as the servers convert
 * them. See zx_charset_unpack for the notation. */
static const ZxCharsetTable zm_own_sets[] = {
    {"dec8", ZX_CHARSET_SINGLE,
     "wce#Ed##$d##$g$m'##d#&'###d##$##d##$e#&d##$e#2d##$e#'w_g%Ee#&x#d##g%Le#2d##$e#'w"
     "?g%fe#&%d#$",
     NULL, NULL, 0, false},
    {"geostd8", ZX_CHARSET_SINGLE,
     "h#wd##g~?d##&*g~E#d##1d##+d#'g~=#%#'g~8#d#%Hd#&g$ie#AgR>e#(=gREe#'8gRKe#'3gRQe#-"
     "(gR^#'d#9h%*d#$",
     NULL, NULL, 0, false},
    {"hp8", ZX_CHARSET_SINGLE,
     "wce#BB$($#%#g$}|2g*mg$q|Og%F$h#og$xPBg$y9Bg%>Bg$j@g$mg$l$$xsg$kc*,)g%N*,)g%M*,)g"
     "%Q)-(g%2Kg%Eg%3A*-g%Sg%1Jg%C(g%6Hg%Lg%Ag%.$Bg%=Bg%:g%9)g%?%BwM#g%Gx%g%mg%KBg%$g$"
     "~#*g~9g%)#g$s2g$th1qg%(g$zd##",
     NULL, NULL, 0, false},
    {"keybcs2", ZX_CHARSET_SINGLE,
     "y8g%jg%VHg%QLw8g%{0g&,Ag%:wSg&Lg%1g%.*x<g'4g%b$g%@x#g%GEg%C(wgg&Og%Jw^/g%N.()w0g"
     "&YIg%Awpg&lg&hg&gg%)g$j,2h1b##h0-D`#h1&h1%0h0}((h1,h1+h0;&Bh0Wh0Gh0+_D#h1*h1$7h1"
     "6h10h0|>h17#h14#h1)h1(h0~#:h1:h0Ch07w_h1T*&h1Pg-Fg%L}uOg-8Bg$~~ug-;g--3-h'}g-[g-"
     "Jh(,Zg$zh(ih(hxC#g%eh(Kg$yh'xg%$h'yh#Ig${h1qg$i",
     NULL, NULL, 0, false},
    {"macce", ZX_CHARSET_SINGLE,
     "xK_#g%6^g%C('F)g%QKg%t#g%Vws#g%|g%ZD%#%g%aFg%b$g%c'B#g%jg~Eg$ywJg$l&g~Gg%#Kg$wg$"
     "rh%6g&+g$qh(dg&5-#g&<h(h#g&=-h'a1g&Tg&M###g&K#-#g&Ug$uh'yg&V%h'eg$t2g~Kg$ix/*g%B"
     "w_g&_g~8#*#g~=#g%eh2?g&`)#%g~_#g&lg&i#+g~?&g&tg&m#g%.x*#g%:x7#g&}g%@#wz%g%Gwxe#&"
     "g%JB]w&g&S^g&4zw",
     NULL, NULL, 0, false}};

typedef enum {
  ZM_TEXT_ASCII,
  ZM_TEXT_SWE7,
  ZM_TEXT_UTF8,
  ZM_TEXT_UTF16,
  ZM_TEXT_UTF32,
  ZM_TEXT_KOREAN,
  ZM_TEXT_TABLE
} ZmTextForm;

/* Second bytes of Korean characters begin here, and there are so many of them. */
enum { ZM_KOREAN_TRAIL = 0x41, ZM_KOREAN = 190 };

/* A character set that is ready to read and write. LONGEST is the largest size of a
 * character in bytes. BASIC leaves out what other standards added to its table. */
typedef struct {
  ZmTextForm form;
  bool little, latin1, basic;
  size_t longest;
  ZxCharset set;
} ZmTexts;

static inline bool zm_texts_take(ZmTexts *t, const ZxCharsetTable *table,
                                 const char *web) {
  t->form = ZM_TEXT_TABLE;
  t->set.set = table;
  t->set.codes = malloc(128 * sizeof *t->set.codes);
  return t->set.codes &&
         (web ? zx_web_single_open(web, t->set.codes)
              : zx_charset_unpack(table->table, NULL, t->set.codes, 128));
}

/* Prepare a set by the name that the servers have for it. */
static inline int zm_texts_open(ZmTexts *t, const char *name) {
  static const struct {
    const char *name, *standard;
    unsigned char longest, basic;
  } sets[] = {
      {"latin1", "WINDOWS-1252", 1, 0}, {"latin2", "ISO-8859-2", 1, 0},
      {"latin5", "ISO-8859-9", 1, 0},   {"latin7", "ISO-8859-13", 1, 0},
      {"greek", "ISO-8859-7", 1, 0},    {"hebrew", "ISO-8859-8", 1, 0},
      {"tis620", "TIS-620", 1, 0},      {"armscii8", "ARMSCII-8", 1, 0},
      {"koi8r", "KOI8-R", 1, 0},        {"koi8u", "KOI8-U", 1, 0},
      {"cp1250", "WINDOWS-1250", 1, 0}, {"cp1251", "WINDOWS-1251", 1, 0},
      {"cp1256", "WINDOWS-1256", 1, 0}, {"cp1257", "WINDOWS-1257", 1, 0},
      {"cp850", "IBM850", 1, 0},        {"cp852", "IBM852", 1, 0},
      {"big5", "BIG5", 2, 0},           {"gbk", "GB18030", 2, 0},
      {"gb2312", "GB18030", 2, 1},      {"gb18030", "GB18030", 4, 0},
      {"sjis", "SHIFT_JIS", 2, 1},      {"cp932", "SHIFT_JIS", 2, 0},
      {"euckr", "EUC-KR", 2, 0},        {"ujis", "EUC-JP", 3, 0},
      {"eucjpms", "EUC-JP", 3, 0},
  };

  memset(t, 0, sizeof *t);
  t->longest = 4;
  if (zm_same(name, "ascii") || zm_same(name, "swe7")) {
    t->form = zm_same(name, "ascii") ? ZM_TEXT_ASCII : ZM_TEXT_SWE7;
  } else if (zm_same(name, "utf8mb4") || zm_same(name, "utf8mb3") ||
             zm_same(name, "utf8")) {
    t->form = ZM_TEXT_UTF8;
    t->longest = zm_same(name, "utf8mb4") ? 4 : 3;
  } else if (zm_same(name, "utf16") || zm_same(name, "utf16le") ||
             zm_same(name, "ucs2")) {
    t->form = ZM_TEXT_UTF16;
    t->little = zm_same(name, "utf16le");
    t->longest = zm_same(name, "ucs2") ? 2 : 4;
  } else if (zm_same(name, "utf32")) {
    t->form = ZM_TEXT_UTF32;
  } else if (zm_same(name, "euckr")) {
    /* The servers have the larger set with every syllable. */
    t->form = ZM_TEXT_KOREAN;
    return zx_web_multi_open(&t->set, "EUC-KR") ? 0 : ENOMEM;
  } else if (zm_same(name, "cp866") || zm_same(name, "macroman")) {
    static const ZxCharsetTable single = {"web", ZX_CHARSET_SINGLE, NULL, NULL, NULL, 0,
                                          false};
    return zm_texts_take(t, &single, zm_same(name, "cp866") ? "IBM866" : "macintosh")
               ? 0
               : ENOMEM;
  } else {
    for (size_t i = 0; i < sizeof zm_own_sets / sizeof *zm_own_sets; i++) {
      if (zm_same(name, zm_own_sets[i].name)) {
        return zm_texts_take(t, &zm_own_sets[i], NULL) ? 0 : ENOMEM;
      }
    }
    for (size_t i = 0; i < sizeof sets / sizeof *sets; i++) {
      if (zm_same(name, sets[i].name)) {
        t->form = ZM_TEXT_TABLE;
        t->latin1 = !i;
        t->longest = sets[i].longest;
        t->basic = sets[i].basic;
        return zx_charset_open(&t->set, sets[i].standard) ? 0 : ENOMEM;
      }
    }
    return ENOTSUP;
  }
  return 0;
}

static const struct {
  unsigned char byte, code;
} zm_swe7[] = {{0x40, 0xc9}, {0x5b, 0xc4}, {0x5c, 0xd6}, {0x5d, 0xc5}, {0x5e, 0xdc},
               {0x60, 0xe9}, {0x7b, 0xe4}, {0x7c, 0xf6}, {0x7d, 0xe5}, {0x7e, 0xfc}};

/* latin1 has five bytes without a character, which both servers keep as controls. */
static inline bool zm_latin1_control(uint32_t code) {
  return code == 0x81 || code == 0x8d || code == 0x8f || code == 0x90 || code == 0x9d;
}

/* Whether two bytes are beyond gb2312 or sjis itself. */
static inline bool zm_text_added(const ZmTexts *t, const unsigned char *at) {
  if (!t->basic) {
    return false;
  }
  if (t->set.set->form == ZX_CHARSET_SHIFT_JIS) {
    return at[0] == 0x87 || at[0] > 0xea;
  }
  return at[0] < 0xa1 || at[1] < 0xa1 || (at[0] > 0xa9 && at[0] < 0xb0) || at[0] > 0xf7;
}

/* Read a unit of SIZE bytes. */
static inline uint32_t zm_text_unit(const ZmTexts *t, const unsigned char *at,
                                    int size) {
  uint32_t unit = 0;
  for (int i = 0; i < size; i++) {
    unit = unit << 8 | at[t->little ? size - 1 - i : i];
  }
  return unit;
}

/* Read a character. Returns its size, 0 if the text ends inside it, or -1. */
static inline int zm_text_read(const ZmTexts *t, const unsigned char *at, size_t left,
                               uint32_t *code) {
  enum { HALF = 2, WHOLE = 4 };

  int result;
  switch (t->form) {
  case ZM_TEXT_UTF8: {
    ZxTextStatus status;
    size_t used = 0;
    unsigned int value = 0;
    status = zx_text_utf8_next(at, left, &used, &value);
    *code = value;
    return status == ZX_TEXT_SPLIT                     ? 0
           : status != ZX_TEXT_OK || used > t->longest ? -1
                                                       : (int)used;
  }
  case ZM_TEXT_UTF16: {
    if (left < HALF) {
      return 0;
    }
    uint32_t first = zm_text_unit(t, at, HALF);
    if (first >> 11 != 0x1b) {
      *code = first;
      return HALF;
    }
    if (first >= 0xdc00 || t->longest == HALF) {
      return -1;
    }
    if (left < WHOLE) {
      return 0;
    }
    uint32_t second = zm_text_unit(t, at + HALF, HALF);
    *code = 0x10000 + ((first & 0x3ff) << 10 | (second & 0x3ff));
    return second >> 10 == 0x37 ? WHOLE : -1;
  }
  case ZM_TEXT_UTF32:
    if (left < WHOLE) {
      return 0;
    }
    *code = zm_text_unit(t, at, WHOLE);
    return *code > 0x10ffff || *code >> 11 == 0x1b ? -1 : WHOLE;
  default:
    *code = at[0];
    if (at[0] < 0x80) {
      for (size_t i = 0;
           t->form == ZM_TEXT_SWE7 && i < sizeof zm_swe7 / sizeof *zm_swe7; i++) {
        *code = at[0] == zm_swe7[i].byte ? zm_swe7[i].code : *code;
      }
      return t->form == ZM_TEXT_SWE7 && at[0] == 0x7f ? -1 : 1;
    }
    if (t->form == ZM_TEXT_KOREAN && at[0] > 0x80 && at[0] < 0xff) {
      if (left < 2) {
        return 0;
      }
      *code = at[1] < ZM_KOREAN_TRAIL || at[1] == 0xff
                  ? 0
                  : t->set.codes[(at[0] - 0x81) * ZM_KOREAN + at[1] - ZM_KOREAN_TRAIL];
      return *code ? 2 : -1;
    }
    if (t->form != ZM_TEXT_TABLE) {
      return -1;
    }
    if (t->latin1 && zm_latin1_control(at[0])) {
      return 1;
    }
    for (int size = 1; size <= (int)t->longest; size++) {
      if ((size_t)size > left) {
        return 0;
      }
      if (size == 2 && zm_text_added(t, at)) {
        return -1;
      }
      result = zx_charset_read(&t->set, at, size);
      if (result != -1) {
        *code = (uint32_t)result;
        return result > 0 ? size : -1;
      }
    }
    return -1;
  }
}

/* Write a character. Returns its size, or 0 if the set does not have it. */
static inline int zm_text_write(ZmTexts *t, uint32_t code, unsigned char out[4]) {
  enum { HALF = 2, WHOLE = 4 };

  int size = 1;
  switch (t->form) {
  case ZM_TEXT_UTF8:
    size = (int)zx_text_utf8_width(code);
    if (size > (int)t->longest) {
      return 0;
    }
    zx_text_utf8_sequence(code, out);
    return size;
  case ZM_TEXT_UTF16:
  case ZM_TEXT_UTF32: {
    uint32_t unit = code;
    size = t->form == ZM_TEXT_UTF32 ? WHOLE : HALF;
    if (size == HALF && code > 0xffff) {
      if (t->longest == HALF) {
        return 0;
      }
      size = WHOLE;
      unit = (0xd7c0 + (code >> 10)) << 16 | 0xdc00 | (code & 0x3ff);
    }
    for (int i = 0; i < size; i++) {
      int at = t->little ? i ^ 1 : i;
      out[at] = (unsigned char)(unit >> 8 * (size - 1 - i));
    }
    return size;
  }
  default:
    for (size_t i = 0; t->form == ZM_TEXT_SWE7 && i < sizeof zm_swe7 / sizeof *zm_swe7;
         i++) {
      if (code == zm_swe7[i].code) {
        out[0] = zm_swe7[i].byte;
        return 1;
      }
      if (code == zm_swe7[i].byte) {
        return 0;
      }
    }
    if (code < 0x80 || (t->latin1 && zm_latin1_control(code))) {
      out[0] = (unsigned char)code;
      return t->form != ZM_TEXT_SWE7 || code != 0x7f;
    }
    if (t->form == ZM_TEXT_KOREAN && code < 0x10000 && zx_charset_index(&t->set) &&
        t->set.pointers[code]) {
      uint32_t pointer = t->set.pointers[code] - 1;
      out[0] = (unsigned char)(0x81 + pointer / ZM_KOREAN);
      out[1] = (unsigned char)(ZM_KOREAN_TRAIL + pointer % ZM_KOREAN);
      return 2;
    }
    if (t->form != ZM_TEXT_TABLE) {
      return 0;
    }
    size = zx_charset_encode(&t->set, code, out);
    if (size < 1 || size > (int)t->longest || (size > 1 && zm_text_added(t, out))) {
      return 0;
    }
    return size;
  }
}

/* Convert a text. It works like iconv: FROM_SIZE and TO_SIZE become the sizes that are
 * left, and after an error, everything before it is converted. Returns the size of the
 * new text, or -1 with an error: EILSEQ for a character that is wrong or that the new
 * set does not have, EINVAL for a cut character, E2BIG for a full buffer, and ENOTSUP
 * for a set without characters, like binary. */
static inline size_t mariadb_convert_string(const char *from, size_t *from_size,
                                            MARIADB_CHARSET_INFO *from_charset,
                                            char *to, size_t *to_size,
                                            MARIADB_CHARSET_INFO *to_charset,
                                            int *error) {
  ZmTexts in, out;
  size_t size = 0;
  int problem = zm_texts_open(&in, from_charset->csname);
  int other = zm_texts_open(&out, to_charset->csname);
  problem = problem ? problem : other;
  while (!problem && *from_size) {
    unsigned char bytes[ZX_CHARSET_OUTPUT];
    uint32_t code = 0;
    int used = zm_text_read(&in, (const unsigned char *)from, *from_size, &code);
    int made = used > 0 ? zm_text_write(&out, code, bytes) : 0;
    if (made < 1) {
      problem = used ? EILSEQ : EINVAL;
    } else if ((size_t)made > *to_size) {
      problem = E2BIG;
    } else {
      memcpy(to + size, bytes, (size_t)made);
      size += (size_t)made;
      *to_size -= (size_t)made;
      from += used;
      *from_size -= (size_t)used;
    }
  }
  zx_charset_close(&in.set);
  zx_charset_close(&out.set);
  *error = problem;
  return problem ? (size_t)-1 : size;
}
#endif
