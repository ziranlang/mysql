/* Every way to sign in to a MariaDB server, and how it proves who it is. */
#include "show.h"

enum { TCP = 1, PLAIN = 2, VERIFY = 4, KEY = 8, CLEAR = 16, PACKED = 32, FOREIGN = 64 };

static MYSQL *sign_in(const char *user, const char *password, int how) {
  MYSQL *m = mysql_init(NULL);
  bool yes = true;
  unsigned int mode = how & PLAIN ? SSL_MODE_DISABLED : SSL_MODE_REQUIRED;
  unsigned int port = (unsigned)atoi(getenv("MYSQL_TEST_PORT"));
  if (how & TCP) {
    CHECK(!mysql_options(m, MYSQL_OPT_SSL_MODE, &mode));
  }
  if (how & VERIFY) {
    CHECK(!mysql_options(m, MYSQL_OPT_SSL_VERIFY_SERVER_CERT, &yes));
  }
  if (how & KEY) {
    CHECK(!mysql_options(m, MYSQL_OPT_GET_SERVER_PUBLIC_KEY, &yes));
  }
  if (how & CLEAR) {
    CHECK(!mysql_options(m, MYSQL_ENABLE_CLEARTEXT_PLUGIN, &yes));
  }
  if (how & PACKED) {
    CHECK(!mysql_options(m, MYSQL_OPT_COMPRESS, NULL));
  }
  printf("%s %d: ", user, how);
  if (!mysql_real_connect(m, how & TCP ? "127.0.0.1" : NULL, user, password, "test",
                          how & TCP ? port : 0, how & TCP ? NULL : getenv("MYSQL_TEST"),
                          0)) {
    const char *text = mysql_error(m), *end = strstr(text, " (using");
    printf("%u %.*s\n", mysql_errno(m), end ? (int)(end - text) : 90, text);
    mysql_close(m);
    return NULL;
  }
  CHECK(!mysql_query(m, "SELECT CURRENT_USER(), (SELECT VARIABLE_VALUE FROM "
                        "information_schema.SESSION_STATUS WHERE VARIABLE_NAME = "
                        "'COMPRESSION')"));
  MYSQL_RES *res = mysql_store_result(m);
  MYSQL_ROW row = mysql_fetch_row(res);
  printf("%s, encrypted %d, compressed %s\n", row[0], mysql_get_ssl_cipher(m) != NULL,
         row[1]);
  mysql_free_result(res);
  return m;
}

/* Every kind of change that a server can tell about its session. */
static void changes(MYSQL *m) {
  static const char *const setup[] = {
      "SET session_track_schema = ON", "SET session_track_state_change = ON",
      "SET session_track_system_variables = 'autocommit,sql_mode'",
      "SET session_track_transaction_info = 'CHARACTERISTICS'"};
  for (size_t i = 0; i < sizeof setup / sizeof *setup; i++) {
    if (mysql_query(m, setup[i])) {
      show_error(setup[i], m);
    }
  }
  const char *all[] = {"USE information_schema", "SET autocommit = 0",
                       "SELECT COUNT(*) FROM test.shared", "COMMIT", "USE test"};
  for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
    CHECK(!mysql_query(m, all[i]));
    mysql_free_result(mysql_store_result(m));
    printf("%s:", all[i]);
    for (int kind = SESSION_TRACK_BEGIN; kind <= SESSION_TRACK_END; kind++) {
      const char *data;
      size_t size;
      int left = mysql_session_track_get_first(m, (enum enum_session_state_type)kind,
                                               &data, &size);
      for (; !left; left = mysql_session_track_get_next(
                        m, (enum enum_session_state_type)kind, &data, &size)) {
        printf(" %d=\"%.*s\"", kind, (int)size, data);
      }
    }
    printf("\n");
  }
}

/* The server's certificate can be known by its fingerprint. */
static void fingerprint(void) {
  static const char *const texts[] = {
      "00112233445566778899aabbccddeeff00112233445566778899aabbccddeeff",
      "not a fingerprint"};
  for (size_t i = 0; i < 2; i++) {
    MYSQL *m = mysql_init(NULL);
    CHECK(!mysql_options(m, MARIADB_OPT_TLS_PEER_FP, texts[i]));
    CHECK(!mysql_real_connect(m, "127.0.0.1", "locked", "correct horse", NULL,
                              (unsigned)atoi(getenv("MYSQL_TEST_PORT")), NULL, 0));
    show_error("fingerprint", m);
    mysql_close(m);
  }
}

