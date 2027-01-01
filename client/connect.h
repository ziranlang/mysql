#ifndef ZIRAN_MYSQL_CONNECT_H
#define ZIRAN_MYSQL_CONNECT_H

/* Open, change and close connections. */
#include "login.h"
#include "query.h"

/* The statements of a connection do not work after FUNCTION. */
static inline void zm_detach_statements(MYSQL *m, const char *function);

/* ---- one address ---- */

static inline ZmStatus zm_unreachable(MYSQL *m, int64_t number) {
  const ZmLogin *g = m->login;
  bool local = m->link.local;
  zm_disconnect(m);
  if (local) {
    zm_fail_as(m, 2002, zm_error_text(2002), g->socket, (int)number);
  } else if (number < 0) {
    /* The name of the host has no address. */
    zm_fail_as(m, 2005, zm_error_text(2005), g->host, (int)number);
  } else {
    zm_fail_as(m, 2003, zm_error_text(2003), g->host, g->port, (int)number);
  }
  return NET_ASYNC_ERROR;
}

/* Whether the connection has to use TLS. FORCED is set if it cannot go on without. */
static inline bool zm_wants_tls(MYSQL *m, bool *forced) {
  unsigned int mode = m->settings[MYSQL_OPT_SSL_MODE].number;
  bool strict = m->settings[MYSQL_OPT_SSL_VERIFY_SERVER_CERT].flag && !m->link.local;
  *forced = mode >= SSL_MODE_REQUIRED || strict ||
            m->settings[MYSQL_OPT_SSL_ENFORCE].flag ||
            zm_text_of(m, MARIADB_OPT_TLS_PEER_FP) ||
            zm_text_of(m, MARIADB_OPT_TLS_PEER_FP_LIST);
  return *forced || (mode != SSL_MODE_DISABLED && !m->link.local);
}

/* Connect to the present address and sign in. */
static inline ZmStatus zm_open(MYSQL *m) {
  ZmLink *l = &m->link;
  ZmLogin *g = m->login;
  int64_t result = 0;
  bool forced;
  ZmStatus status;
  ZM_BEGIN(l->at_try);
  l->connecting = CONNECT_STAGE_NET_BEGIN_CONNECT;
  {
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket),
                            g->socket ? ZM_KIND_UNIX : ZM_KIND_TCP,
                            ZSQL_ADDRESS(g->socket ? g->socket : g->host), g->port,
                            ZSQL_ADDRESS(zm_text_of(m, MYSQL_OPT_BIND))};
    result = zm_host(ZM_OP_CONNECT, at);
  }
  l->open = true;
  l->local = g->socket != NULL;
  l->connecting = CONNECT_STAGE_NET_WAIT_CONNECT;
  while (result == ZM_WAIT_WRITE) {
    ZM_PLACE(l->at_try);
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket)};
    result = zm_host(ZM_OP_CONNECTED, at);
    status = result == ZM_WAIT_WRITE ? zm_wait(m, ZM_WAIT_WRITE) : NET_ASYNC_COMPLETE;
    if (status == NET_ASYNC_NOT_READY) {
      return status;
    }
    if (status != NET_ASYNC_COMPLETE) {
      ZM_LEAVE(l->at_try, zm_unreachable(m, ETIMEDOUT));
    }
  }
  if (result) {
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket)};
    zm_host(ZM_OP_PROBLEM, at);
    free(ZSQL_POINTER(char *, at[1]));
    ZM_LEAVE(l->at_try, zm_unreachable(m, at[0]));
  }
  if (m->proxy) {
    unsigned char *to = zsql_room(zm_compose(m), m->proxy_size);
    if (!to) {
      ZM_LEAVE(l->at_try, zm_refuse(m, 2008));
    }
    memcpy(l->out.data, m->proxy, m->proxy_size);
    l->out.size = m->proxy_size;
    l->packed = true;
    ZM_STEP(l->at_try, zm_send(m));
  }
  l->connecting = CONNECT_STAGE_READ_GREETING;
  l->stage = "reading initial communication packet";
  ZM_STEP(l->at_try, zm_receive(m));
  if (zm_read_greeting(m) != NET_ASYNC_COMPLETE) {
    ZM_LEAVE(l->at_try, NET_ASYNC_ERROR);
  }
  if (zm_choose_features(m) != NET_ASYNC_COMPLETE) {
    ZM_LEAVE(l->at_try, NET_ASYNC_ERROR);
  }
  if (zm_wants_tls(m, &forced)) {
    if (m->server_capabilities & CLIENT_SSL) {
      m->client_flag |= CLIENT_SSL;
      l->connecting = CONNECT_STAGE_ESTABLISH_SSL;
      ZM_STEP(l->at_try, zm_encrypt(m));
      if (zm_judge(m) != NET_ASYNC_COMPLETE) {
        ZM_LEAVE(l->at_try, NET_ASYNC_ERROR);
      }
    } else if (forced) {
      ZM_LEAVE(l->at_try,
               zm_tls_failed(m, "SSL is required but the server doesn't support it"));
    }
  }
  l->connecting = CONNECT_STAGE_AUTHENTICATE;
  l->stage = "reading authorization packet";
  ZM_STEP(l->at_try, zm_sign_in(m));
  l->compression = m->client_flag & CLIENT_COMPRESS                     ? ZM_ZLIB
                   : m->client_flag & CLIENT_ZSTD_COMPRESSION_ALGORITHM ? ZM_ZSTD
                                                                        : ZM_PLAIN;
  ZM_END(l->at_try);
}

