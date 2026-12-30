/* Options that limit what a connection may do, and choose where it goes. */
#include "show.h"

static const char *files, *keys;
static unsigned int port;

static void set(MYSQL *m, enum mysql_option option, const void *value) {
  CHECK(!mysql_options(m, option, value));
}

/* Connect over TCP and tell what came of it. */
static MYSQL *arrive(MYSQL *m, const char *label, const char *hosts,
                     const char *password) {
  if (!mysql_real_connect(m, hosts, "locked", password, "test", port, NULL, 0)) {
    show_error(label, m);
    mysql_close(m);
    return NULL;
  }
  printf("%s: connected, TLS %d\n", label, mysql_get_ssl_cipher(m) != NULL);
  return m;
}

static void leave(MYSQL *m) {
  if (m) {
    mysql_close(m);
  }
}

static void load(const char *label, const char *folder, const char *name) {
  MYSQL *m = mysql_init(NULL);
  char sql[600];
  if (folder) {
    set(m, MYSQL_OPT_LOAD_DATA_LOCAL_DIR, folder);
  }
  CHECK(mysql_real_connect(m, NULL, "tester", "", "test", 0, getenv("MYSQL_TEST"), 0));
  CHECK(!mysql_query(m, "CREATE TEMPORARY TABLE rows_of_a_file (n TEXT, name TEXT)"));
  sprintf(sql, "LOAD DATA LOCAL INFILE '%s/%s' INTO TABLE rows_of_a_file", files, name);
  if (mysql_query(m, sql)) {
    printf("%s: %u\n", label, mysql_errno(m));
  } else {
    printf("%s: %s\n", label, mysql_info(m));
  }
  /* The connection goes on after a file that it must not send. */
  show_query(m, "SELECT COUNT(*) FROM rows_of_a_file");
  mysql_close(m);
}

static void local_files(void) {
  char folder[512];
  snprintf(folder, sizeof folder, "%s/local", files);
  load("nothing allowed", NULL, "local/rows.txt");
  load("inside", folder, "local/rows.txt");
  load("outside", folder, "rows.txt");
  load("back out", folder, "local/../rows.txt");
  load("link to the outside", folder, "local/link.txt");
}

static void addresses(void) {
  MYSQL *m = mysql_init(NULL);
  set(m, MYSQL_OPT_BIND, "127.0.0.1");
  m = arrive(m, "own address", "127.0.0.1", "correct horse");
  show_query(m, "SELECT SUBSTRING_INDEX(USER(), '@', 1), COUNT(*) FROM shared");
  leave(m);
#ifndef REFERENCE
  char hosts[80];
  sprintf(hosts, "127.0.0.1:%s,127.0.0.1:%u", "1", port);
  leave(arrive(mysql_init(NULL), "second host", hosts, "correct horse"));
  sprintf(hosts, "127.0.0.1:%u,127.0.0.1:1", port);
  leave(arrive(mysql_init(NULL), "first host", hosts, "correct horse"));
  leave(
      arrive(mysql_init(NULL), "no host", "127.0.0.1:1,127.0.0.1:2", "correct horse"));
  /* The other hosts cannot help with a wrong password. */
  sprintf(hosts, "127.0.0.1:%u,127.0.0.1:%u", port, port);
  leave(arrive(mysql_init(NULL), "wrong password", hosts, "wrong"));
#endif
}

static void methods(void) {
#ifndef REFERENCE
  static const char *const lists[] = {"mysql_native_password,caching_sha2_password",
                                      "client_ed25519", "dialog, parsec", ""};
  for (int i = 0; i < 4; i++) {
    MYSQL *m = mysql_init(NULL);
    set(m, MARIADB_OPT_RESTRICTED_AUTH, lists[i]);
    m = arrive(m, "methods", "127.0.0.1", "correct horse");
    leave(m);
  }
#endif
}

static const char *key(const char *folder, const char *name) {
  static char paths[4][512];
  static int used;
  char *to = paths[used++ % 4];
  snprintf(to, sizeof paths[0], "%s/%s", folder, name);
  return to;
}

/* Insist on a trusted certificate. REVOKED is a list of certificates that lost it. */
static void trust(const char *label, const char *revoked) {
  MYSQL *m = mysql_init(NULL);
  unsigned int mode = SSL_MODE_VERIFY_CA;
  set(m, MYSQL_OPT_SSL_MODE, &mode);
  set(m, MYSQL_OPT_SSL_CA, key(keys, "ca.pem"));
  set(m, MYSQL_OPT_SSL_CRL, key(files, revoked));
  if (mysql_real_connect(m, "127.0.0.1", "locked", "correct horse", "test", port, NULL,
                         0)) {
    printf("%s: trusted\n", label);
  } else {
    printf("%s: %u\n", label, mysql_errno(m));
#ifndef REFERENCE
    printf("%s\n", mysql_error(m));
#endif
  }
  mysql_close(m);
}

/* Sign in as an account that needs a certificate of its own. */
static void own_certificate(const char *label, const char *name, const char *secret) {
  MYSQL *m = mysql_init(NULL);
  unsigned int mode = SSL_MODE_REQUIRED;
  set(m, MYSQL_OPT_SSL_MODE, &mode);
  if (name) {
    set(m, MYSQL_OPT_SSL_CERT, key(keys, "client-cert.pem"));
    set(m, MYSQL_OPT_SSL_KEY, key(name[0] == 'c' ? keys : files, name));
  }
  if (secret) {
#ifndef REFERENCE
    set(m, MARIADB_OPT_TLS_PASSPHRASE, secret);
#endif
  }
  if (mysql_real_connect(m, "127.0.0.1", "certified", "correct horse", "test", port,
                         NULL, 0)) {
    printf("%s: signed in\n", label);
  } else {
    printf("%s: %u\n", label, mysql_errno(m));
  }
  mysql_close(m);
}

static void certificates(void) {
  trust("empty list", "none.pem");
  trust("revoked", "revoked.pem");
  trust("no such list", "nothing.pem");
  own_certificate("no certificate", NULL, NULL);
  own_certificate("certificate", "client-key.pem", NULL);
#ifndef REFERENCE
  own_certificate("locked key", "secret-key.pem", "open sesame");
  own_certificate("locked key, wrong passphrase", "secret-key.pem", "wrong");
  own_certificate("locked key, no passphrase", "secret-key.pem", NULL);
#endif
}

int main(void) {
  files = getenv("MYSQL_TEST_FILES");
  keys = getenv("MYSQL_TEST_KEYS");
  port = (unsigned int)atoi(getenv("MYSQL_TEST_PORT"));
  local_files();
  addresses();
  methods();
  /* Only the MySQL server writes its keys to files. */
  if (keys) {
    certificates();
  }
  printf("done\n");
  return 0;
}
