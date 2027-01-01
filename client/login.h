#ifndef ZIRAN_MYSQL_LOGIN_H
#define ZIRAN_MYSQL_LOGIN_H

/* Connect to a server and prove who the user is. */
#include <sys/random.h>
#include "charset.h"
#include "digest.h"
#include "files.h"

#ifndef MYSQL_PORT
#define MYSQL_PORT 3306
#endif

/* Features that only MariaDB servers have. */
enum {
  ZM_MARIADB_PROGRESS = 1,
  ZM_MARIADB_BULK = 4,
  ZM_MARIADB_METADATA = 8,
  ZM_MARIADB_CACHE_METADATA = 16,
  ZM_MARIADB_BULK_RESULTS = 32
};

/* What the client needs to connect, now and again. */
typedef struct ZmLogin {
  /* The login of the connection while this one changes the user. */
  struct ZmLogin *before;
  char *host, *user, *password, *db, *socket;
  unsigned int port;
  unsigned long flags;
  /* Other hosts that the client can still try, as in "one:3306,two". */
  char *others;
  size_t others_from;
  /* The server's challenge, and the plugin that answers it. */
  unsigned char seed[64], greeting[64];
  size_t seed_size, greeting_size;
  char plugin[64], offered[64], first_problem[256];
  struct st_mysql_client_plugin *custom;
  /* An answer of a plugin that did not go out yet. */
  ZsqlBuffer answer;
  bool answers, introduced, changing, finished;
  unsigned int factor;
  /* The server has to prove that it knows the password. PROOF is what the plugin
   * derived from the password for it. */
  bool prove;
  unsigned char proof[128], certificate[32];
  size_t proof_size;
  /* What a plugin of the program can read before the server says more. */
  bool offers;
  int custom_result;
} ZmLogin;

static inline void zm_login_free(ZmLogin *g) {
  if (g) {
    zm_login_free(g->before);
    free(g->host);
    free(g->user);
    zm_forget(&g->password);
    free(g->db);
    free(g->socket);
    free(g->others);
    zsql_drop(&g->answer);
    zsql_wipe(g, sizeof *g);
    free(g);
  }
}

/* ---- plugins ---- */

typedef struct ZmPlugin {
  struct ZmPlugin *next;
  struct st_mysql_client_plugin *plugin;
  unsigned char *packet;
  MYSQL_PLUGIN_VIO vio;
} ZmPlugin;

/* The plugins that programs registered. */
static ZmPlugin *zm_plugins;
/* The server's public key, for passwords on connections without TLS. */
static char *zm_public_key;

enum {
  ZM_NATIVE_PASSWORD,
  ZM_CACHING_SHA2,
  ZM_SHA256,
  ZM_CLEAR,
  ZM_ED25519,
  ZM_PARSEC,
  ZM_DIALOG,
  ZM_BUILT_IN
};

#define ZM_PLUGIN(name_, desc_)                                                        \
  {.type = MYSQL_CLIENT_AUTHENTICATION_PLUGIN,                                         \
   .interface_version = MYSQL_CLIENT_AUTHENTICATION_PLUGIN_INTERFACE_VERSION,          \
   .name = name_,                                                                      \
   .author = "Ziran",                                                                  \
   .desc = desc_,                                                                      \
   .version = {1, 0, 0},                                                               \
   .license = "BSD-3-Clause"}

static struct st_mysql_client_plugin zm_built_in[ZM_BUILT_IN] = {
    ZM_PLUGIN("mysql_native_password", "Passwords with SHA-1"),
    ZM_PLUGIN("caching_sha2_password", "Passwords with SHA-256 and a cache"),
    ZM_PLUGIN("sha256_password", "Passwords with SHA-256"),
    ZM_PLUGIN("mysql_clear_password", "Passwords in clear text"),
    ZM_PLUGIN("client_ed25519", "Ed25519 signatures"),
    ZM_PLUGIN("parsec", "Ed25519 signatures with PBKDF2"),
    ZM_PLUGIN("dialog", "Questions on the terminal"),
};
#undef ZM_PLUGIN

static inline struct st_mysql_client_plugin *zm_find_plugin(const char *name,
                                                            int type) {
  for (ZmPlugin *p = zm_plugins; p; p = p->next) {
    if (!strcmp(p->plugin->name, name) && (type < 0 || p->plugin->type == type)) {
      return p->plugin;
    }
  }
  for (int i = 0; i < ZM_BUILT_IN; i++) {
    if (!strcmp(zm_built_in[i].name, name) &&
        (type < 0 || type == MYSQL_CLIENT_AUTHENTICATION_PLUGIN)) {
      return &zm_built_in[i];
    }
  }
  return NULL;
}

static inline bool zm_is_built_in(const struct st_mysql_client_plugin *p) {
  return p >= zm_built_in && p < zm_built_in + ZM_BUILT_IN;
}

static inline ZmStatus zm_plugin_failed(MYSQL *m, const char *problem) {
  zm_fail_as(m, 2061, zm_error_text(2061), m->login->plugin, problem);
  return NET_ASYNC_ERROR;
}

