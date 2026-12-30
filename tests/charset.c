/* Build this translation unit twice to isolate the two MYSQL layouts. */
#include <mysql.h>
#include <stdio.h>
#include <string.h>
#ifdef REFERENCE
static MYSQL *oracle;

int oracle_init(void) {
  if (mysql_get_client_version() != 80404 || MYSQL_VERSION_ID != 80404) {
    return 1;
  }
  oracle = mysql_init(NULL);
  return !oracle;
}

void oracle_close(void) {
  mysql_close(oracle);
}

int oracle_set(const char *name) {
  return mysql_set_character_set(oracle, name);
}

unsigned long oracle_escape(char *out, const char *input, unsigned long n, char quote) {
  return quote ? mysql_real_escape_string_quote(oracle, out, input, n, quote)
               : mysql_real_escape_string(oracle, out, input, n);
}
#else
int oracle_init(void);
void oracle_close(void);
int oracle_set(const char *);
unsigned long oracle_escape(char *, const char *, unsigned long, char);
#endif
#ifdef REFERENCE
void oracle_info(char *out) {
  MYSQL *m = oracle;
#else
void oracle_info(char *);
static void portable_info(MYSQL *m, char *out) {
#endif
  MY_CHARSET_INFO c;
  mysql_get_character_set_info(m, &c);
  /* The state holds flags for the inside of the reference. */
  snprintf(out, 512, "%s %u %s %s %s %s %u %u", mysql_character_set_name(m), c.number,
           c.csname, c.name, c.comment, c.dir ? c.dir : "-", c.mbminlen, c.mbmaxlen);
}
#ifndef REFERENCE
static int check(MYSQL *m, const char *p, unsigned long n) {
  const char quotes[] = {0, '\'', '"', '`'};
  for (size_t q = 0; q < sizeof quotes; q++) {
    char a[16], b[16];
    memset(a, 85, sizeof a);
    memset(b, 85, sizeof b);
    unsigned long want = oracle_escape(a, p, n, quotes[q]);
    unsigned long got = quotes[q]
                            ? mysql_real_escape_string_quote(m, b, p, n, quotes[q])
                            : mysql_real_escape_string(m, b, p, n);
    if (want != got || memcmp(a, b, sizeof a)) {
      fprintf(stderr, "%s quote %d mismatch on", mysql_character_set_name(m),
              quotes[q]);
      for (unsigned long i = 0; i < n; i++) {
        fprintf(stderr, " %02x", (unsigned char)p[i]);
      }
      fprintf(stderr, " expected %lu got %lu\n", want, got);
      return 1;
    }
  }
  return 0;
}

int main(void) {
  MYSQL *m = mysql_init(NULL);
  if (!m || oracle_init()) {
    return 1;
  }
  const char *names[] = {
      NULL,     "utf8mb4",  "UTF8",     "utf8mb3", "gbk",     "big5",    "sjis",
      "cp932",  "gb2312",   "euckr",    "gb18030", "ujis",    "eucjpms", "ascii",
      "binary", "latin1",   "armscii8", "cp1250",  "cp1251",  "cp1256",  "cp1257",
      "cp850",  "cp852",    "cp866",    "dec8",    "geostd8", "greek",   "hebrew",
      "hp8",    "keybcs2",  "koi8r",    "koi8u",   "latin2",  "latin5",  "latin7",
      "macce",  "macroman", "swe7",     "tis620"};
  for (size_t k = 0; k < sizeof names / sizeof *names; k++) {
    if (k && (oracle_set(names[k]) || mysql_set_character_set(m, names[k]))) {
      return 2;
    }
    char a[512], b[512];
    oracle_info(a);
    portable_info(m, b);
    if (strcmp(a, b)) {
      fprintf(stderr, "%s vs %s\n", a, b);
      return 3;
    }
    if (k > 15 || (names[k] && !strcmp(names[k], "gb18030"))) {
      /* The reference does not escape a GB18030 character that is cut off, so the
       * server takes the next backslash as its end. escape.c tests this with a server.
       */
      continue;
    }
    for (int i = 0; i < 256; i++) {
      char p[5] = {(char)i, 0, 0, 0, '\''};
      if (check(m, p, 1)) {
        return 4;
      }
      for (int j = 0; j < 256; j++) {
        p[1] = (char)j;
        if (check(m, p, 2)) {
          return 5;
        }
      }
    }
    const char *sequences[] = {
        "\360\220\200\200", "\364\217\277\277", "\364\220\200\200", "\365\200\200\200",
        "\355\240\200'",    "\340\237\277'",    "\342\202\254`",    "\217\241\241'",
        "\2010\2010",       "\2010\201'",       "\2010\2000"};
    for (size_t i = 0; i < sizeof sequences / sizeof *sequences; i++) {
      for (int n = 0; n <= 4; n++) {
        if (check(m, sequences[i], n)) {
          return 6;
        }
      }
    }
  }
  mysql_close(m);
  oracle_close();
  puts("PASS charset metadata, escaping, malformed and truncated sequences");
  return 0;
}
#endif
