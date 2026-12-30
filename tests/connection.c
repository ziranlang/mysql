/* Ways to connect, options that the server sees, and commands about the connection. */
#include "show.h"

static const char *folder, *path;
static unsigned int port;

static void set(MYSQL *m, enum mysql_option option, const void *value) {
  if (mysql_options(m, option, value)) {
    printf("option %d refused\n", option);
  }
}

static const char *key(const char *name) {
  static char paths[4][512];
  static int used;
  char *to = paths[used++ % 4];
  snprintf(to, sizeof paths[0], "%s/%s", folder, name);
  return to;
}

static void library(void) {
  CHECK(!mysql_server_init(0, NULL, NULL));
  printf("library %s %lu safe %u thread %d\n", mysql_get_client_info(),
         mysql_get_client_version(), mysql_thread_safe(), mysql_thread_init());
}

/* Options, attributes and first commands all reach the server. */
static void options(void) {
  MYSQL *m = mysql_init(NULL);
  unsigned int seconds = 20;
  unsigned long packet = 1048576;
  bool yes = true;
  set(m, MYSQL_OPT_CONNECT_TIMEOUT, &seconds);
  set(m, MYSQL_OPT_READ_TIMEOUT, &seconds);
  set(m, MYSQL_OPT_MAX_ALLOWED_PACKET, &packet);
  set(m, MYSQL_OPT_COMPRESS, NULL);
  set(m, MYSQL_OPT_COMPRESSION_ALGORITHMS, "zlib,uncompressed");
  set(m, MYSQL_SET_CHARSET_NAME, "utf8mb4");
  set(m, MYSQL_INIT_COMMAND, "SET @first = 'one'");
  set(m, MYSQL_INIT_COMMAND, "SET @second = CONCAT(@first, ' two')");
  CHECK(!mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "team", "blue"));
  CHECK(!mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "extra", "x"));
  CHECK(!mysql_options(m, MYSQL_OPT_CONNECT_ATTR_DELETE, "extra"));
  CHECK(mysql_real_connect(m, "localhost", "tester", NULL, "test", 0, path,
                           CLIENT_FOUND_ROWS));
  printf("server %s %lu protocol %u info %s user %s db %s\n", mysql_get_server_info(m),
         mysql_get_server_version(m), mysql_get_proto_info(m), mysql_get_host_info(m),
         m->user, m->db);
  show_query(m, "SELECT @second, @@character_set_client, CONNECTION_ID() > 0");
  show_query(m, "SHOW SESSION STATUS LIKE 'Compression%'");
  unsigned long id = mysql_thread_id(m);
  CHECK(id > 0);
  seconds = 0;
  CHECK(!mysql_get_option(m, MYSQL_OPT_READ_TIMEOUT, &seconds) && seconds == 20);
  packet = 0;
  CHECK(!mysql_get_option(m, MYSQL_OPT_MAX_ALLOWED_PACKET, &packet));
  char *name = NULL;
  CHECK(!mysql_get_option(m, MYSQL_SET_CHARSET_NAME, &name));
  printf("packet %lu charset %s timeout %u\n", packet, name, seconds);
  CHECK(!mysql_get_option(m, MYSQL_OPT_COMPRESS, &yes) && yes);
  printf("stat: %.7s\n", mysql_stat(m));
  CHECK(!mysql_get_ssl_cipher(m) && !mysql_get_ssl_session_reused(m));
  CHECK(!mysql_real_connect(m, NULL, "tester", NULL, NULL, 0, path, 0));
  show_error("again", m);
  mysql_close(m);
}

static void failures(void) {
  MYSQL *m = mysql_init(NULL);
  CHECK(!mysql_real_connect(m, NULL, "locked", "wrong", NULL, 0, path, 0));
  show_error("password", m);
  CHECK(mysql_real_connect(m, NULL, "locked", "correct horse", "test", 0, path, 0) ==
        m);
  CHECK(mysql_change_user(m, "locked", "wrong", "test"));
  show_error("change", m);
  mysql_close(m);
  m = mysql_init(NULL);
  CHECK(!mysql_real_connect(m, NULL, "tester", NULL, NULL, 0, "/nowhere/socket", 0));
  show_error("socket", m);
  mysql_close(m);
  m = test_connection(0);
  mysql_ping(m);
  CHECK(!mysql_change_user(m, "locked", "correct horse", "test"));
  show_query(m, "SELECT CURRENT_USER(), DATABASE()");
  CHECK(!mysql_dump_debug_info(m) || mysql_errno(m) == 1227);
  show_error("debug", m);
  mysql_close(m);
}