static inline ZmStatus zm_tls_failed(MYSQL *m, const char *problem) {
  char text[256];
  snprintf(text, sizeof text, "%s", problem);
  zm_disconnect(m);
  zm_fail_as(m, 2026, zm_error_text(2026), text);
  return NET_ASYNC_ERROR;
}

/* Use the plugin with a name, if the program allows it. */
static inline ZmStatus zm_use_plugin(MYSQL *m, const char *name) {
  ZmLogin *g = m->login;
  struct st_mysql_client_plugin *p =
      zm_find_plugin(name, MYSQL_CLIENT_AUTHENTICATION_PLUGIN);
  const char *allowed = zm_text_of(m, MARIADB_OPT_RESTRICTED_AUTH);
  const char *problem = NULL;
  snprintf(g->plugin, sizeof g->plugin, "%s", name);
  g->custom = p && !zm_is_built_in(p) ? p : NULL;
  if (!p) {
    problem = "this client does not have it";
  } else if (allowed && !zm_listed(allowed, name)) {
    problem = "the program does not allow it";
  } else if (p == &zm_built_in[ZM_CLEAR] &&
             !m->settings[MYSQL_ENABLE_CLEARTEXT_PLUGIN].flag) {
    problem = "plugin not enabled";
  } else if (g->prove && p != &zm_built_in[ZM_NATIVE_PASSWORD] &&
             p != &zm_built_in[ZM_ED25519] && p != &zm_built_in[ZM_PARSEC]) {
    /* The server cannot prove itself with other plugins. */
    return zm_tls_failed(m, g->first_problem);
  }
  if (problem) {
    zm_fail_as(m, 2059, zm_error_text(2059), g->plugin, problem);
    return NET_ASYNC_ERROR;
  }
  return NET_ASYNC_COMPLETE;
}

/* The password for the present factor. */
static inline const char *zm_password(const MYSQL *m) {
  const ZmLogin *g = m->login;
  const char *password = g->factor > 1 ? NULL : g->password;
  for (const ZmListed *l = m->listed; l; l = l->next) {
    if (l->option == MYSQL_OPT_USER_PASSWORD && l->factor == g->factor) {
      password = l->text;
    }
  }
  return password ? password : "";
}

/* XOR two digests of the password, so that only the server can take them apart. */
static inline bool zm_scramble(ZmLogin *g, int size, const char *password) {
  unsigned char once[32], twice[32], mixed[32];
  bool done = zm_digest(size, password, strlen(password), NULL, 0, once) &&
              zm_digest(size, once, (size_t)size, NULL, 0, twice);
  if (size == 20) {
    done = done && zm_digest(size, g->seed, g->seed_size, twice, 20, mixed);
    memcpy(g->proof, twice, 20);
    g->proof_size = 20;
  } else {
    done = done && zm_digest(size, twice, 32, g->seed, g->seed_size, mixed);
  }
  for (int i = 0; i < size; i++) {
    mixed[i] ^= once[i];
  }
  zsql_put(&g->answer, mixed, (size_t)size);
  zsql_wipe(once, sizeof once);
  return done;
}

/* Hide the password with the server's public key. */
static inline ZmStatus zm_encrypt_password(MYSQL *m, const char *key) {
  ZmLogin *g = m->login;
  const char *password = zm_password(m);
  ZsqlBuffer hidden = {0};
  zm_put_text(&hidden, password);
  for (size_t i = 0; i < hidden.size && g->seed_size; i++) {
    hidden.data[i] ^= g->seed[i % g->seed_size];
  }
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(key), ZSQL_ADDRESS(hidden.data),
                          (int64_t)hidden.size};
  void *secret = ZSQL_POINTER(void *, zm_host(ZM_OP_ENCRYPT, at));
  if (secret) {
    zsql_put(&g->answer, secret, (size_t)at[1]);
  }
  free(secret);
  zsql_drop(&hidden);
  return secret ? NET_ASYNC_COMPLETE
                : zm_plugin_failed(m, "The public key of the server cannot be used.");
}

/* Send the whole password: as it is on a safe connection, or else with a public key. */
static inline ZmStatus zm_whole_password(MYSQL *m, unsigned char request) {
  ZmLogin *g = m->login;
  const char *path = zm_text_of(m, MYSQL_SERVER_PUBLIC_KEY);
  if (m->link.secure || m->link.local) {
    zm_put_text(&g->answer, zm_password(m));
    return NET_ASYNC_COMPLETE;
  }
  if (!zm_public_key && path) {
    ZsqlBuffer file = {0};
    if (!zm_read_file(path, &file)) {
      zm_public_key = zm_copy(file.data, file.size);
    }
    zsql_drop(&file);
  }
  if (zm_public_key) {
    return zm_encrypt_password(m, zm_public_key);
  }
  if (m->settings[MYSQL_OPT_GET_SERVER_PUBLIC_KEY].flag) {
    zm_put_int(&g->answer, request, 1);
    return NET_ASYNC_COMPLETE;
  }
  return zm_plugin_failed(m, "Authentication requires secure connection.");
}

static inline ZmStatus zm_keep_key(MYSQL *m, const unsigned char *data, size_t size) {
  free(zm_public_key);
  zm_public_key = zm_copy(data, size);
  return zm_public_key ? zm_encrypt_password(m, zm_public_key) : zm_refuse(m, 2008);
}

