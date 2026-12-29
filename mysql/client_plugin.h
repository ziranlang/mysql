#ifndef MYSQL_CLIENT_PLUGIN_INCLUDED
#define MYSQL_CLIENT_PLUGIN_INCLUDED

/* Client plugins: those that come with the library, and authentication plugins that a
 * ZX program registers itself. */
#include <stdarg.h>
#include <stdlib.h>
#include "../mysql.h"

#define MYSQL_CLIENT_AUTHENTICATION_PLUGIN 2
#define MYSQL_CLIENT_TRACE_PLUGIN 3
#define MYSQL_CLIENT_TELEMETRY_PLUGIN 4
#define MYSQL_CLIENT_AUTHENTICATION_PLUGIN_INTERFACE_VERSION 0x0200
#define MYSQL_CLIENT_MAX_PLUGINS 5

#define CR_ERROR 0
#define CR_OK -1
#define CR_OK_HANDSHAKE_COMPLETE -2

#define MYSQL_CLIENT_PLUGIN_HEADER                                                     \
  int type;                                                                            \
  unsigned int interface_version;                                                      \
  const char *name;                                                                    \
  const char *author;                                                                  \
  const char *desc;                                                                    \
  unsigned int version[3];                                                             \
  const char *license;                                                                 \
  void *mysql_api;                                                                     \
  int (*init)(char *, size_t, int, va_list);                                           \
  int (*deinit)(void);                                                                 \
  int (*options)(const char *option, const void *);                                    \
  int (*get_options)(const char *option, void *);

struct st_mysql_client_plugin {
  MYSQL_CLIENT_PLUGIN_HEADER
};

struct MYSQL_PLUGIN_VIO_INFO {
  enum {
    MYSQL_VIO_INVALID,
    MYSQL_VIO_TCP,
    MYSQL_VIO_SOCKET,
    MYSQL_VIO_PIPE,
    MYSQL_VIO_MEMORY
  } protocol;

  int socket;
};

typedef struct MYSQL_PLUGIN_VIO {
  int (*read_packet)(struct MYSQL_PLUGIN_VIO *vio, unsigned char **buf);
  int (*write_packet)(struct MYSQL_PLUGIN_VIO *vio, const unsigned char *packet,
                      int packet_len);
  void (*info)(struct MYSQL_PLUGIN_VIO *vio, struct MYSQL_PLUGIN_VIO_INFO *info);
  enum net_async_status (*read_packet_nonblocking)(struct MYSQL_PLUGIN_VIO *vio,
                                                   unsigned char **buf, int *result);
  enum net_async_status (*write_packet_nonblocking)(struct MYSQL_PLUGIN_VIO *vio,
                                                    const unsigned char *pkt,
                                                    int pkt_len, int *result);
} MYSQL_PLUGIN_VIO;

struct auth_plugin_t {
  MYSQL_CLIENT_PLUGIN_HEADER
  int (*authenticate_user)(MYSQL_PLUGIN_VIO *vio, MYSQL *mysql);
  enum net_async_status (*authenticate_user_nonblocking)(MYSQL_PLUGIN_VIO *vio,
                                                         MYSQL *mysql, int *result);
};

typedef struct auth_plugin_t st_mysql_client_plugin_AUTHENTICATION;

#ifdef ZIRAN_MYSQL_ENGINE

/* A plugin of this program, or the record of one that belongs to the library. */
typedef struct zx_mysql_plugin {
  /* The provider calls RUN and keeps its own part in HANDLE, in this order. */
  zx_value run;
  int run_space;
  zx_value handle;
  int handle_space;
  struct zx_mysql_plugin *next;
  struct st_mysql_client_plugin *plugin, record;
  void *texts;
  MYSQL_PLUGIN_VIO vio;
  unsigned char *packet;
} zx_mysql_plugin;

static zx_mysql_plugin *zx_mysql_plugins;

static int zx_mysql_vio_read(MYSQL_PLUGIN_VIO *vio, unsigned char **buf) {
  zx_mysql_plugin *p =
      (zx_mysql_plugin *)(void *)((char *)vio - offsetof(zx_mysql_plugin, vio));
  int64_t at[ZM_SLOTS] = {ZM_read_packet};
  int length = (int)zx_mysql_call(ZM_OP_CHANNEL, at);
  free(p->packet);
  *buf = p->packet = ZM_POINTER(unsigned char *, at[1]);
  return length;
}