/* TLS with certificates, and a session that a second connection uses again. */
static MYSQL *encrypted(const void *session) {
  MYSQL *m = mysql_init(NULL);
  unsigned int mode = SSL_MODE_VERIFY_CA;
  CHECK(!mysql_ssl_set(m, key("client-key.pem"), key("client-cert.pem"), key("ca.pem"),
                       NULL, "ECDHE-RSA-AES256-GCM-SHA384"));
  set(m, MYSQL_OPT_SSL_MODE, &mode);
  set(m, MYSQL_OPT_TLS_VERSION, "TLSv1.2");
  if (session) {
    set(m, MYSQL_OPT_SSL_SESSION_DATA, session);
  }
  if (!mysql_real_connect(m, "127.0.0.1", "locked", "correct horse", "test", port, NULL,
                          0)) {
    show_error("TLS", m);
    exit(1);
  }
  return m;
}

static void tls(void) {
  MYSQL *m = encrypted(NULL);
  printf("cipher %s reused %d over %s\n", mysql_get_ssl_cipher(m),
         mysql_get_ssl_session_reused(m), mysql_get_host_info(m));
  unsigned int length = 0;
  char *session = mysql_get_ssl_session_data(m, 0, &length);
  CHECK(session && length == strlen(session));
  printf("session %.30s\n", session);
  CHECK(!mysql_get_ssl_session_data(m, 9, NULL));
  show_error("ticket", m);
  MYSQL *second = encrypted(session);
  CHECK(!mysql_free_ssl_session_data(m, session));
  mysql_close(m);
  printf("reused %d\n", mysql_get_ssl_session_reused(second));
  show_query(second, "SHOW SESSION STATUS LIKE 'Ssl_version'");
  mysql_close(second);
}

/* Without TLS, the client hides a password with the server's public key, which it keeps
 * for later connections. */
static const char *public_key(const char *file) {
  static char result[128];
  MYSQL *m = mysql_init(NULL), *flush = test_connection(0);
  unsigned int mode = SSL_MODE_DISABLED;
  CHECK(!mysql_refresh(flush, REFRESH_GRANT));
  mysql_close(flush);
  set(m, MYSQL_OPT_SSL_MODE, &mode);
  set(m, MYSQL_SERVER_PUBLIC_KEY, file);
  bool ok = mysql_real_connect(m, "127.0.0.1", "locked", "correct horse", "test", port,
                               NULL, 0) != NULL;
  snprintf(result, sizeof result, "%s", ok ? "connected" : mysql_sqlstate(m));
  mysql_close(m);
  return result;
}

static void keys(void) {
  printf("no key: %s\n", public_key(key("missing.pem")));
  printf("key: %s\n", public_key(key("public_key.pem")));
  printf("kept: %s\n", public_key(key("missing.pem")));
  mysql_reset_server_public_key();
  printf("reset: %s\n", public_key(key("missing.pem")));
}

/* Connect and work without blocking. */
/* An account whose password always goes to the server, encrypted in some way. */
static void sha256(const char *password, unsigned int mode, bool ask) {
  MYSQL *m = mysql_init(NULL);
  mysql_reset_server_public_key();
  set(m, MYSQL_OPT_SSL_MODE, &mode);
  set(m, MYSQL_OPT_GET_SERVER_PUBLIC_KEY, &ask);
  if (mysql_real_connect(m, "127.0.0.1", "hashed", password, "test", port, NULL, 0)) {
    printf("sha256_password in mode %u, asked for the key %d\n", mode, ask);
    show_query(m, "SELECT CURRENT_USER()");
  } else {
    show_error("sha256_password", m);
  }
  mysql_close(m);
}