/* ---- all addresses ---- */

/* Take the next of the hosts in a list such as "one:3307,[::1]:3306,two". */
static inline bool zm_next_host(ZmLogin *g) {
  const char *at = g->others ? g->others + g->others_from : "";
  at += strspn(at, ", ");
  size_t size = strcspn(at, ", ");
  if (!size) {
    return false;
  }
  char *host = zm_copy(at, size);
  if (!host) {
    return false;
  }
  g->others_from = (size_t)(at - g->others) + size;
  char *colon = strrchr(host, ':'), *bracket = strrchr(host, ']');
  if (colon && (bracket ? colon == bracket + 1 : strchr(host, ':') == colon)) {
    g->port = (unsigned int)strtoul(colon + 1, NULL, 10);
    *colon = 0;
  }
  if (*host == '[' && bracket) {
    *bracket = 0;
    memmove(host, host + 1, strlen(host));
  }
  free(g->host);
  g->host = host;
  return true;
}

/* Run the statements that the program wants after each login. */
static inline ZmStatus zm_run_first(MYSQL *m) {
  ZmLink *l = &m->link;
  ZM_BEGIN(l->at_first);
  m->first = m->listed;
  for (; m->first; m->first = m->first->next) {
    if (m->first->option == MYSQL_INIT_COMMAND) {
      zm_put_query(m, NULL, m->first->text, (unsigned long)strlen(m->first->text));
      ZM_STEP(l->at_first, zm_send(m));
      ZM_STEP(l->at_first, zm_read_answer(m));
      ZM_STEP(l->at_first, zm_skip_results(m));
    }
  }
  ZM_END(l->at_first);
}

static inline void zm_begin_deadline(MYSQL *m) {
  unsigned int seconds = m->settings[MYSQL_OPT_CONNECT_TIMEOUT].number;
  m->link.deadline = seconds ? zm_now() + seconds * 1000LL : 0;
}

/* Tell the program what the connection uses. */
static inline bool zm_publish(MYSQL *m) {
  const ZmLogin *g = m->login;
  char text[320];
  snprintf(text, sizeof text,
           g->socket ? "Localhost via UNIX socket" : "%.255s via TCP/IP", g->host);
  m->port = g->socket ? 0 : g->port;
  return zm_keep(&m->host, g->host) && zm_keep(&m->user, g->user) &&
         zm_keep(&m->passwd, g->password) && zm_keep(&m->unix_socket, g->socket) &&
         zm_keep(&m->db, g->db) && zm_keep(&m->host_info, text);
}

