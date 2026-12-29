/* Client plugins of the library and one of the program. */
#include "show.h"
#include <mysql/client_plugin.h>

static char tag[16] = "none";
static bool nonblocking, writes;

static int start(char *error, size_t size, int argc, va_list args) {
  (void)args;
  printf("init with %d arguments, %d bytes for an error\n", argc, (int)size);
  error[0] = 0;
  return 0;
}

static int stop(void) {
  printf("deinit\n");
  return 0;
}

static int set_option(const char *option, const void *value) {
  if (strcmp(option, "tag")) {
    return 1;
  }
  snprintf(tag, sizeof tag, "%s", (const char *)value);
  return 0;
}

static int get_option(const char *option, void *value) {
  *(const char **)value = tag;
  return strcmp(option, "tag") != 0;
}

/* The server knows who asks from the socket, so any packets will do. */
static int sign_in(MYSQL_PLUGIN_VIO *vio, MYSQL *m) {
  struct MYSQL_PLUGIN_VIO_INFO info;
  unsigned char *packet = NULL;
  vio->info(vio, &info);
  printf("sign in \"%s\" over %d with socket %d\n", tag, info.protocol,
         info.socket > 0);
  CHECK(!strcmp(m->user, getenv("MYSQL_TEST_ACCOUNT")));
  if (writes) {
    return vio->write_packet(vio, (const unsigned char *)"hello", 5) ? CR_ERROR : CR_OK;
  }
  /* A plugin that reads first sends an empty packet. */
  int length = vio->read_packet(vio, &packet);
  if (length < 0) {
    show_error("answer", m);
    return CR_ERROR;
  }
  printf("answer of %d starts with %d\n", length, packet[0]);
  return CR_OK_HANDSHAKE_COMPLETE;
}

static enum net_async_status sign_in_later(MYSQL_PLUGIN_VIO *vio, MYSQL *m,
                                           int *result) {
  unsigned char *packet = NULL;
  int length = 0;
  enum net_async_status status;
  (void)m;
  nonblocking = true;
  if (writes) {
    status =
        vio->write_packet_nonblocking(vio, (const unsigned char *)"hello", 5, &length);
    *result = length ? CR_ERROR : CR_OK;
  } else {
    status = vio->read_packet_nonblocking(vio, &packet, &length);
    *result = length > 0 ? CR_OK_HANDSHAKE_COMPLETE : CR_ERROR;
  }
  return status;
}

static struct auth_plugin_t own = {
    .type = MYSQL_CLIENT_AUTHENTICATION_PLUGIN,
    .interface_version = MYSQL_CLIENT_AUTHENTICATION_PLUGIN_INTERFACE_VERSION,
    .name = "ziran_sign_in",
    .author = "Ziran",
    .desc = "A plugin of a test",
    .version = {1, 2, 3},
    .license = "BSD",
    .init = start,
    .deinit = stop,
    .options = set_option,
    .get_options = get_option,
    .authenticate_user = sign_in,
    .authenticate_user_nonblocking = sign_in_later};

static void show_plugin(const struct st_mysql_client_plugin *p) {
  CHECK(p);
  printf("plugin %s %d.%d.%d type %d by %s: %s (%s)\n", p->name, p->version[0],
         p->version[1], p->version[2], p->type, p->author, p->desc, p->license);
}

static struct st_mysql_client_plugin *load(MYSQL *m, const char *name, int argc, ...) {
  va_list args;
  va_start(args, argc);
  struct st_mysql_client_plugin *p =
      mysql_load_plugin_v(m, name, MYSQL_CLIENT_AUTHENTICATION_PLUGIN, argc, args);
  va_end(args);
  return p;
}

/* Sign in as the account of this computer, that the server knows from the socket. */
static void sign_in_both_ways(bool later) {
  MYSQL *m = mysql_init(NULL);
  const char *user = getenv("MYSQL_TEST_ACCOUNT"), *path = getenv("MYSQL_TEST");
  enum net_async_status status = NET_ASYNC_NOT_READY;
  CHECK(!mysql_options(m, MYSQL_DEFAULT_AUTH, "ziran_sign_in"));
  nonblocking = false;
  if (later) {
    while (status == NET_ASYNC_NOT_READY) {
      status = mysql_real_connect_nonblocking(m, NULL, user, NULL, "test", 0, path, 0);
    }
  } else if (mysql_real_connect(m, NULL, user, NULL, "test", 0, path, 0)) {
    status = NET_ASYNC_COMPLETE;
  }
  if (status != NET_ASYNC_COMPLETE) {
    show_error("connect", m);
    exit(1);
  }
  printf("signed in, nonblocking %d, writes %d\n", nonblocking, writes);
  show_query(m, "SELECT CURRENT_USER() = USER(), DATABASE()");
  mysql_close(m);
}

int main(void) {
  const int type = MYSQL_CLIENT_AUTHENTICATION_PLUGIN;
  MYSQL *m = mysql_init(NULL);
  struct st_mysql_client_plugin *p =
      mysql_client_find_plugin(m, "caching_sha2_password", type);
  show_plugin(p);
  CHECK(mysql_plugin_options(p, "nothing", "x"));
  CHECK(mysql_client_find_plugin(m, "caching_sha2_password", type) == p);

  p = mysql_load_plugin(m, "authentication_oci_client", type, 0);
  if (!p) {
    show_error("load", m);
    return 1;
  }
  show_plugin(p);
  printf("option %d\n", mysql_plugin_options(p, "oci-config-file", "/nowhere"));
  show_plugin(load(m, "authentication_webauthn_client", 0));
  CHECK(!mysql_load_plugin(m, "authentication_oci_client", type, 0));
  show_error("twice", m);
  CHECK(!load(m, "ziran_missing", 0));
  printf("missing: %u %.40s\n", mysql_errno(m), mysql_error(m));

  p = mysql_client_register_plugin(m, (struct st_mysql_client_plugin *)&own);
  CHECK(p == (struct st_mysql_client_plugin *)&own);
  CHECK(!mysql_client_register_plugin(m, p));
  show_error("again", m);
  CHECK(mysql_client_find_plugin(m, "ziran_sign_in", type) == p);
  const char *value = NULL;
  CHECK(!mysql_plugin_options(p, "tag", "blue"));
  CHECK(mysql_plugin_options(p, "other", "x"));
  CHECK(!mysql_plugin_get_option(p, "tag", &value));
  printf("tag %s\n", value);
  mysql_close(m);

  for (int i = 0; i < 4; i++) {
    writes = i % 2;
    sign_in_both_ways(i > 1);
  }
  mysql_server_end();
  printf("done\n");
  return 0;
}