/* Sign the server's challenge with a key that comes from the password. */
static inline ZmStatus zm_parsec(MYSQL *m, const unsigned char *data, size_t size) {
  ZmLogin *g = m->login;
  unsigned char seed[32], secret[64], message[64], signature[64], key[32];
  if (size < 2 || size > 2 + 64 || data[0] != 'P' || data[1] > 3 ||
      g->seed_size != 32) {
    return zm_plugin_failed(m, "The server's request is not valid.");
  }
  zm_pbkdf2(zm_password(m), data + 2, size - 2, (uint32_t)1024 << data[1], seed);
  zx_sha512_bytes(seed, sizeof seed, secret);
  memcpy(message, g->seed, 32);
  if (getrandom(message + 32, 32, 0) != 32) {
    return zm_plugin_failed(m, "There are no random numbers.");
  }
  zm_sign(secret, message, sizeof message, signature, key);
  zsql_put(&g->answer, message + 32, 32);
  zsql_put(&g->answer, signature, sizeof signature);
  memcpy(g->proof, data, size);
  memcpy(g->proof + size, key, sizeof key);
  g->proof_size = size + sizeof key;
  zsql_wipe(seed, sizeof seed);
  zsql_wipe(secret, sizeof secret);
  return NET_ASYNC_COMPLETE;
}

/* Answer the server with a built-in plugin. The first answer needs only the seed. */
static inline ZmStatus zm_answer(MYSQL *m, bool first, const unsigned char *data,
                                 size_t size) {
  ZmLogin *g = m->login;
  const struct st_mysql_client_plugin *p =
      zm_find_plugin(g->plugin, MYSQL_CLIENT_AUTHENTICATION_PLUGIN);
  const char *password = zm_password(m);
  unsigned char secret[64], signature[64];
  char *question, *typed;
  int64_t at[ZM_SLOTS] = {0};
  ZmStatus status = NET_ASYNC_COMPLETE;
  g->answer.size = 0;
  g->answers = true;
  switch (p - zm_built_in) {
  case ZM_NATIVE_PASSWORD:
    if (!first) {
      return zm_lost(m, 2027);
    }
    if (*password && !zm_scramble(g, 20, password)) {
      return zm_refuse(m, 2008);
    }
    break;
  case ZM_CACHING_SHA2:
    if (first) {
      if (*password && !zm_scramble(g, 32, password)) {
        return zm_refuse(m, 2008);
      }
    } else if (size == 1 && data[0] == 3) {
      /* The server knows the password already. */
      g->answers = false;
    } else if (size == 1 && data[0] == 4) {
      status = zm_whole_password(m, 2);
    } else {
      status = zm_keep_key(m, data, size);
    }
    break;
  case ZM_SHA256:
    if (first && *password) {
      status = zm_whole_password(m, 1);
    } else if (first) {
      zm_put_int(&g->answer, 0, 1);
    } else {
      status = zm_keep_key(m, data, size);
    }
    break;
  case ZM_CLEAR:
    zm_put_text(&g->answer, password);
    break;
  case ZM_ED25519:
    if (!first || g->seed_size != 32) {
      return zm_lost(m, 2027);
    }
    zx_sha512_bytes((const uint8_t *)password, strlen(password), secret);
    zm_sign(secret, g->seed, 32, signature, g->proof);
    g->proof_size = 32;
    zsql_put(&g->answer, signature, sizeof signature);
    zsql_wipe(secret, sizeof secret);
    break;
  case ZM_PARSEC:
    /* An empty packet asks for the salt. */
    status = first ? NET_ASYNC_COMPLETE : zm_parsec(m, data, size);
    break;
  case ZM_DIALOG:
    /* The password answers the first question. The user answers the others. */
    if (first) {
      zm_put_text(&g->answer, password);
      break;
    }
    question = size ? zm_copy(data + 1, size - 1) : NULL;
    at[0] = ZSQL_ADDRESS(question);
    typed = ZSQL_POINTER(char *, zm_host(ZM_OP_PASSWORD, at));
    zm_put_text(&g->answer, typed);
    zm_forget(&typed);
    free(question);
    break;
  default:
    return zm_plugin_failed(m, "The plugin is gone.");
  }
  return status == NET_ASYNC_COMPLETE && g->answer.failed ? zm_refuse(m, 2008) : status;
}

/* ---- the first packets ---- */