/* Connect as the login of the connection says. */
static inline ZmStatus zm_connect(MYSQL *m) {
  ZmLink *l = &m->link;
  ZmLogin *g = m->login;
  ZmStatus status;
  ZM_BEGIN(l->at_connect);
  g->others_from = 0;
  if (g->others) {
    zm_next_host(g);
  }
  for (;;) {
    zm_disconnect(m);
    if (!zm_publish(m)) {
      ZM_LEAVE(l->at_connect, zm_refuse(m, 2008));
    }
    m->reused = g->changing = g->prove = false;
    zm_begin_deadline(m);
    ZM_PLACE(l->at_connect);
    status = zm_open(m);
    if (status == NET_ASYNC_NOT_READY) {
      return status;
    }
    if (status == NET_ASYNC_COMPLETE) {
      break;
    }
    /* Another host can be there when this one is not. */
    bool absent = !m->link.open && m->error_code >= 2000 && m->error_code != 2026 &&
                  m->error_code != 2059;
    if (!absent || !zm_next_host(g)) {
      zm_disconnect(m);
      l->stage = NULL;
      l->deadline = 0;
      ZM_LEAVE(l->at_connect, NET_ASYNC_ERROR);
    }
  }
  l->stage = NULL;
  l->deadline = 0;
  zm_clear(m);
  l->connecting = CONNECT_STAGE_PREP_INIT_COMMANDS;
  ZM_PLACE(l->at_connect);
  status = zm_run_first(m);
  if (status == NET_ASYNC_ERROR) {
    zm_disconnect(m);
  }
  if (status != NET_ASYNC_COMPLETE) {
    if (status == NET_ASYNC_ERROR) {
      l->at_connect = 0;
    }
    return status;
  }
  l->connecting = CONNECT_STAGE_COMPLETE;
  ZM_END(l->at_connect);
}

/* Whether the server ended the connection while nobody used it. */
static inline bool zm_is_gone(MYSQL *m) {
  ZmLink *l = &m->link;
  int64_t wait[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket), ZM_READABLE, 0};
  if (!zm_host(ZM_OP_WAIT, wait)) {
    return false;
  }
  unsigned char byte;
  int64_t read[ZM_SLOTS] = {ZSQL_ADDRESS(&l->socket), ZSQL_ADDRESS(&byte), 1};
  /* Nothing can arrive now but the reason for the end. */
  return zm_host(ZM_OP_READ, read) != ZM_WAIT_READ;
}

static inline ZmStatus zm_start(MYSQL *m) {
  ZmLink *l = &m->link;
  bool again = m->login && m->settings[MYSQL_OPT_RECONNECT].flag;
  if (!l->at_connect) {
    if (!zm_is_free(m)) {
      return NET_ASYNC_ERROR;
    }
    zm_clear(m);
    free(m->info);
    m->info = NULL;
    m->affected_rows = (uint64_t)-1;
    m->insert_id = 0;
    m->field_count = m->warning_count = 0;
    if (l->open && again && zm_is_gone(m)) {
      /* The program has to know that the first part of its transaction is lost. */
      if (m->server_status & SERVER_STATUS_IN_TRANS) {
        return zm_lost(m, 2013);
      }
      zm_disconnect(m);
    }
    if (l->open) {
      return NET_ASYNC_COMPLETE;
    }
    if (!again) {
      return zm_refuse(m, 2006);
    }
    zm_detach_statements(m, "mysql_real_connect");
  }
  return zm_connect(m);
}

/* ---- mysql_real_connect ---- */

static inline bool zm_own(char **to, const char *text) {
  return !text || zm_keep(to, text);
}

static inline const char *zm_or(const char *text, const char *other) {
  return text && *text ? text : other;
}

/* The socket of the server on this computer. */
static inline const char *zm_socket(MYSQL *m, const char *path) {
  static const char *const usual[] = {"/run/mysqld/mysqld.sock", "/tmp/mysql.sock",
                                      "/var/lib/mysql/mysql.sock"};
  path = zm_or(path, zm_text_of(m, MARIADB_OPT_UNIXSOCKET));
  path = zm_or(path, getenv("MYSQL_UNIX_PORT"));
  for (size_t i = 0; !path && i < sizeof usual / sizeof *usual; i++) {
    ZmHandle file;
    int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&file), ZSQL_ADDRESS(usual[i])};
    memset(&file, 0, sizeof file);
    /* A socket cannot be opened as a file, but one that is missing fails otherwise. */
    path = zm_host(ZM_OP_FILE_OPEN, at) == ENOENT ? NULL : usual[i];
    at[0] = ZSQL_ADDRESS(&file);
    zm_host(ZM_OP_FILE_CLOSE, at);
  }
  return path ? path : usual[0];
}