static enum net_async_status
zx_mysql_vio_read_nonblocking(MYSQL_PLUGIN_VIO *vio, unsigned char **buf, int *result) {
  zx_mysql_plugin *p =
      (zx_mysql_plugin *)(void *)((char *)vio - offsetof(zx_mysql_plugin, vio));
  int64_t at[ZM_SLOTS] = {ZM_read_packet, 0, 0, 1};
  enum net_async_status status =
      (enum net_async_status)zx_mysql_call(ZM_OP_CHANNEL, at);
  if (status != NET_ASYNC_NOT_READY) {
    free(p->packet);
    *buf = p->packet = ZM_POINTER(unsigned char *, at[1]);
    *result = (int)at[2];
  }
  return status;
}

static int zx_mysql_vio_write(MYSQL_PLUGIN_VIO *vio, const unsigned char *packet,
                              int packet_len) {
  int64_t at[ZM_SLOTS] = {ZM_write_packet, ZM_AT(packet), packet_len};
  (void)vio;
  return (int)zx_mysql_call(ZM_OP_CHANNEL, at);
}

static enum net_async_status zx_mysql_vio_write_nonblocking(MYSQL_PLUGIN_VIO *vio,
                                                            const unsigned char *packet,
                                                            int packet_len,
                                                            int *result) {
  int64_t at[ZM_SLOTS] = {ZM_write_packet, ZM_AT(packet), packet_len, 1};
  (void)vio;
  zx_mysql_call(ZM_OP_CHANNEL, at);
  *result = (int)at[2];
  return (enum net_async_status)at[0];
}

static void zx_mysql_vio_info(MYSQL_PLUGIN_VIO *vio,
                              struct MYSQL_PLUGIN_VIO_INFO *info) {
  int64_t at[ZM_SLOTS] = {ZM_info};
  (void)vio;
  zx_mysql_call(ZM_OP_CHANNEL, at);
  info->protocol = at[1];
  info->socket = (int)at[2];
}

/* A program cannot pass arguments of its own to a plugin, so the list is empty. */
static int zx_mysql_plugin_start(const struct st_mysql_client_plugin *p, char *error,
                                 size_t size, int argc, ...) {
  va_list args;
  va_start(args, argc);
  int status = p->init(error, size, argc, args);
  va_end(args);
  return status;
}

static void zx_mysql_plugin_event(double address) {
  int64_t *at = ZM_POINTER(int64_t *, address);
  zx_mysql_plugin *p = ZM_POINTER(zx_mysql_plugin *, at[0]);
  struct auth_plugin_t *auth = (struct auth_plugin_t *)p->plugin;
  MYSQL *m;
  int result = CR_ERROR;
  switch (at[1]) {
  case ZM_EVENT_PLUGIN_INIT:
    at[2] =
        zx_mysql_plugin_start(p->plugin, ZM_POINTER(char *, at[2]), (size_t)at[3], 0);
    break;
  case ZM_EVENT_PLUGIN_DEINIT:
    at[2] = p->plugin->deinit();
    break;
  case ZM_EVENT_PLUGIN_SET:
    at[2] = p->plugin->options(ZM_POINTER(const char *, at[2]),
                               ZM_POINTER(const void *, at[3]));
    break;
  case ZM_EVENT_PLUGIN_GET:
    at[2] = p->plugin->get_options(ZM_POINTER(const char *, at[2]),
                                   ZM_POINTER(void *, at[3]));
    break;
  case ZM_EVENT_PLUGIN_AUTHENTICATE:
    m = ZM_POINTER(MYSQL *, at[2]);
    zx_mysql_details(m);
    if (at[3]) {
      at[2] = auth->authenticate_user_nonblocking(&p->vio, m, &result);
      at[4] = result;
    } else {
      at[2] = auth->authenticate_user(&p->vio, m);
    }
    break;
  }
}

static inline struct st_mysql_client_plugin *
mysql_client_register_plugin(MYSQL *mysql, struct st_mysql_client_plugin *plugin) {
  zx_mysql_plugin *p = calloc(1, sizeof(zx_mysql_plugin));
  zx_mysql_start(mysql);
  if (!p) {
    zx_mysql_fail(mysql, 2008);
    return NULL;
  }
  p->run = zxv_callback(zx_mysql_plugin_event);
  p->plugin = plugin;
  p->vio.read_packet = zx_mysql_vio_read;
  p->vio.write_packet = zx_mysql_vio_write;
  p->vio.info = zx_mysql_vio_info;
  p->vio.read_packet_nonblocking = zx_mysql_vio_read_nonblocking;
  p->vio.write_packet_nonblocking = zx_mysql_vio_write_nonblocking;
  ZmPlugin in = {0};
  in.name = (uint64_t)ZM_AT(plugin->name);
  in.author = (uint64_t)ZM_AT(plugin->author);
  in.desc = (uint64_t)ZM_AT(plugin->desc);
  in.license = (uint64_t)ZM_AT(plugin->license);
  in.handle = (uint64_t)ZM_AT(p);
  in.type = plugin->type;
  in.interface_version = plugin->interface_version;
  memcpy(in.version, plugin->version, sizeof in.version);
  in.functions = (plugin->init ? ZM_PLUGIN_INIT : 0) |
                 (plugin->deinit ? ZM_PLUGIN_DEINIT : 0) |
                 (plugin->options ? ZM_PLUGIN_OPTIONS : 0) |
                 (plugin->get_options ? ZM_PLUGIN_GET_OPTIONS : 0);
  if (plugin->type == MYSQL_CLIENT_AUTHENTICATION_PLUGIN &&
      ((struct auth_plugin_t *)plugin)->authenticate_user_nonblocking) {
    in.functions |= ZM_PLUGIN_NONBLOCKING;
  }
  int64_t at[ZM_SLOTS] = {0, ZM_AT(&in)};
  if (!zx_mysql_run(mysql, ZM_OP_REGISTER, at)) {
    free(p);
    return NULL;
  }
  p->next = zx_mysql_plugins;
  zx_mysql_plugins = p;
  return plugin;
}