static inline ZmStatus zm_read_greeting(MYSQL *m) {
  ZmLogin *g = m->login;
  ZmReader *r = &m->link.packet;
  unsigned char seed[8] = {0};
  if (zm_first(m) == 255) {
    return zm_server_error(m);
  }
  m->protocol_version = (unsigned int)zm_int(r, 1);
  if (m->protocol_version != 10) {
    zm_lost(m, 2007);
    zm_fail_as(m, 2007, zm_error_text(2007), m->protocol_version, 10);
    return NET_ASYNC_ERROR;
  }
  const char *version = zm_text(r);
  /* MariaDB 10 writes this in front of its own version for old replicas. */
  if (!strncmp(version, "5.5.5-", 6)) {
    version += 6;
  }
  m->thread_id = (unsigned long)zm_int(r, 4);
  const unsigned char *part = zm_take(r, 8);
  if (part) {
    memcpy(seed, part, 8);
  }
  zm_int(r, 1);
  m->server_capabilities = (unsigned long)zm_int(r, 2);
  zm_int(r, 1);
  m->server_status = (unsigned int)zm_int(r, 2);
  m->server_capabilities |= (unsigned long)zm_int(r, 2) << 16;
  size_t size = (size_t)zm_int(r, 1);
  zm_take(r, 6);
  m->extended_capabilities = (unsigned long)zm_int(r, 4);
  m->mariadb = !(m->server_capabilities & CLIENT_LONG_PASSWORD);
  if (!m->mariadb) {
    m->extended_capabilities = 0;
    m->mariadb = strstr(version, "MariaDB") != NULL;
  }
  const unsigned long needed = CLIENT_PROTOCOL_41 | CLIENT_SECURE_CONNECTION;
  size = size > 8 + 12 ? size - 8 : 13;
  size = size > zm_left(r) ? zm_left(r) : size;
  part = zm_take(r, size);
  if (r->bad || size < 12 || (m->server_capabilities & needed) != needed) {
    return zm_lost(m, 2012);
  }
  /* The last byte is zero and does not belong to the seed. */
  size -= part[size - 1] ? 0 : 1;
  size = size > sizeof g->seed - 8 ? sizeof g->seed - 8 : size;
  memcpy(g->seed, seed, 8);
  memcpy(g->seed + 8, part, size);
  g->seed_size = g->greeting_size = 8 + size;
  memcpy(g->greeting, g->seed, g->seed_size);
  g->offered[0] = 0;
  if (m->server_capabilities & CLIENT_PLUGIN_AUTH) {
    size = zm_left(r) < sizeof g->offered - 1 ? zm_left(r) : sizeof g->offered - 1;
    memcpy(g->offered, r->at, size);
    g->offered[size] = 0;
  }
  return zm_keep(&m->server_version, version) ? NET_ASYNC_COMPLETE : zm_refuse(m, 2008);
}

/* Find the first algorithm of a list such as "zstd,uncompressed" that the server has.
 * Its capability goes to FLAG. False if there is none or if the list has other words.
 */
static inline bool zm_choose_compression(const MYSQL *m, const char *list,
                                         unsigned long *flag) {
  static const char *const names[] = {"zlib", "zstd", "uncompressed"};
  static const unsigned long flags[] = {CLIENT_COMPRESS,
                                        CLIENT_ZSTD_COMPRESSION_ALGORITHM, 0};
  bool found = false;
  for (int count = 0; count < 3; count++) {
    size_t size = strcspn(list, ",");
    char name[16] = "";
    int i = 0;
    if (size < sizeof name) {
      memcpy(name, list, size);
    }
    while (i < 3 && !zm_same(name, names[i])) {
      i++;
    }
    if (i == 3) {
      return false;
    }
    if (!found && (m->server_capabilities & flags[i]) == flags[i]) {
      found = true;
      *flag = flags[i];
    }
    if (!list[size]) {
      return found;
    }
    list += size + 1;
  }
  return false;
}

/* Choose what the connection can do, from what both sides can. */
static inline ZmStatus zm_choose_features(MYSQL *m) {
  const ZmLogin *g = m->login;
  const char *algorithms = zm_text_of(m, MYSQL_OPT_COMPRESSION_ALGORITHMS);
  unsigned long flags = CLIENT_LONG_PASSWORD | CLIENT_LONG_FLAG | CLIENT_PROTOCOL_41 |
                        CLIENT_TRANSACTIONS | CLIENT_SECURE_CONNECTION |
                        CLIENT_MULTI_RESULTS | CLIENT_PS_MULTI_RESULTS |
                        CLIENT_PLUGIN_AUTH | CLIENT_CONNECT_ATTRS |
                        CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA | CLIENT_SESSION_TRACK |
                        CLIENT_DEPRECATE_EOF | CLIENT_QUERY_ATTRIBUTES |
                        CLIENT_MULTI_FACTOR_AUTHENTICATION;
  flags |= g->flags & (CLIENT_FOUND_ROWS | CLIENT_NO_SCHEMA | CLIENT_ODBC |
                       CLIENT_IGNORE_SPACE | CLIENT_INTERACTIVE |
                       CLIENT_MULTI_STATEMENTS | CLIENT_OPTIONAL_RESULTSET_METADATA |
                       CLIENT_CAN_HANDLE_EXPIRED_PASSWORDS | CLIENT_LOCAL_FILES);
  if (g->db && *g->db) {
    flags |= CLIENT_CONNECT_WITH_DB;
  }
  if (m->settings[MYSQL_OPT_LOCAL_INFILE].number ||
      zm_text_of(m, MYSQL_OPT_LOAD_DATA_LOCAL_DIR)) {
    flags |= CLIENT_LOCAL_FILES;
  }
  if (m->settings[MYSQL_OPT_CAN_HANDLE_EXPIRED_PASSWORDS].flag) {
    flags |= CLIENT_CAN_HANDLE_EXPIRED_PASSWORDS;
  }
  if (m->settings[MYSQL_OPT_OPTIONAL_RESULTSET_METADATA].flag) {
    flags |= CLIENT_OPTIONAL_RESULTSET_METADATA;
  }
  if (m->settings[MARIADB_OPT_FOUND_ROWS].flag) {
    flags |= CLIENT_FOUND_ROWS;
  }
  if (m->settings[MARIADB_OPT_MULTI_STATEMENTS].flag) {
    flags |= CLIENT_MULTI_STATEMENTS;
  }
  if (m->settings[MYSQL_OPT_COMPRESS].flag || (g->flags & CLIENT_COMPRESS)) {
    algorithms = algorithms ? algorithms : "zlib,zstd,uncompressed";
  }
  unsigned long compression = 0;
  if (algorithms && !zm_choose_compression(m, algorithms, &compression)) {
    return zm_refuse(m, 2066);
  }
  flags |= compression;
  m->client_flag = flags & m->server_capabilities;
  m->extended_capabilities &= ZM_MARIADB_PROGRESS | ZM_MARIADB_BULK |
                              ZM_MARIADB_METADATA | ZM_MARIADB_CACHE_METADATA |
                              ZM_MARIADB_BULK_RESULTS;
  if (!m->progress) {
    m->extended_capabilities &= ~(unsigned long)ZM_MARIADB_PROGRESS;
  }
  return NET_ASYNC_COMPLETE;
}