static void told(void *data, enum enum_mariadb_status_info type, ...) {
  va_list args;
  va_start(args, type);
  ++*(int *)data;
  if (type == STATUS_TYPE) {
    printf(" status %u", va_arg(args, unsigned int));
  } else {
    int kind = va_arg(args, int);
    const MARIADB_CONST_STRING *text = va_arg(args, MARIADB_CONST_STRING *);
    printf(" %d %.*s", kind, (int)text->length, text->str);
    if (kind == SESSION_TRACK_SYSTEM_VARIABLES) {
      text = va_arg(args, MARIADB_CONST_STRING *);
      printf("=%.*s", (int)text->length, text->str);
    }
  }
  va_end(args);
}

/* A slow computer gets more of these reports. */
static int steps;

static void progress(const MYSQL *m, unsigned int stage, unsigned int stages,
                     double percent, const char *text, unsigned int size) {
  steps += m != NULL && stage && stage <= stages && percent >= 0 && percent <= 100 &&
           size && text[0];
}

/* Options that only MariaDB's client has. */
static void special(void) {
  static const char header[] = "PROXY TCP4 192.0.2.7 192.0.2.8 56324 3306\r\n";
  MYSQL *m = mysql_init(NULL);
  int calls = 0;
  bool yes = true;
  CHECK(mysql_options(m, MARIADB_OPT_SKIP_READ_RESPONSE, &yes));
  show_error("refused", m);
  CHECK(!mysql_optionsv(m, MARIADB_OPT_PROXY_HEADER, header, sizeof header - 1));
  zx_mysql_callbacks(m, progress, NULL, NULL);
  CHECK(mysql_real_connect(m, "127.0.0.1", "locked", "correct horse", "test",
                           (unsigned)atoi(getenv("MYSQL_TEST_PORT")), NULL, 0));
  show_query(m, "SELECT USER()");
  CHECK(!mysql_query(m, "SET progress_report_time = 1"));
  CHECK(!mysql_query(m, "CREATE TEMPORARY TABLE many ENGINE = Aria AS SELECT seq, "
                        "REPEAT('x', 200) AS t FROM seq_1_to_1000000"));
  CHECK(!mysql_query(m, "ALTER TABLE many ADD INDEX (t), ADD INDEX (seq), FORCE"));
  CHECK(steps > 0);
  zx_mysql_callbacks(m, NULL, told, &calls);
  CHECK(!mysql_query(m, "SET autocommit = 0"));
  CHECK(!mysql_query(m, "USE test"));
  printf("\n%d calls\n", calls);
  mysql_close(m);
}

int main(void) {
  const char *right = "correct horse", *wrong = "wrong";

  static const struct {
    const char *user;
    int how;
  } all[] = {{"locked", TCP},
             {"locked", TCP | VERIFY},
             {"locked", TCP | PLAIN | PACKED},
             {"signer", TCP},
             {"signer", TCP | VERIFY},
             {"signer", TCP | PLAIN},
             {"parser", TCP},
             {"parser", TCP | VERIFY | PACKED},
             {"parser", TCP | PLAIN},
             {"cached", TCP},
             {"cached", TCP | VERIFY},
             {"asked", TCP},
             {"plain", TCP},
             {"plain", TCP | CLEAR}};

  for (size_t i = 0; i < sizeof all / sizeof *all; i++) {
    mysql_close(sign_in(all[i].user, right, all[i].how));
  }
  const char *users[] = {"locked", "signer", "parser", "cached", "nobody"};
  for (size_t i = 0; i < sizeof users / sizeof *users; i++) {
    CHECK(!sign_in(users[i], wrong, TCP));
    CHECK(!sign_in(users[i], "", TCP));
  }
  fingerprint();
  special();
  /* Without encryption, the password needs the server's public key. */
  MYSQL *m = sign_in("cached", right, TCP | PLAIN | KEY);
  if (m) {
    CHECK(!mysql_change_user(m, "parser", right, "test"));
    show_query(m, "SELECT CURRENT_USER()");
    CHECK(mysql_change_user(m, "signer", wrong, "test"));
    printf("change: %u\n", mysql_errno(m));
    mysql_close(m);
  }
  m = sign_in("tester", NULL, 0);
  changes(m);
  mysql_close(m);
  printf("done\n");
  return 0;
}