/* Keep what the connection needs, from the arguments, the options and the computer. */
static inline int zm_prepare(MYSQL *m, const char *host, const char *user,
                             const char *password, const char *db, unsigned int port,
                             const char *path, unsigned long flags) {
  if (m->link.open) {
    return zm_fail(m, 2058);
  }
  zm_clear(m);
  if (zm_option_files(m)) {
    return 1;
  }
  if (host && strchr(host, ';')) {
    if (zm_connection_string(m, host)) {
      return 1;
    }
    host = NULL;
  }
  ZmLogin *g = calloc(1, sizeof *g);
  if (!g) {
    return zm_fail(m, 2008);
  }
  zm_login_free(m->login);
  m->login = g;
  unsigned int kind = m->settings[MYSQL_OPT_PROTOCOL].number;
  host = zm_or(host, zm_text_of(m, MARIADB_OPT_HOST));
  bool local = kind == MYSQL_PROTOCOL_SOCKET || (kind == MYSQL_PROTOCOL_DEFAULT &&
                                                 (!host || !strcmp(host, "localhost")));
  if (kind > MYSQL_PROTOCOL_SOCKET) {
    return zm_fail(m, 2047);
  }
  const char *number = getenv("MYSQL_TCP_PORT");
  port = port ? port : m->settings[MARIADB_OPT_PORT].number;
  port = port ? port : number ? (unsigned int)strtoul(number, NULL, 10) : 0;
  char *account = zm_about(ZM_ABOUT_USER);
  user = zm_or(user, zm_text_of(m, MARIADB_OPT_USER));
  password = zm_or(password, zm_text_of(m, MARIADB_OPT_PASSWORD));
  db = zm_or(db, zm_text_of(m, MARIADB_OPT_SCHEMA));
  g->port = port ? port : MYSQL_PORT;
  g->flags = flags;
  bool kept = zm_own(&g->host, host ? host : "localhost") &&
              zm_own(&g->user, user      ? user
                               : account ? account
                                         : "") &&
              zm_own(&g->password, password) && zm_own(&g->db, db) &&
              zm_own(&g->socket, local ? zm_socket(m, path) : NULL) &&
              zm_own(&g->others, !local && strpbrk(g->host, ",") ? g->host : NULL);
  free(account);
  if (!kept) {
    return zm_fail(m, 2008);
  }
  if (flags & CLIENT_SSL_VERIFY_SERVER_CERT) {
    m->settings[MYSQL_OPT_SSL_VERIFY_SERVER_CERT].flag = true;
  }
  unsigned int level = m->settings[MYSQL_OPT_ZSTD_COMPRESSION_LEVEL].number;
  m->link.level = level && level <= 22 ? (int)level : 3;
  const char *charset = zm_text_of(m, MYSQL_SET_CHARSET_NAME);
  if (charset || !m->charset) {
    return zm_choose_charset(m, zm_or(charset, "utf8mb4"));
  }
  return 0;
}

/* Go on with a connection that zm_prepare began. */
static inline ZmStatus zm_go_on(MYSQL *m) {
  ZmStatus status = zm_connect(m);
  if (status == NET_ASYNC_ERROR) {
    zm_login_free(m->login);
    m->login = NULL;
  }
  return status;
}

static inline MYSQL *mysql_real_connect(MYSQL *m, const char *host, const char *user,
                                        const char *password, const char *db,
                                        unsigned int port, const char *path,
                                        unsigned long flags) {
  zm_block(m);
  if (!(m->link.tracked && m->link.at_connect) &&
      zm_prepare(m, host, user, password, db, port, path, flags)) {
    return NULL;
  }
  return zm_go_on(m) == NET_ASYNC_COMPLETE ? m : NULL;
}

static inline enum net_async_status
mysql_real_connect_nonblocking(MYSQL *m, const char *host, const char *user,
                               const char *password, const char *db, unsigned int port,
                               const char *path, unsigned long flags) {
  if (!m->link.at_connect) {
    if (zm_prepare(m, host, user, password, db, port, path, flags)) {
      return NET_ASYNC_ERROR;
    }
  }
  m->link.quick = true;
  return zm_go_on(m);
}

static inline enum connect_stage mysql_get_connect_nonblocking_stage(MYSQL *m) {
  int stage = m->link.connecting;
  return stage ? (enum connect_stage)stage : CONNECT_STAGE_NOT_STARTED;
}

/* ---- servers that the DNS knows ---- */

typedef struct {
  unsigned int priority, weight, port;
  char host[256];
} ZmService;

/* Choose the next server: the lowest priority first, and among equal ones a random one,
 * where a higher weight makes a server more likely. */