/* The part that the request for TLS and the login have in common. */
static inline ZsqlBuffer *zm_put_features(MYSQL *m) {
  ZsqlBuffer *b = zm_compose(m);
  zm_put_int(b, m->client_flag, 4);
  zm_put_int(b, zm_largest(m), 4);
  zm_put_int(b, m->charset->number, 1);
  zm_put_zeros(b, 19);
  zm_put_int(b, m->extended_capabilities, 4);
  return b;
}

static inline void zm_put_attributes(MYSQL *m, ZsqlBuffer *b) {
  char *process = zm_about(ZM_ABOUT_PROCESS);
  const char *own[] = {"_client_name",   "ziran-mysql", "_client_version",
                       LIBMYSQL_VERSION, "_pid",        process ? process : ""};
  ZsqlBuffer all = {0};
  for (size_t i = 0; i < sizeof own / sizeof *own; i++) {
    zm_put_bytes(&all, own[i], strlen(own[i]));
  }
  for (const ZmListed *l = m->listed; l; l = l->next) {
    if (l->option == MYSQL_OPT_CONNECT_ATTR_ADD) {
      zm_put_bytes(&all, l->text, strlen(l->text));
      zm_put_bytes(&all, l->value, strlen(l->value));
    }
  }
  zm_put_bytes(b, all.data, all.size);
  b->failed = b->failed || all.failed;
  zsql_drop(&all);
  free(process);
}

/* Compose the packet with an answer of the plugin. The first one also has the user. */
static inline void zm_put_answer(MYSQL *m, const void *data, size_t size) {
  ZmLogin *g = m->login;
  if (g->introduced) {
    zsql_put(zm_compose(m), data, size);
    return;
  }
  g->introduced = true;
  ZsqlBuffer *b = g->changing ? zm_command(m, 17) : zm_put_features(m);
  zm_put_text(b, g->user);
  if (!g->changing && (m->client_flag & CLIENT_PLUGIN_AUTH_LENENC_CLIENT_DATA)) {
    zm_put_bytes(b, data, size);
  } else {
    size = size > 255 ? 255 : size;
    zm_put_int(b, size, 1);
    zsql_put(b, data, size);
  }
  if (g->changing || (m->client_flag & CLIENT_CONNECT_WITH_DB)) {
    zm_put_text(b, g->db);
  }
  if (g->changing) {
    zm_put_int(b, m->charset->number, 2);
  }
  if (m->client_flag & CLIENT_PLUGIN_AUTH) {
    zm_put_text(b, g->plugin);
  }
  if (m->client_flag & CLIENT_CONNECT_ATTRS) {
    zm_put_attributes(m, b);
  }
  if (!g->changing && (m->client_flag & CLIENT_ZSTD_COMPRESSION_ALGORITHM)) {
    zm_put_int(b, (uint64_t)m->link.level, 1);
  }
}

/* ---- plugins of the program ---- */

static MYSQL *zm_vio_client;

static inline ZmStatus zm_vio_receive(MYSQL_PLUGIN_VIO *vio, unsigned char **buf,
                                      int *result) {
  MYSQL *m = zm_vio_client;
  ZmLogin *g = m->login;
  ZmPlugin *p = (ZmPlugin *)(void *)((char *)vio - offsetof(ZmPlugin, vio));
  const unsigned char *data = g->seed;
  size_t size = g->seed_size;
  *result = -1;
  if (!g->offers) {
    if (!g->introduced) {
      /* A plugin that reads first has nothing to say yet. */
      zm_put_answer(m, "", 0);
    }
    if (m->link.packed ? m->link.sent < m->link.out.size : m->link.out.size > 0) {
      ZmStatus status = zm_send(m);
      if (status != NET_ASYNC_COMPLETE) {
        return status;
      }
    }
    ZmStatus status = zm_receive(m);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
    if (zm_first(m) == 255) {
      return zm_server_error(m);
    }
    data = m->link.packet.at;
    size = zm_left(&m->link.packet);
    if (size && data[0] == 1) {
      data++;
      size--;
    }
  }
  g->offers = false;
  free(p->packet);
  *buf = p->packet = (unsigned char *)zm_copy(data, size);
  *result = p->packet ? (int)size : -1;
  return p->packet ? NET_ASYNC_COMPLETE : NET_ASYNC_ERROR;
}

