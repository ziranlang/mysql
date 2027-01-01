#ifndef ZIRAN_MYSQL_PLUGINS_H
#define ZIRAN_MYSQL_PLUGINS_H

/* Plugins of the program, and what a program needs before and after connections. */
#include "log.h"

static inline struct st_mysql_client_plugin *zm_no_plugin(MYSQL *m, const char *name,
                                                          const char *problem) {
  zm_fail_as(m, 2059, zm_error_text(2059), name, problem);
  return NULL;
}

static inline struct st_mysql_client_plugin *
mysql_client_find_plugin(MYSQL *m, const char *name, int type) {
  struct st_mysql_client_plugin *p = zm_find_plugin(name, type);
  return p ? p : zm_no_plugin(m, name, "this client does not have it");
}

/* The arguments of a program without any. */
static inline int zm_init_plugin(struct st_mysql_client_plugin *p, char *problem,
                                 size_t size, int argc, ...) {
  va_list args;
  va_start(args, argc);
  int failed = p->init(problem, size, argc, args);
  va_end(args);
  return failed;
}

static inline struct st_mysql_client_plugin *
mysql_client_register_plugin(MYSQL *m, struct st_mysql_client_plugin *p) {
  char problem[1024] = "";
  if (p->type != MYSQL_CLIENT_AUTHENTICATION_PLUGIN) {
    return zm_no_plugin(m, p->name, "Unknown client plugin type");
  }
  if (p->interface_version < MYSQL_CLIENT_AUTHENTICATION_PLUGIN_INTERFACE_VERSION ||
      p->interface_version >> 8 >
          MYSQL_CLIENT_AUTHENTICATION_PLUGIN_INTERFACE_VERSION >> 8) {
    return zm_no_plugin(m, p->name, "Incompatible client plugin interface");
  }
  if (zm_find_plugin(p->name, p->type)) {
    return zm_no_plugin(m, p->name, "it is already loaded");
  }
  ZmPlugin *own = calloc(1, sizeof *own);
  if (!own) {
    zm_fail(m, 2008);
    return NULL;
  }
  if (p->init && zm_init_plugin(p, problem, sizeof problem, 0)) {
    free(own);
    return zm_no_plugin(m, p->name, problem);
  }
  own->plugin = p;
  own->vio.read_packet = zm_vio_read;
  own->vio.write_packet = zm_vio_write;
  own->vio.info = zm_vio_info;
  own->vio.read_packet_nonblocking = zm_vio_read_nonblocking;
  own->vio.write_packet_nonblocking = zm_vio_write_nonblocking;
  own->next = zm_plugins;
  zm_plugins = own;
  return p;
}

/* A plugin in a file is native code for one computer, which this client does not run.
 * A program can bring its own plugins with mysql_client_register_plugin. */
static inline struct st_mysql_client_plugin *
mysql_load_plugin(MYSQL *m, const char *name, int type, int argc, ...) {
  (void)argc;
  return zm_no_plugin(m, name,
                      zm_find_plugin(name, type)
                          ? "it is already loaded"
                          : "this client cannot load native files");
}

static inline struct st_mysql_client_plugin *
mysql_load_plugin_v(MYSQL *m, const char *name, int type, int argc, va_list args) {
  (void)args;
  return mysql_load_plugin(m, name, type, argc);
}

static inline int mysql_plugin_options(struct st_mysql_client_plugin *p,
                                       const char *option, const void *value) {
  return !p || !p->options || p->options(option, value);
}

static inline int mysql_plugin_get_option(struct st_mysql_client_plugin *p,
                                          const char *option, void *value) {
  return !p || !p->get_options || p->get_options(option, value);
}

/* ---- the client as a whole ---- */

static inline int mysql_server_init(int argc, char **argv, char **groups) {
  (void)argc;
  (void)argv;
  (void)groups;
  return 0;
}

static inline void mysql_server_end(void) {
  while (zm_plugins) {
    ZmPlugin *own = zm_plugins;
    zm_plugins = own->next;
    if (own->plugin->deinit) {
      own->plugin->deinit();
    }
    free(own->packet);
    free(own);
  }
  mysql_reset_server_public_key();
}

static inline int mysql_library_init(int argc, char **argv, char **groups) {
  return mysql_server_init(argc, argv, groups);
}

static inline void mysql_library_end(void) {
  mysql_server_end();
}

/* A program never contains the server itself. */
static inline int mysql_embedded(void) {
  return 0;
}

static inline bool mysql_thread_init(void) {
  return false;
}

static inline void mysql_thread_end(void) {
}

/* Threads can use different connections at the same time. */
static inline unsigned int mysql_thread_safe(void) {
  return 1;
}

static inline const char *mysql_get_client_info(void) {
  return LIBMYSQL_VERSION;
}

static inline unsigned long mysql_get_client_version(void) {
  return LIBMYSQL_VERSION_ID;
}

/* The trace that this function begins is only in debug builds of other clients. */
static inline void mysql_debug(const char *options) {
  (void)options;
}

/* Ask for a password on the terminal. The caller frees it. */
static inline char *get_tty_password(const char *question) {
  int64_t at[ZM_SLOTS] = {ZSQL_ADDRESS(question)};
  return ZSQL_POINTER(char *, zm_host(ZM_OP_PASSWORD, at));
}
#endif
