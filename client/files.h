#ifndef ZIRAN_MYSQL_FILES_H
#define ZIRAN_MYSQL_FILES_H

/* Files of the computer, and the option files that MySQL and MariaDB programs share. */
#include "channel.h"

/* Read a whole file as text with a zero byte after it. Returns 0 or an error number. */
static inline int zm_read_file(const char *path, ZsqlBuffer *to) {
  enum { MOST = 16 << 20 };

  ZmHandle file;
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&file), ZSQL_ADDRESS(path)}, count;
  memset(&file, 0, sizeof file);
  int64_t failed = zm_host(ZM_OP_FILE_OPEN, at);
  if (failed) {
    return (int)failed;
  }
  do {
    unsigned char *room = zsql_room(to, ZM_CHUNK);
    int64_t read[ZM_SLOTS] = {ZSQL_ADDRESS(&file), ZSQL_ADDRESS(room), ZM_CHUNK - 1};
    count = room && to->size < MOST ? zm_host(ZM_OP_FILE_READ, read) : -1;
    to->size += count > 0 ? (size_t)count : 0;
  } while (count > 0);
  at[0] = ZSQL_ADDRESS(&file);
  zm_host(ZM_OP_FILE_CLOSE, at);
  zm_put_int(to, 0, 1);
  return to->failed ? -1 : (int)-count;
}

/* A text about the computer. The caller frees it. */
static inline char *zm_about(int what) {
  int64_t at[ZM_SLOTS] = {what};
  return ZSQL_POINTER(char *, zm_host(ZM_OP_ABOUT, at));
}

/* The computer's text for the number of an error. The caller frees it. */
static inline char *zm_about_error(int number) {
  int64_t at[ZM_SLOTS] = {ZM_ABOUT_ERROR, number};
  return ZSQL_POINTER(char *, zm_host(ZM_OP_ABOUT, at));
}

/* ---- option files ---- */

typedef struct {
  const char *name;
  enum mysql_option option;
} ZmName;

static const ZmName zm_names[] = {
    {"bind-address", MYSQL_OPT_BIND},
    {"character-sets-dir", MYSQL_SET_CHARSET_DIR},
    {"compress", MYSQL_OPT_COMPRESS},
    {"compression-algorithms", MYSQL_OPT_COMPRESSION_ALGORITHMS},
    {"connect-timeout", MYSQL_OPT_CONNECT_TIMEOUT},
    {"database", MARIADB_OPT_SCHEMA},
    {"default-auth", MYSQL_DEFAULT_AUTH},
    {"default-character-set", MYSQL_SET_CHARSET_NAME},
    {"enable-cleartext-plugin", MYSQL_ENABLE_CLEARTEXT_PLUGIN},
    {"get-server-public-key", MYSQL_OPT_GET_SERVER_PUBLIC_KEY},
    {"host", MARIADB_OPT_HOST},
    {"init-command", MYSQL_INIT_COMMAND},
    {"load-data-local-dir", MYSQL_OPT_LOAD_DATA_LOCAL_DIR},
    {"local-infile", MYSQL_OPT_LOCAL_INFILE},
    {"max-allowed-packet", MYSQL_OPT_MAX_ALLOWED_PACKET},
    {"multi-queries", MARIADB_OPT_MULTI_STATEMENTS},
    {"multi-results", MARIADB_OPT_MULTI_RESULTS},
    {"multi-statements", MARIADB_OPT_MULTI_STATEMENTS},
    {"net-buffer-length", MYSQL_OPT_NET_BUFFER_LENGTH},
    {"password", MARIADB_OPT_PASSWORD},
    {"plugin-dir", MYSQL_PLUGIN_DIR},
    {"port", MARIADB_OPT_PORT},
    {"protocol", MYSQL_OPT_PROTOCOL},
    {"reconnect", MYSQL_OPT_RECONNECT},
    {"report-data-truncation", MYSQL_REPORT_DATA_TRUNCATION},
    {"restricted-auth", MARIADB_OPT_RESTRICTED_AUTH},
    {"return-found-rows", MARIADB_OPT_FOUND_ROWS},
    {"secure-auth", MYSQL_SECURE_AUTH},
    {"server-public-key", MYSQL_SERVER_PUBLIC_KEY},
    {"server-public-key-path", MYSQL_SERVER_PUBLIC_KEY},
    {"socket", MARIADB_OPT_UNIXSOCKET},
    {"ssl-ca", MYSQL_OPT_SSL_CA},
    {"ssl-capath", MYSQL_OPT_SSL_CAPATH},
    {"ssl-cert", MYSQL_OPT_SSL_CERT},
    {"ssl-cipher", MYSQL_OPT_SSL_CIPHER},
    {"ssl-crl", MYSQL_OPT_SSL_CRL},
    {"ssl-crlpath", MYSQL_OPT_SSL_CRLPATH},
    {"ssl-enforce", MYSQL_OPT_SSL_ENFORCE},
    {"ssl-fp", MARIADB_OPT_TLS_PEER_FP},
    {"ssl-fp-list", MARIADB_OPT_TLS_PEER_FP_LIST},
    {"ssl-fplist", MARIADB_OPT_TLS_PEER_FP_LIST},
    {"ssl-key", MYSQL_OPT_SSL_KEY},
    {"ssl-mode", MYSQL_OPT_SSL_MODE},
    {"ssl-passphrase", MARIADB_OPT_TLS_PASSPHRASE},
    {"ssl-verify-server-cert", MYSQL_OPT_SSL_VERIFY_SERVER_CERT},
    {"timeout", MYSQL_OPT_CONNECT_TIMEOUT},
    {"tls-ciphersuites", MYSQL_OPT_TLS_CIPHERSUITES},
    {"tls-version", MYSQL_OPT_TLS_VERSION},
    {"user", MARIADB_OPT_USER},
    {"zstd-compression-level", MYSQL_OPT_ZSTD_COMPRESSION_LEVEL},
};