static inline ZmStatus zm_vio_send(const unsigned char *packet, int size,
                                   bool *composed) {
  MYSQL *m = zm_vio_client;
  if (!*composed) {
    zm_put_answer(m, packet, size > 0 ? (size_t)size : 0);
    *composed = true;
  }
  ZmStatus status = zm_send(m);
  *composed = status == NET_ASYNC_NOT_READY;
  return status;
}

static inline int zm_vio_read(MYSQL_PLUGIN_VIO *vio, unsigned char **buf) {
  int result;
  zm_vio_client->link.quick = false;
  zm_vio_receive(vio, buf, &result);
  return result;
}

static inline int zm_vio_write(MYSQL_PLUGIN_VIO *vio, const unsigned char *packet,
                               int size) {
  bool composed = false;
  (void)vio;
  zm_vio_client->link.quick = false;
  return zm_vio_send(packet, size, &composed) != NET_ASYNC_COMPLETE;
}

static inline enum net_async_status
zm_vio_read_nonblocking(MYSQL_PLUGIN_VIO *vio, unsigned char **buf, int *result) {
  return zm_vio_receive(vio, buf, result);
}

static inline enum net_async_status
zm_vio_write_nonblocking(MYSQL_PLUGIN_VIO *vio, const unsigned char *packet, int size,
                         int *result) {
  static bool composed;
  ZmStatus status = zm_vio_send(packet, size, &composed);
  (void)vio;
  *result = status == NET_ASYNC_ERROR;
  return status;
}

static inline void zm_vio_info(MYSQL_PLUGIN_VIO *vio,
                               struct MYSQL_PLUGIN_VIO_INFO *info) {
  const ZmLink *l = &zm_vio_client->link;
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket), ZM_PEER_DESCRIPTOR};
  (void)vio;
  info->protocol = l->local ? MYSQL_VIO_SOCKET : MYSQL_VIO_TCP;
  info->socket = (int)zm_host(ZM_OP_PEER, at);
}

/* Let a plugin of the program talk to the server. */
static inline ZmStatus zm_run_plugin(MYSQL *m) {
  ZmLogin *g = m->login;
  struct auth_plugin_t *auth = (struct auth_plugin_t *)g->custom;
  ZmPlugin *p = zm_plugins;
  bool quick = m->link.quick;
  ZmStatus status = NET_ASYNC_COMPLETE;
  while (p && p->plugin != g->custom) {
    p = p->next;
  }
  if (!p) {
    return zm_plugin_failed(m, "The plugin is gone.");
  }
  zm_vio_client = m;
  if (quick && auth->authenticate_user_nonblocking) {
    status = auth->authenticate_user_nonblocking(&p->vio, m, &g->custom_result);
  } else {
    g->custom_result = auth->authenticate_user(&p->vio, m);
  }
  m->link.quick = quick;
  if (status == NET_ASYNC_NOT_READY) {
    return status;
  }
  if (g->custom_result != CR_OK && g->custom_result != CR_OK_HANDSHAKE_COMPLETE) {
    if (!m->error_code) {
      zm_fail(m, g->custom_result > 0 ? (unsigned)g->custom_result : 2000);
    }
    return NET_ASYNC_ERROR;
  }
  g->finished = g->custom_result == CR_OK_HANDSHAKE_COMPLETE;
  if (!g->introduced) {
    /* It did not write, and the server still has to learn who the user is. */
    zm_put_answer(m, "", 0);
    return zm_send(m);
  }
  return NET_ASYNC_COMPLETE;
}

/* ---- TLS ---- */

static inline ZmStatus zm_tls_problem(MYSQL *m) {
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&m->link.socket)};
  zm_host(ZM_OP_PROBLEM, at);
  char *text = ZSQL_POINTER(char *, at[1]);
  ZmStatus status = zm_tls_failed(m, text ? text : "");
  free(text);
  return status;
}