static inline size_t zm_choose_service(const ZmService *all, size_t count) {
  unsigned int lowest = all[0].priority;
  uint64_t total = 0;
  uint32_t number = 0;
  for (size_t i = 1; i < count; i++) {
    lowest = all[i].priority < lowest ? all[i].priority : lowest;
  }
  for (size_t i = 0; i < count; i++) {
    total += all[i].priority == lowest ? all[i].weight + 1 : 0;
  }
  getrandom(&number, sizeof number, 0);
  uint64_t left = number % total;
  for (size_t i = 0; i < count; i++) {
    if (all[i].priority == lowest) {
      if (left <= all[i].weight) {
        return i;
      }
      left -= all[i].weight + 1;
    }
  }
  return 0;
}

static inline MYSQL *mysql_real_connect_dns_srv(MYSQL *m, const char *name,
                                                const char *user, const char *password,
                                                const char *db, unsigned long flags) {
  enum { MOST = 64 };

  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(name)};
  char *lines = name ? ZSQL_POINTER(char *, zm_host(ZM_OP_SERVICE, at)) : NULL;
  ZmService *all = calloc(MOST, sizeof *all);
  ZsqlBuffer hosts = {0};
  size_t count = 0;
  for (char *line = lines; all && line && *line && count < MOST;) {
    ZmService *s = &all[count];
    char *end = strchr(line, '\n');
    s->priority = (unsigned int)strtoul(line, &line, 10);
    s->weight = (unsigned int)strtoul(line, &line, 10);
    s->port = (unsigned int)strtoul(line, &line, 10);
    line += *line == ' ';
    size_t size = end ? (size_t)(end - line) : strlen(line);
    if (size && size < sizeof s->host) {
      memcpy(s->host, line, size);
      s->host[size] = 0;
      count++;
    }
    line = end ? end + 1 : line + size;
  }
  free(lines);
  while (count) {
    size_t i = zm_choose_service(all, count);
    char text[300];
    int size = snprintf(text, sizeof text, "%s:%u,", all[i].host, all[i].port);
    zsql_put(&hosts, text, (size_t)size);
    all[i] = all[--count];
  }
  free(all);
  zm_put_int(&hosts, 0, 1);
  MYSQL *result = NULL;
  if (hosts.failed) {
    zm_fail(m, 2008);
  } else if (hosts.size < 2) {
    zm_fail_as(m, 2070, zm_error_text(2070), 0);
  } else {
    result = mysql_real_connect(m, (const char *)hosts.data, user, password, db, 0,
                                NULL, flags);
  }
  zsql_drop(&hosts);
  return result;
}

/* ---- another user ---- */

/* Begin a login that takes the place of the present one if it succeeds. */
static inline bool zm_change_login(MYSQL *m, const char *user, const char *password,
                                   const char *db) {
  ZmLogin *before = m->login, *g = calloc(1, sizeof *g);
  if (!g || !zm_own(&g->host, before->host) || !zm_own(&g->socket, before->socket) ||
      !zm_own(&g->others, before->others) || !zm_own(&g->user, user ? user : "") ||
      !zm_own(&g->password, password) || !zm_own(&g->db, db)) {
    zm_login_free(g);
    return zm_fail(m, 2008);
  }
  g->port = before->port;
  g->flags = before->flags;
  memcpy(g->seed, before->seed, sizeof g->seed);
  g->seed_size = before->seed_size;
  memcpy(g->offered, before->plugin, sizeof g->offered);
  g->changing = true;
  g->before = before;
  m->login = g;
  zm_detach_statements(m, "mysql_change_user");
  return false;
}

static inline bool mysql_change_user(MYSQL *m, const char *user, const char *password,
                                     const char *db) {
  zm_block(m);
  if (!m->login || !m->login->before) {
    if (zm_start(m) != NET_ASYNC_COMPLETE || zm_change_login(m, user, password, db)) {
      return true;
    }
  }
  ZmLogin *g = m->login, *before = g->before;
  ZmStatus status = zm_sign_in(m);
  if (status == NET_ASYNC_NOT_READY) {
    return true;
  }
  g->before = NULL;
  if (status != NET_ASYNC_COMPLETE) {
    m->login = before;
    zm_login_free(g);
    return true;
  }
  zm_login_free(before);
  return !zm_publish(m) && zm_fail(m, 2008);
}

static inline ZmStatus zm_reset(MYSQL *m) {
  ZmStatus status = zm_tell(m, 31, NULL, 0);
  if (status == NET_ASYNC_COMPLETE) {
    zm_detach_statements(m, "mysql_reset_connection");
    m->affected_rows = (uint64_t)-1;
    m->insert_id = 0;
  }
  return status;
}

