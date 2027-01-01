/* Compile separately against each header so their MYSQL layouts stay private. */
#include <mysql.h>
#include <stdbool.h>
#include <stdio.h>
#include <string.h>

static void status(MYSQL *m, int rc) {
  printf("%d %u %s %s\n", rc, mysql_errno(m), mysql_sqlstate(m), mysql_error(m));
}

static void numbers(MYSQL *m, enum mysql_option opt) {
  unsigned int n = 0;
  int rc = mysql_get_option(m, opt, &n);
  printf("%d %d %u\n", opt, rc, n);
}

int main(void) {
#ifdef REFERENCE
  if (mysql_get_client_version() != 80404 || MYSQL_VERSION_ID != 80404) {
    return 1;
  }
#endif
  MYSQL storage;
  memset(&storage, 0xa5, sizeof storage);
  MYSQL *m = mysql_init(&storage);
  if (m != &storage) {
    return 2;
  }
  /* It writes nothing, like the release builds of other clients. */
  mysql_debug("d:t:O,/none/client.trace");
  status(m, 0);

  enum mysql_option strings[] = {MYSQL_READ_DEFAULT_FILE,
                                 MYSQL_READ_DEFAULT_GROUP,
                                 MYSQL_SET_CHARSET_DIR,
                                 MYSQL_SET_CHARSET_NAME,
                                 MYSQL_PLUGIN_DIR,
                                 MYSQL_DEFAULT_AUTH,
                                 MYSQL_OPT_BIND,
                                 MYSQL_OPT_SSL_CIPHER,
                                 MYSQL_SERVER_PUBLIC_KEY,
                                 MYSQL_OPT_TLS_CIPHERSUITES,
                                 MYSQL_OPT_SSL_SESSION_DATA,
                                 MYSQL_OPT_TLS_SNI_SERVERNAME};

  for (size_t i = 0; i < sizeof strings / sizeof *strings; i++) {
    char input[] = "sample";
    for (int j = 0; j < 3; j++) {
      if (j) {
        status(m, mysql_options(m, strings[i], j == 1 ? input : ""));
      }
      input[1] = j ? 'x' : 'a';
      char *out = NULL;
      int rc = mysql_get_option(m, strings[i], &out);
      printf("%d %d %s\n", strings[i], rc, out ? out : "(null)");
    }
  }

  enum mysql_option nums[] = {MYSQL_OPT_READ_TIMEOUT,    MYSQL_OPT_WRITE_TIMEOUT,
                              MYSQL_OPT_CONNECT_TIMEOUT, MYSQL_OPT_LOCAL_INFILE,
                              MYSQL_OPT_PROTOCOL,        MYSQL_OPT_SSL_MODE,
                              MYSQL_OPT_RETRY_COUNT};

  for (size_t i = 0; i < sizeof nums / sizeof *nums; i++) {
    numbers(m, nums[i]);
    unsigned int n = 4;
    status(m, mysql_options(m, nums[i], &n));
    numbers(m, nums[i]);
    n = 0;
    status(m, mysql_options(m, nums[i], &n));
    numbers(m, nums[i]);
  }
  status(m, mysql_options(m, MYSQL_OPT_NAMED_PIPE, NULL));
  numbers(m, MYSQL_OPT_PROTOCOL);
  status(m, mysql_options(m, MYSQL_OPT_LOCAL_INFILE, NULL));
  numbers(m, MYSQL_OPT_LOCAL_INFILE);

  enum mysql_option flags[] = {MYSQL_OPT_COMPRESS,
                               MYSQL_REPORT_DATA_TRUNCATION,
                               MYSQL_ENABLE_CLEARTEXT_PLUGIN,
                               MYSQL_OPT_CAN_HANDLE_EXPIRED_PASSWORDS,
                               MYSQL_OPT_GET_SERVER_PUBLIC_KEY,
                               MYSQL_OPT_OPTIONAL_RESULTSET_METADATA};

  for (size_t i = 0; i < sizeof flags / sizeof *flags; i++) {
    for (int j = 0; j < 3; j++) {
      bool b = j == 1, out = false;
      if (j) {
        status(m, mysql_options(m, flags[i], &b));
      }
      int rc = mysql_get_option(m, flags[i], &out);
      printf("%d %d %d\n", flags[i], rc, out);
    }
  }
  unsigned long packet = ~0UL, out = 0;
  for (int i = 0; i < 2; i++) {
    if (i) {
      status(m, mysql_options(m, MYSQL_OPT_MAX_ALLOWED_PACKET, &packet));
    }
    int rc = mysql_get_option(m, MYSQL_OPT_MAX_ALLOWED_PACKET, &out);
    printf("%d %d %lu\n", MYSQL_OPT_MAX_ALLOWED_PACKET, rc, out);
  }
  status(m, mysql_get_option(m, MYSQL_OPT_PROTOCOL, NULL));
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "", ""));
  char key[] = "a";
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, key, ""));
  key[0] = 'b';
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "a", "dup"));
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "b", "ok"));
  status(m, mysql_options(m, MYSQL_OPT_CONNECT_ATTR_DELETE, "a"));
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "a", "again"));
  status(m, mysql_options(m, MYSQL_OPT_CONNECT_ATTR_RESET, NULL));
  static char big[65533];
  memset(big, 'x', sizeof big - 1);
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "a", big));
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "a", big + 1));
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "b", ""));
  status(m, mysql_options(m, MYSQL_OPT_CONNECT_ATTR_DELETE, "a"));
  status(m, mysql_options4(m, MYSQL_OPT_CONNECT_ATTR_ADD, "b", ""));
  mysql_close(m);
  return 0;
}