static inline int zm_digit(char c) {
  c = zm_lower(c);
  return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

/* Whether a line has the fingerprint of the certificate: the hexadecimal SHA-1, SHA-256
 * or SHA-512 digest, with or without colons. */
static inline bool zm_is_fingerprint(const char *text, const unsigned char *der,
                                     size_t size) {
  unsigned char wanted[64], digest[64];
  size_t count = 0;
  for (; *text && *text != '\n' && *text != '\r'; text++) {
    if (*text == ':' || *text == ' ') {
      continue;
    }
    if (count >= 128 || zm_digit(*text) < 0) {
      return false;
    }
    wanted[count / 2] =
        (unsigned char)(count % 2 ? wanted[count / 2] * 16 + zm_digit(*text)
                                  : zm_digit(*text));
    count++;
  }
  if (count == 128) {
    zx_sha512_bytes(der, size, digest);
  } else if ((count != 40 && count != 64) ||
             !zm_digest((int)count / 2, der, size, NULL, 0, digest)) {
    return false;
  }
  return !memcmp(wanted, digest, count / 2);
}

static inline bool zm_has_fingerprint(MYSQL *m, const unsigned char *der, size_t size) {
  const char *one = zm_text_of(m, MARIADB_OPT_TLS_PEER_FP);
  const char *list = zm_text_of(m, MARIADB_OPT_TLS_PEER_FP_LIST);
  if (one && zm_is_fingerprint(one, der, size)) {
    return true;
  }
  ZsqlBuffer file = {0};
  bool found = false;
  if (list && !zm_read_file(list, &file)) {
    for (const char *line = (const char *)file.data; line && !found;
         line = strchr(line, '\n')) {
      line += *line == '\n';
      found = zm_is_fingerprint(line, der, size);
    }
  }
  zsql_drop(&file);
  return found;
}

/* Decide whether the certificate is good enough for what the program asked. */
static inline ZmStatus zm_judge(MYSQL *m) {
  ZmLogin *g = m->login;
  unsigned int mode = m->settings[MYSQL_OPT_SSL_MODE].number;
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&m->link.socket), ZM_PEER_CERTIFICATE};
  unsigned char *der = ZSQL_POINTER(unsigned char *, zm_host(ZM_OP_PEER, at));
  size_t size = (size_t)at[1];
  bool pinned = zm_text_of(m, MARIADB_OPT_TLS_PEER_FP) ||
                zm_text_of(m, MARIADB_OPT_TLS_PEER_FP_LIST);
  bool known = der && pinned && zm_has_fingerprint(m, der, size);
  if (der) {
    zm_digest(32, der, size, NULL, 0, g->certificate);
  }
  free(der);
  if (pinned) {
    return known ? NET_ASYNC_COMPLETE
                 : zm_tls_failed(m, "The fingerprint of the server's certificate is "
                                    "not the expected one");
  }
  bool strict = m->settings[MYSQL_OPT_SSL_VERIFY_SERVER_CERT].flag && !m->link.local;
  if (mode < SSL_MODE_VERIFY_CA && !strict) {
    return NET_ASYNC_COMPLETE;
  }
  int64_t trust[ZM_SLOTS] = {ZSQL_ADDRESS(&m->link.socket), ZM_PEER_TRUST};
  int64_t name[ZM_SLOTS] = {ZSQL_ADDRESS(&m->link.socket), ZM_PEER_NAME,
                            ZSQL_ADDRESS(g->host)};
  char *problem = ZSQL_POINTER(char *, zm_host(ZM_OP_PEER, trust));
  bool named = zm_host(ZM_OP_PEER, name) != 0;
  if (!problem && !named && (strict || mode == SSL_MODE_VERIFY_IDENTITY)) {
    static const char other[] = "The certificate is for another server name";
    problem = zm_copy(other, sizeof other - 1);
  }
  ZmStatus status = NET_ASYNC_COMPLETE;
  if (problem && strict && mode < SSL_MODE_VERIFY_CA && *zm_password(m)) {
    /* A server that knows the password can still prove itself at the end. */
    g->prove = true;
    snprintf(g->first_problem, sizeof g->first_problem, "%s", problem);
  } else if (problem) {
    status = zm_tls_failed(m, problem);
  }
  free(problem);
  return status;
}

static inline ZmStatus zm_handshake(MYSQL *m) {
  for (;;) {
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&m->link.socket)};
    if (!zm_host(ZM_OP_HANDSHAKE, at)) {
      return NET_ASYNC_COMPLETE;
    }
    if (at[0] == ZM_FAILED) {
      return zm_tls_problem(m);
    }
    ZmStatus status = zm_wait(m, at[0]);
    if (status != NET_ASYNC_COMPLETE) {
      return status;
    }
  }
}

static inline ZmStatus zm_encrypt(MYSQL *m) {
  ZmLink *l = &m->link;
  ZmLogin *g = m->login;
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket)};
  ZmSecure s;
  ZM_BEGIN(l->at_secure);
  zm_put_features(m);
  ZM_STEP(l->at_secure, zm_send(m));
  if (l->in.size != l->from) {
    /* Somebody put bytes in front of the encrypted ones. */
    ZM_LEAVE(l->at_secure, zm_lost(m, 2027));
  }
  memset(&s, 0, sizeof s);
  const char *name = zm_text_of(m, MYSQL_OPT_TLS_SNI_SERVERNAME);
  s.name = (uint64_t)ZSQL_ADDRESS(name ? name : l->local ? NULL : g->host);
  s.ca = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_SSL_CA));
  s.ca_path = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_SSL_CAPATH));
  s.cert = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_SSL_CERT));
  s.key = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_SSL_KEY));
  s.passphrase = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MARIADB_OPT_TLS_PASSPHRASE));
  s.crl = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_SSL_CRL));
  s.crl_path = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_SSL_CRLPATH));
  s.versions = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_TLS_VERSION));
  s.ciphers = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_SSL_CIPHER));
  s.suites = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_TLS_CIPHERSUITES));
  s.session = (uint64_t)ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_SSL_SESSION_DATA));
  at[1] = ZSQL_ADDRESS(&s);
  if (zm_host(ZM_OP_SECURE, at)) {
    l->at_secure = 0;
    return zm_tls_problem(m);
  }
  l->secure = true;
  ZM_STEP(l->at_secure, zm_handshake(m));
  ZM_END(l->at_secure);
}