static void waiting(void) {
  MYSQL *m = mysql_init(NULL);
  char user[] = "tester";
  enum net_async_status status;
  bool waited = false, stages = false;
  printf("stage %d\n", mysql_get_connect_nonblocking_stage(m));
  while ((status = mysql_real_connect_nonblocking(m, NULL, user, "", "test", 0, path,
                                                  0)) == NET_ASYNC_NOT_READY) {
    enum connect_stage stage = mysql_get_connect_nonblocking_stage(m);
    waited = true;
    stages =
        stages || (stage > CONNECT_STAGE_NOT_STARTED && stage < CONNECT_STAGE_COMPLETE);
  }
  /* A server that answers at once leaves nothing to wait for. */
  CHECK(!waited || stages);
  printf("connected %d, now %d\n", status, mysql_get_connect_nonblocking_stage(m));
  const char sql[] = "SELECT 1 AS a; SELECT 'b' AS b";
  CHECK(!mysql_set_server_option(m, MYSQL_OPTION_MULTI_STATEMENTS_ON));
  while ((status = mysql_real_query_nonblocking(m, sql, sizeof sql - 1)) ==
         NET_ASYNC_NOT_READY) {
  }
  printf("query %d\n", status);
  do {
    MYSQL_RES *res = NULL;
    while ((status = mysql_store_result_nonblocking(m, &res)) == NET_ASYNC_NOT_READY) {
    }
    printf("store %d\n", status);
    show_result(res, false);
    while ((status = mysql_next_result_nonblocking(m)) == NET_ASYNC_NOT_READY) {
    }
    printf("next %d\n", status);
  } while (status == NET_ASYNC_COMPLETE);
  while ((status = mysql_send_query_nonblocking(m, "SELECT 5", 8)) ==
         NET_ASYNC_NOT_READY) {
  }
  printf("send %d\n", status);
  while ((status = mysql_real_query_nonblocking(m, "SELECT 5", 8)) ==
         NET_ASYNC_NOT_READY) {
  }
  printf("read %d\n", status);
  show_result(mysql_store_result(m), false);
  while ((status = mysql_real_query_nonblocking(m, "SELECT * FROM nothing", 21)) ==
         NET_ASYNC_NOT_READY) {
  }
  printf("error %d\n", status);
  show_error("query", m);
  CHECK(!mysql_query(m, "SET @gone = 1"));
  while ((status = mysql_reset_connection_nonblocking(m)) == NET_ASYNC_NOT_READY) {
  }
  printf("reset %d\n", status);
  show_query(m, "SELECT @gone");
  mysql_close(m);
  m = mysql_init(NULL);
  while ((status = mysql_real_connect_nonblocking(m, NULL, "locked", "wrong", NULL, 0,
                                                  path, 0)) == NET_ASYNC_NOT_READY) {
  }
  printf("refused %d\n", status);
  show_error("connect", m);
  mysql_close(m);
}

/* End a connection from another one, and connect again by itself. */
static void ending(void) {
  MYSQL *m = test_connection(0), *other = mysql_init(NULL);
  bool yes = true;
  set(other, MYSQL_OPT_RECONNECT, &yes);
  CHECK(mysql_real_connect(other, NULL, "tester", "", "test", 0, path, 0));
  unsigned long id = mysql_thread_id(other);
  CHECK(!mysql_kill(m, id));
  /* The old connection can answer until the server has ended it. */
  while (mysql_thread_id(other) == id) {
    mysql_ping(other);
    test_wait();
  }
  printf("new id: %d\n", mysql_thread_id(other) != id);
  show_query(other, "SELECT 'back'");
  mysql_close(other);
  while (!mysql_kill(m, id)) {
    test_wait();
  }
  printf("killed twice: %u\n", mysql_errno(m));
  CHECK(!mysql_dump_debug_info(m));
  CHECK(!mysql_refresh(m, REFRESH_TABLES | REFRESH_STATUS));
  mysql_close(m);
}

/* Stop a server that the tests start again. */
static void stopping(void) {
  for (int tries = 0; tries < 6000; tries++) {
    MYSQL *m = mysql_init(NULL);
    bool done = mysql_real_connect(m, NULL, "root", "", NULL, 0,
                                   getenv("MYSQL_TEST_SPARE"), 0) &&
                !mysql_shutdown(m, SHUTDOWN_DEFAULT);
    if (done) {
      while (!mysql_ping(m)) {
      }
      printf("stopped: %s\n", mysql_sqlstate(m));
    }
    mysql_close(m);
    if (done) {
      return;
    }
    test_wait();
  }
  CHECK(!"the server did not stop");
}

int main(void) {
  folder = getenv("MYSQL_TEST_KEYS");
  path = getenv("MYSQL_TEST");
  port = (unsigned int)strtoul(getenv("MYSQL_TEST_PORT"), NULL, 10);
  library();
  options();
  failures();
  tls();
  keys();
  sha256("correct horse", SSL_MODE_REQUIRED, false);
  sha256("correct horse", SSL_MODE_DISABLED, true);
  sha256("correct horse", SSL_MODE_DISABLED, false);
  sha256("wrong", SSL_MODE_REQUIRED, false);
  sha256("wrong", SSL_MODE_DISABLED, true);
  sha256("", SSL_MODE_DISABLED, false);
  waiting();
  ending();
  stopping();
  mysql_thread_end();
  mysql_server_end();
  CHECK(!mysql_server_init(0, NULL, NULL));
  MYSQL *m = test_connection(0);
  show_query(m, "SELECT 'after the end'");
  mysql_close(m);
  mysql_server_end();
  printf("done\n");
  return 0;
}
