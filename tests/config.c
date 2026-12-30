/* Settings from option files. The server writes them before this program starts. */
#include "show.h"

static MYSQL *open_with(const char *file, const char *group, const char *user) {
  char path[512];
  MYSQL *m = mysql_init(NULL);
  if (file) {
    snprintf(path, sizeof path, "%s/%s", getenv("MYSQL_TEST_FILES"), file);
    CHECK(!mysql_options(m, MYSQL_READ_DEFAULT_FILE, path));
  }
  if (group) {
    CHECK(!mysql_options(m, MYSQL_READ_DEFAULT_GROUP, group));
  }
  printf("%s [%s] as %s\n", shown(file), shown(group), shown(user));
  if (!mysql_real_connect(m, NULL, user, NULL, NULL, 0, NULL, 0)) {
    const char *text = mysql_error(m), *end = strstr(text, "(");
    if (mysql_errno(m) >= 2000) {
      printf("  not connected\n");
    } else {
      printf("  %u %.*s\n", mysql_errno(m), end ? (int)(end - text) : 60, text);
    }
    mysql_close(m);
    return NULL;
  }
  return m;
}

static void show_settings(MYSQL *m) {
  unsigned int connect = 0, local = 0;
  unsigned long packet = 0;
  bool compress = false;
  CHECK(!mysql_get_option(m, MYSQL_OPT_CONNECT_TIMEOUT, &connect));
  CHECK(!mysql_get_option(m, MYSQL_OPT_LOCAL_INFILE, &local));
  CHECK(!mysql_get_option(m, MYSQL_OPT_MAX_ALLOWED_PACKET, &packet));
  CHECK(!mysql_get_option(m, MYSQL_OPT_COMPRESS, &compress));
  printf("  timeout %u, local %u, packet %lu, compress %d\n", connect, local, packet,
         compress);
}

int main(void) {
  MYSQL *m = open_with("client.cnf", "ziran", NULL);
  CHECK(m);
  show_query(m, "SELECT CURRENT_USER(), DATABASE(), @first, @second");
  show_query(m, "SELECT @@character_set_client, @@interactive_timeout > 0");
  show_settings(m);
  mysql_close(m);
  /* The file has a wrong password. The program knows better than the file. */
  CHECK(!open_with("client.cnf", "other", NULL));
  CHECK(!open_with("client.cnf", "ziran", "locked"));
  /* The reference goes on without a file that it cannot read. */
  CHECK(!open_with("missing.cnf", "ziran", "tester"));
  CHECK(!open_with("broken.cnf", "ziran", "tester"));
  printf("done\n");
  return 0;
}