/* A number with an optional K, M or G after it. */
static inline unsigned long zm_size_of(const char *text) {
  char *end;
  unsigned long value = strtoul(text, &end, 0);
  switch (zm_lower(*end)) {
  case 'g':
    value *= 1024;
    /* fall through */
  case 'm':
    value *= 1024;
    /* fall through */
  case 'k':
    value *= 1024;
  }
  return value;
}

/* The place of a word in a list that ends with NULL, or 0. */
static inline unsigned int zm_word(const char *const *words, const char *text) {
  for (unsigned int i = 0; words[i]; i++) {
    if (zm_same(words[i], text)) {
      return i;
    }
  }
  return 0;
}

/* Set an option by its name in a file. A name that belongs to another program or that
 * the client does not have is not an error. */
static inline int zm_named_option(MYSQL *m, const char *name, const char *value) {
  static const char *const protocols[] = {"DEFAULT", "TCP",    "SOCKET",
                                          "PIPE",    "MEMORY", NULL};
  static const char *const modes[] = {
      "", "DISABLED", "PREFERRED", "REQUIRED", "VERIFY_CA", "VERIFY_IDENTITY", NULL};
  bool off = !strncmp(name, "skip-", 5) || !strncmp(name, "disable-", 8);
  name += !strncmp(name, "skip-", 5) || !strncmp(name, "loose-", 6)
              ? (*name == 's' ? 5 : 6)
          : off ? 8
                : 0;
  const ZmName *n = NULL;
  for (size_t i = 0; i < sizeof zm_names / sizeof *zm_names; i++) {
    n = strcmp(zm_names[i].name, name) ? n : &zm_names[i];
  }
  if (!n) {
    return 0;
  }
  bool on = !off && (!value || !*value || zm_same(value, "on") ||
                     zm_same(value, "true") || strtoul(value, NULL, 0) != 0);
  unsigned int number = 0;
  unsigned long size = 0;
  if (n->option == MYSQL_INIT_COMMAND) {
    return value ? mysql_options(m, n->option, value) : 0;
  }
  if (n->option == MYSQL_OPT_COMPRESS) {
    m->settings[n->option].flag = on;
    return 0;
  }
  if (n->option == MYSQL_OPT_LOCAL_INFILE) {
    number = on;
    return mysql_options(m, n->option, &number);
  }
  switch (zm_type_of(n->option)) {
  case ZM_TEXT:
    return value ? mysql_options(m, n->option, value) : 0;
  case ZM_FLAG:
    return mysql_options(m, n->option, &on);
  case ZM_NUMBER:
    number = !value                            ? 0
             : n->option == MYSQL_OPT_PROTOCOL ? zm_word(protocols, value)
             : n->option == MYSQL_OPT_SSL_MODE ? zm_word(modes, value)
                                               : (unsigned int)strtoul(value, NULL, 0);
    return number ? mysql_options(m, n->option, &number) : 0;
  case ZM_BYTES:
    size = value ? zm_size_of(value) : 0;
    return size ? mysql_options(m, n->option, &size) : 0;
  default:
    return 0;
  }
}

/* Take the quotes and backslashes out of a value, in place. */
static inline char *zm_unquote(char *text) {
  char quote = 0, *from = text, *to = text, *end = text;
  if (*from == '"' || *from == '\'') {
    quote = *from++;
  }
  for (; *from && !(quote && *from == quote); from++) {
    static const char letters[] = "btnrs", codes[] = "\b\t\n\r ";
    const char *letter = from[0] == '\\' && from[1] ? strchr(letters, from[1]) : NULL;
    /* Outside of quotes, a number sign begins a comment. */
    if (!quote && *from == '#') {
      break;
    }
    bool code = from[0] == '\\' &&
                (letter || from[1] == '\\' || from[1] == '"' || from[1] == '\'');
    if (code) {
      from++;
    }
    *to++ = letter ? codes[letter - letters] : *from;
    if (quote || code || (*from != ' ' && *from != '\t')) {
      end = to;
    }
  }
  *end = 0;
  return text;
}