/* ---- login ---- */

/* Take the server's proof out of the last packet of the login. */
static inline ZmStatus zm_check_proof(MYSQL *m) {
  ZmLogin *g = m->login;
  unsigned char known[128 + 64], wanted[32];
  size_t have = g->proof_size + g->greeting_size;
  ZmReader r = m->link.packet;
  size_t size = 0;
  zm_take(&r, 1);
  zm_length(&r, NULL);
  zm_length(&r, NULL);
  zm_take(&r, 4);
  const unsigned char *info = zm_left(&r) ? zm_bytes(&r, &size) : NULL;
  if (g->prove) {
    memcpy(known, g->proof, g->proof_size);
    memcpy(known + g->proof_size, g->greeting, g->greeting_size);
    bool same = info && size == 1 + 64 && info[0] == 1 && g->proof_size &&
                zm_digest(32, known, have, g->certificate, 32, wanted);
    for (int i = 0; same && i < 32; i++) {
      same = zm_digit((char)info[1 + 2 * i]) * 16 + zm_digit((char)info[2 + 2 * i]) ==
             wanted[i];
    }
    if (!same) {
      return zm_tls_failed(m, g->first_problem);
    }
  }
  return NET_ASYNC_COMPLETE;
}

/* Read a request to use another plugin. */
static inline ZmStatus zm_switch_plugin(MYSQL *m) {
  ZmLogin *g = m->login;
  ZmReader *r = &m->link.packet;
  zm_take(r, 1);
  const char *name = zm_left(r) ? zm_text(r) : "mysql_old_password";
  if (r->bad) {
    return zm_lost(m, 2027);
  }
  size_t size = zm_left(r);
  /* A seed can end with a zero byte that does not belong to it. */
  if (size && (size == 21 || size == 33) && !r->at[size - 1]) {
    size--;
  }
  size = size > sizeof g->seed ? sizeof g->seed : size;
  memcpy(g->seed, r->at, size);
  g->seed_size = size;
  g->offers = true;
  /* This can end the connection, and with it the packet. */
  return zm_use_plugin(m, name);
}

/* Whether the server wants another password after the present one. */
static inline bool zm_next_factor(const MYSQL *m) {
  return zm_first(m) == 2 && (m->client_flag & CLIENT_MULTI_FACTOR_AUTHENTICATION);
}

/* Tell the server who the user is, and answer until it is satisfied. */
static inline ZmStatus zm_sign_in(MYSQL *m) {
  ZmLink *l = &m->link;
  ZmLogin *g = m->login;
  const char *name = zm_text_of(m, MYSQL_DEFAULT_AUTH);
  const unsigned char *data;
  size_t size;
  ZM_BEGIN(l->at_login);
  g->factor = 1;
  g->introduced = g->finished = false;
  g->offers = !name || !strcmp(name, g->offered);
  name = name ? name : g->offered;
  if (!zm_find_plugin(name, MYSQL_CLIENT_AUTHENTICATION_PLUGIN)) {
    name = m->mariadb ? "mysql_native_password" : "caching_sha2_password";
  }
  if (zm_use_plugin(m, name) != NET_ASYNC_COMPLETE) {
    l->at_login = 0;
    return NET_ASYNC_ERROR;
  }
  for (;;) {
    if (g->custom) {
      ZM_STEP(l->at_login, zm_run_plugin(m));
    } else {
      if (zm_answer(m, true, NULL, 0) != NET_ASYNC_COMPLETE) {
        l->at_login = 0;
        return NET_ASYNC_ERROR;
      }
      zm_put_answer(m, g->answer.data, g->answer.size);
      ZM_STEP(l->at_login, zm_send(m));
    }
    for (;;) {
      if (!g->finished) {
        ZM_STEP(l->at_login, zm_receive(m));
      }
      g->finished = false;
      if (zm_first(m) == 0 || zm_first(m) == 254 || zm_next_factor(m)) {
        break;
      }
      if (zm_first(m) == 255 || g->custom) {
        l->at_login = 0;
        return zm_first(m) == 255 ? zm_server_error(m) : zm_lost(m, 2027);
      }
      data = l->packet.at;
      size = zm_left(&l->packet);
      if (size && data[0] == 1) {
        data++;
        size--;
      }
      if (zm_answer(m, false, data, size) != NET_ASYNC_COMPLETE) {
        l->at_login = 0;
        return NET_ASYNC_ERROR;
      }
      if (g->answers) {
        zm_put_answer(m, g->answer.data, g->answer.size);
        ZM_STEP(l->at_login, zm_send(m));
      }
    }
    if (zm_first(m) == 0) {
      break;
    }
    g->factor += zm_next_factor(m);
    if (zm_switch_plugin(m) != NET_ASYNC_COMPLETE) {
      l->at_login = 0;
      return NET_ASYNC_ERROR;
    }
  }
  if (zm_check_proof(m) != NET_ASYNC_COMPLETE || zm_finish(m, false)) {
    l->at_login = 0;
    return NET_ASYNC_ERROR;
  }
  free(m->info);
  m->info = NULL;
  ZM_END(l->at_login);
}
#endif