static inline int mysql_reset_connection(MYSQL *m) {
  zm_block(m);
  return zm_reset(m) != NET_ASYNC_COMPLETE;
}

static inline enum net_async_status mysql_reset_connection_nonblocking(MYSQL *m) {
  m->link.quick = true;
  return zm_reset(m);
}

/* Whether the server answers. Connects again if the program wants that. */
static inline ZmStatus zm_ping(MYSQL *m) {
  ZmStatus status = zm_tell(m, 14, NULL, 0);
  if (status == NET_ASYNC_ERROR && !m->link.open && m->login &&
      m->settings[MYSQL_OPT_RECONNECT].flag && m->error_code == 2013) {
    status = zm_tell(m, 14, NULL, 0);
  }
  return status;
}

static inline int mysql_ping(MYSQL *m) {
  zm_block(m);
  return zm_ping(m) != NET_ASYNC_COMPLETE;
}

/* ---- TLS of the connection ---- */

static inline int64_t zm_peer(MYSQL *m, int kind, int64_t *size) {
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&m->link.socket), kind};
  if (!m->link.secure) {
    return 0;
  }
  int64_t result = zm_host(ZM_OP_PEER, at);
  if (size) {
    *size = at[1];
  }
  return result;
}

/* The descriptor of the socket, or -1. */
static inline my_socket mysql_get_socket(const MYSQL *m) {
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(&m->link.socket), ZM_PEER_DESCRIPTOR};
  return m->link.open ? (my_socket)zm_host(ZM_OP_PEER, at) : -1;
}

static inline const char *mysql_get_ssl_cipher(MYSQL *m) {
  free(m->cipher);
  m->cipher = ZSQL_POINTER(char *, zm_peer(m, ZM_PEER_CIPHER, NULL));
  return m->cipher;
}

static inline bool mysql_get_ssl_session_reused(MYSQL *m) {
  return zm_peer(m, ZM_PEER_REUSED, NULL) != 0;
}

/* The session of the connection as text, which a later one can use again. */
static inline void *mysql_get_ssl_session_data(MYSQL *m, unsigned int ticket,
                                               unsigned int *length) {
  int64_t size = 0;
  if (ticket) {
    /* The client keeps only the newest one. */
    return NULL;
  }
  char *data = ZSQL_POINTER(char *, zm_peer(m, ZM_PEER_SESSION, &size));
  if (length) {
    *length = (unsigned int)size;
  }
  return data;
}

static inline bool mysql_free_ssl_session_data(MYSQL *m, void *data) {
  (void)m;
  free(data);
  return false;
}

/* ---- the end ---- */

static inline void mysql_close(MYSQL *m) {
  if (!m) {
    return;
  }
  ZmLink *l = &m->link;
  if (l->open && l->state == ZM_IDLE && !l->at_connect) {
    /* Say goodbye if the socket has room for it, but do not wait. */
    l->quick = true;
    zm_command(m, 1);
    zm_send(m);
  }
  zm_detach_statements(m, "mysql_close");
  zm_file_close(m);
  zm_end_rows(m);
  if (m->loading) {
    zm_free_result(m->loading);
  }
  zm_disconnect(m);
  zm_login_free(m->login);
  zm_forget_fields(m);
  zm_forget_changes(m);
  zm_attributes_free(&m->attributes);
  while (m->listed) {
    zm_unlist(m, m->listed->option, NULL);
  }
  for (int i = 0; i < ZM_OPTIONS; i++) {
    if (zm_type_of((enum mysql_option)i) == ZM_TEXT) {
      zm_forget(&m->settings[i].text);
    }
  }
  char **texts[] = {&m->host, &m->user,           &m->unix_socket,
                    &m->db,   &m->server_version, &m->host_info,
                    &m->info, &m->stat,           &m->cipher};
  for (size_t i = 0; i < sizeof texts / sizeof *texts; i++) {
    free(*texts[i]);
    *texts[i] = NULL;
  }
  free(m->tls_version);
  free(m->commands);
  free(m->proxy);
  free(m->replica_host);
  zm_forget(&m->passwd);
  void *memory = m->memory;
  memset(m, 0, sizeof *m);
  free(memory);
}

static inline void mysql_reset_server_public_key(void) {
  free(zm_public_key);
  zm_public_key = NULL;
}
#endif