static inline char *zm_trim(char *text) {
  text += strspn(text, " \t\r");
  size_t size = strlen(text);
  while (size && strchr(" \t\r", text[size - 1])) {
    text[--size] = 0;
  }
  return text;
}

static inline bool zm_is_group(const MYSQL *m, const char *name) {
  const char *own = zm_text_of(m, MYSQL_READ_DEFAULT_GROUP);
  return !strcmp(name, "client") || !strcmp(name, "client-server") ||
         !strcmp(name, "client-mariadb") || (own && !strcmp(name, own));
}

/* Read an option file and those that it includes. */
static inline int zm_option_file(MYSQL *m, const char *path, int depth) {
  enum { DEEPEST = 10 };

  ZsqlBuffer file = {0};
  int failed = zm_read_file(path, &file);
  bool active = false;
  for (char *line = (char *)file.data, *next; !failed && line; line = next) {
    next = strchr(line, '\n');
    if (next) {
      *next++ = 0;
    }
    line = zm_trim(line);
    if (*line == '[') {
      char *end = strchr(line, ']');
      if (!end) {
        failed = EINVAL;
        break;
      }
      *end = 0;
      active = zm_is_group(m, zm_trim(line + 1));
    } else if (!strncmp(line, "!includedir", 11) && depth < DEEPEST) {
      const char *folder = zm_trim(line + 11);
      int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(folder)};
      char *names = ZSQL_POINTER(char *, zm_host(ZM_OP_FOLDER, at));
      for (char *name = names, *after; name && *name; name = after) {
        after = strchr(name, '\n');
        *after++ = 0;
        size_t size = strlen(name), all = strlen(folder) + size + 2;
        char *full = size > 4 && !strcmp(name + size - 4, ".cnf") ? malloc(all) : NULL;
        if (full) {
          snprintf(full, all, "%s/%s", folder, name);
          zm_option_file(m, full, depth + 1);
          free(full);
        }
      }
      free(names);
    } else if (!strncmp(line, "!include", 8) && depth < DEEPEST) {
      zm_option_file(m, zm_trim(line + 8), depth + 1);
    } else if (active && *line && *line != '#' && *line != ';' && *line != '!') {
      char *value = strchr(line, '=');
      if (value) {
        *value++ = 0;
        value = zm_unquote(zm_trim(value));
      }
      char *name = zm_trim(line);
      name[strcspn(name, value ? "" : " \t#")] = 0;
      for (char *c = name; *c; c++) {
        *c = *c == '_' ? '-' : *c;
      }
      failed = zm_named_option(m, name, value);
    }
  }
  zsql_drop(&file);
  return failed;
}

/* Read options like "host=example.org;user=reader". */
static inline int zm_connection_string(MYSQL *m, const char *text) {
  int failed = 0;
  while (*text && !failed) {
    size_t size = strcspn(text, ";");
    char *name = zm_copy(text, size), *value = name ? strchr(name, '=') : NULL;
    text += size + (text[size] == ';');
    if (!name) {
      return zm_fail(m, 2008);
    }
    if (value) {
      *value++ = 0;
    }
    for (char *c = name; *c; c++) {
      *c = *c == '_' ? '-' : *c;
    }
    failed = *name ? zm_named_option(m, name, value) : 0;
    zsql_wipe(name, size);
    free(name);
  }
  return failed;
}

/* Read the option files that the program asked for. */
static inline int zm_option_files(MYSQL *m) {
  if (!m->settings[MYSQL_READ_DEFAULT_FILE].text &&
      !m->settings[MYSQL_READ_DEFAULT_GROUP].text) {
    return 0;
  }
  const char *own = zm_text_of(m, MYSQL_READ_DEFAULT_FILE);
  if (own) {
    char *path = zm_copy(own, strlen(own));
    int failed = path ? zm_option_file(m, path, 0) : -1;
    if (failed) {
      zm_fail_as(m, 2000, "Option file '%.300s' cannot be used (%d)", own, failed);
    }
    free(path);
    return failed;
  }
  /* The usual files, of which a computer has only some. */
  const char *folder = getenv("MARIADB_HOME");
  folder = folder ? folder : getenv("MYSQL_HOME");
  char *home = zm_about(ZM_ABOUT_HOME), path[1024];
  zm_option_file(m, "/etc/my.cnf", 0);
  zm_option_file(m, "/etc/mysql/my.cnf", 0);
  if (folder &&
      (size_t)snprintf(path, sizeof path, "%s/my.cnf", folder) < sizeof path) {
    zm_option_file(m, path, 0);
  }
  if (home && (size_t)snprintf(path, sizeof path, "%s/.my.cnf", home) < sizeof path) {
    zm_option_file(m, path, 0);
  }
  free(home);
  return 0;
}
#endif
