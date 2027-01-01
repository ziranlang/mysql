/* Texts in every character set of the servers, compared with how the server itself
 * converts them. */
#include "show.h"

#include <errno.h>

enum { PART = 256, LAST = 0x10000 };

static MYSQL *m;

/* Convert the characters of the basic plane, each with a space after it. The server has
 * a question mark for what a set does not have. */
static void compare(const char *name) {
  static char query[PART * 8 + 200];
  int same = 0, ours = 0, theirs = 0, other = 0;
  ZmTexts set;
  CHECK(!zm_texts_open(&set, name));
  for (int first = 0x80; first < LAST; first += PART) {
    size_t size = (size_t)sprintf(query, "SELECT CAST(CONVERT(CONVERT(x'");
    for (int code = first; code < first + PART && code < LAST; code++) {
      bool none = code >= 0xd800 && code < 0xe000;
      size += (size_t)sprintf(query + size, "%04x0020", none ? 0x3f : code);
    }
    snprintf(query + size, sizeof query - size, "' USING ucs2) USING %s) AS BINARY)",
             name);
    if (mysql_query(m, query)) {
      show_error(name, m);
      exit(1);
    }
    MYSQL_RES *res = mysql_store_result(m);
    const unsigned char *at = (const unsigned char *)mysql_fetch_row(res)[0];
    const unsigned char *end = at + mysql_fetch_lengths(res)[0];
    for (int code = first; code < first + PART && code < LAST; code++) {
      const unsigned char *space = memchr(at, ' ', (size_t)(end - at));
      CHECK(space);
      int size = (int)(space - at);
      if (code < 0xd800 || code >= 0xe000) {
        unsigned char out[8];
        uint32_t again = 0;
        int made = zm_text_write(&set, (uint32_t)code, out);
        bool has = size != 1 || *at != '?',
             equal = made == size && !memcmp(out, at, size);
        same += has && equal;
        ours += made && !has;
        theirs += !made && has;
        other += made && has && !equal;
        CHECK(!made || (zm_text_read(&set, out, (size_t)made, &again) == made &&
                        again == (uint32_t)code));
      }
      at = space + 1;
    }
    mysql_free_result(res);
  }
  zx_charset_close(&set.set);
  printf("%s: %d as the server, %d only here, %d only there, %d others\n", name, same,
         ours, theirs, other);
}

/* Whether the server has a character set. */
static bool known(const char *name) {
  char query[100];
  snprintf(query, sizeof query, "SHOW CHARACTER SET LIKE '%s'", name);
  CHECK(!mysql_query(m, query));
  MYSQL_RES *res = mysql_store_result(m);
  bool found = mysql_num_rows(res) > 0;
  mysql_free_result(res);
  return found;
}

static void show(const char *text, size_t size, const char *from_set, size_t room,
                 const char *to_set) {
  MARIADB_CHARSET_INFO *in = (MARIADB_CHARSET_INFO *)zm_charset_named(from_set);
  MARIADB_CHARSET_INFO *out = (MARIADB_CHARSET_INFO *)zm_charset_named(to_set);
  char to[64];
  size_t left = size, free_room = room;
  int error = 99;
  size_t made = mariadb_convert_string(text, &left, in, to, &free_room, out, &error);
  printf("%s to %s: %d, %d bytes left, %d free,", from_set, to_set, (int)made,
         (int)left, (int)free_room);
  for (size_t i = 0; i < room - free_room; i++) {
    printf(" %02x", (unsigned char)to[i]);
  }
  printf("%s\n", !error             ? ""
                 : error == EILSEQ  ? ", wrong character"
                 : error == EINVAL  ? ", cut character"
                 : error == E2BIG   ? ", no room"
                 : error == ENOTSUP ? ", no such conversion"
                                    : ", other error");
}

static void conversions(void) {
  show("Gr\xc3\xbc\xc3\x9f"
       "e",
       7, "utf8mb4", 64, "latin1");
  show("Gr\xfc\xdf"
       "e",
       5, "latin1", 64, "utf8mb4");
  show("Gr\xfc\xdf"
       "e",
       5, "latin1", 64, "utf16le");
  show("\xf0\x9f\x98\x80!", 5, "utf8mb4", 64, "utf16");
  show("\xd8\x3d\xde\x00\x00!", 6, "utf16", 64, "utf32");
  show("\xf0\x9f\x98\x80", 4, "utf8mb4", 64, "utf8mb3");
  show("\xf0\x9f\x98\x80", 4, "utf8mb4", 64, "gb18030");
  show("ab\xe6\x97\xa5\xe6\x9c\xac", 8, "utf8mb4", 64, "sjis");
  show("ab\xe6\x97\xa5\xe6\x9c\xac", 8, "utf8mb4", 5, "ujis");
  show("ab\xe6\x97\xa5\xe6\x9c", 7, "utf8mb4", 64, "ucs2");
  show("a\x93", 2, "sjis", 64, "utf8mb4");
  show("a\x81\x20", 3, "big5", 64, "utf8mb4");
  show("price 5\xe2\x82\xac", 10, "utf8mb4", 64, "ascii");
  show("a@", 2, "ascii", 64, "swe7");
  show("\xd8\x00\x00\x20", 4, "utf16", 64, "utf8mb4");
  show("", 0, "utf8mb4", 0, "latin1");
  show("a", 1, "binary", 64, "latin1");
}

int main(void) {
  static const char *const names[] = {
      "latin1",   "latin2",  "latin5", "latin7",   "greek",  "hebrew", "tis620",
      "armscii8", "koi8r",   "koi8u",  "cp1250",   "cp1251", "cp1256", "cp1257",
      "cp850",    "cp852",   "cp866",  "macroman", "macce",  "dec8",   "geostd8",
      "hp8",      "keybcs2", "swe7",   "ascii",    "big5",   "gbk",    "gb2312",
      "gb18030",  "sjis",    "cp932",  "euckr",    "ujis",   "eucjpms"};
  CHECK(!mysql_library_init(0, NULL, NULL));
  conversions();
  m = test_connection(0);
  for (size_t i = 0; i < sizeof names / sizeof *names; i++) {
    if (known(names[i])) {
      compare(names[i]);
    }
  }
  mysql_close(m);
  mysql_library_end();
  return 0;
}