static inline struct st_mysql_client_plugin *
zx_mysql_plugin_of(MYSQL *m, int function, const char *name, int type) {
  ZmPlugin in = {0};
  int64_t at[ZM_SLOTS] = {0, function, ZM_AT(name), type, ZM_AT(&in)};
  zx_mysql_start(m);
  if (!zx_mysql_run(m, ZM_OP_PLUGIN, at)) {
    return NULL;
  }
  void *texts = ZM_POINTER(void *, at[2]);
  zx_mysql_plugin *p = zx_mysql_plugins;
  if (in.handle) {
    free(texts);
    return ZM_POINTER(zx_mysql_plugin *, in.handle)->plugin;
  }
  while (p && (!p->texts || p->record.type != in.type ||
               strcmp(p->record.name, ZM_POINTER(const char *, in.name)))) {
    p = p->next;
  }
  if (p) {
    free(texts);
    return &p->record;
  }
  p = calloc(1, sizeof(zx_mysql_plugin));
  if (!p) {
    free(texts);
    zx_mysql_fail(m, 2008);
    return NULL;
  }
  p->texts = texts;
  p->record.type = in.type;
  p->record.interface_version = in.interface_version;
  p->record.name = ZM_POINTER(const char *, in.name);
  p->record.author = ZM_POINTER(const char *, in.author);
  p->record.desc = ZM_POINTER(const char *, in.desc);
  p->record.license = ZM_POINTER(const char *, in.license);
  memcpy(p->record.version, in.version, sizeof in.version);
  p->next = zx_mysql_plugins;
  zx_mysql_plugins = p;
  return &p->record;
}

static inline struct st_mysql_client_plugin *
mysql_client_find_plugin(MYSQL *mysql, const char *name, int type) {
  return zx_mysql_plugin_of(mysql, ZM_mysql_client_find_plugin, name, type);
}

/* The library loads a plugin from the folder that the computer has for them. Arguments
 * for it cannot cross into the library. */
static inline struct st_mysql_client_plugin *
mysql_load_plugin_v(MYSQL *mysql, const char *name, int type, int argc, va_list args) {
  (void)args;
  if (argc) {
    zx_mysql_fail(mysql, 2059);
    snprintf(mysql->error_text, sizeof mysql->error_text,
             "Authentication plugin '%s' cannot be loaded: a ZX program cannot pass "
             "arguments to it",
             name);
    return NULL;
  }
  return zx_mysql_plugin_of(mysql, ZM_mysql_load_plugin, name, type);
}

static inline struct st_mysql_client_plugin *
mysql_load_plugin(MYSQL *mysql, const char *name, int type, int argc, ...) {
  va_list args;
  va_start(args, argc);
  struct st_mysql_client_plugin *p = mysql_load_plugin_v(mysql, name, type, argc, args);
  va_end(args);
  return p;
}

static inline int zx_mysql_plugin_option(const struct st_mysql_client_plugin *p,
                                         const char *option, const void *value,
                                         bool get) {
  int64_t at[ZM_SLOTS] = {0, 0, ZM_AT(option), ZM_AT(value), get};
  if (!p) {
    return 1;
  }
  at[0] = ZM_AT(p->name);
  at[1] = p->type;
  return (int)zx_mysql_call(ZM_OP_PLUGIN_OPTION, at);
}

static inline int mysql_plugin_options(struct st_mysql_client_plugin *plugin,
                                       const char *option, const void *value) {
  return zx_mysql_plugin_option(plugin, option, value, false);
}

static inline int mysql_plugin_get_option(struct st_mysql_client_plugin *plugin,
                                          const char *option, void *value) {
  return zx_mysql_plugin_option(plugin, option, value, true);
}
#endif
#endif
