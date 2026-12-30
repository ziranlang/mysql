/* Sockets, TLS and files of the computer, for the client in mysql.h. A ZX program
 * reaches them through the native function mysql.host. The tests also link this file
 * with the client in one native program, where an address is an ordinary pointer. */
#include "host.h"
#include <errno.h>
#include <limits.h>
#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <arpa/inet.h>
#include <arpa/nameser.h>
#include <dirent.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <pwd.h>
#include <resolv.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <termios.h>
#include <unistd.h>
#include <openssl/err.h>
#include <openssl/evp.h>
#include <openssl/pem.h>
#include <openssl/rsa.h>
#include <openssl/ssl.h>
#include <openssl/x509v3.h>

enum { HOST_SOCKET = 1, HOST_FILE };

static void host_end(int kind, void *data);

#ifdef ZM_NATIVE
int64_t zm_host_call(int operation, int64_t *at);

static void *host_bytes(int64_t address, uint64_t size) {
  (void)size;
  return (void *)(intptr_t)address;
}

static const char *host_text(int64_t address) {
  return host_bytes(address, 1);
}

static int64_t host_copy(const void *data, size_t size) {
  char *to = data ? malloc(size + 1) : NULL;
  if (to) {
    memcpy(to, data, size);
    to[size] = 0;
  }
  return (int64_t)(intptr_t)to;
}

static bool host_keep(int64_t address, int kind, void *data) {
  (void)kind;
  *(void **)host_bytes(address, sizeof data) = data;
  return true;
}

static void *host_find(int64_t address, int kind) {
  (void)kind;
  return *(void **)host_bytes(address, sizeof(void *));
}

static void host_drop(int64_t address, int kind) {
  void **place = host_bytes(address, sizeof *place);
  if (*place) {
    host_end(kind, *place);
    *place = NULL;
  }
}
#else
#include "zx/memory.h"
#include "zx/runtime.h"

/* A copy of a text of the program. */
typedef struct HostText {
  struct HostText *next;
  char data[];
} HostText;

/* What a handle in the memory of the program holds until it ends. */
typedef struct {
  int kind;
  void *data;
} HostObject;

/* The program that the present operation works for. */
static _Thread_local ZxRuntime *host_runtime;
static _Thread_local HostText *host_texts;

static void host_forget_texts(void) {
  while (host_texts) {
    HostText *text = host_texts;
    host_texts = text->next;
    free(text);
  }
}

static _Noreturn void host_throw(const char *text) {
  ZxValue error = zx_utf8(host_runtime, text);
  host_forget_texts();
  zx_throw(host_runtime, error);
}

/* SIZE bytes of the program's memory. They can move when it gets more memory. */
static void *host_bytes(int64_t address, uint64_t size) {
  ZxMemory *m = &host_runtime->memory;
  if (!address) {
    return NULL;
  }
  if (address < 0 || (uint64_t)address > m->size ||
      size > m->size - (uint64_t)address) {
    host_forget_texts();
    zx_memory_trap(m);
  }
  return m->base + address;
}

/* A copy that lasts until the operation returns. */
static const char *host_text(int64_t address) {
  const char *view = host_bytes(address, 1);
  if (!view) {
    return NULL;
  }
  size_t space = (size_t)(host_runtime->memory.size - (uint64_t)address);
  size_t size = strnlen(view, space);
  /* A text without an end leaves the memory. */
  host_bytes(address, (uint64_t)size + 1);
  HostText *copy = malloc(sizeof *copy + size + 1);
  if (!copy) {
    host_throw("mysql.host is out of memory");
  }
  memcpy(copy->data, view, size + 1);
  copy->next = host_texts;
  host_texts = copy;
  return copy->data;
}

/* Memory of the program with a copy and a zero byte after it, or 0. */
static int64_t host_copy(const void *data, size_t size) {
  uint32_t address = data && size < UINT32_MAX / 2
                         ? zx_memory_alloc(&host_runtime->memory, (uint32_t)size + 1)
                         : 0;
  if (address) {
    char *to = host_bytes(address, (uint64_t)size + 1);
    memcpy(to, data, size);
    to[size] = 0;
  }
  return address;
}

static void object_drop(void *data) {
  HostObject *o = data;
  if (o->data) {
    host_end(o->kind, o->data);
  }
  free(o);
}

static const ZxClass host_class = {"mysql", object_drop, NULL};

static HostObject *object_at(int64_t address, int kind) {
  HostObject *o = host_bytes(address, 4)
                      ? zx_userdata_data(zx_memory_load_value(&host_runtime->memory,
                                                              (uint32_t)address),
                                         &host_class)
                      : NULL;
  return o && o->kind == kind ? o : NULL;
}

static bool host_keep(int64_t address, int kind, void *data) {
  HostObject *o = host_bytes(address, 4) ? malloc(sizeof *o) : NULL;
  if (!o) {
    host_end(kind, data);
    return false;
  }
  *o = (HostObject){kind, data};
  ZxValue handle = zx_userdata(host_runtime, &host_class, o, zx_void());
  zx_memory_store_value(&host_runtime->memory, (uint32_t)address, handle);
  return true;
}

static void *host_find(int64_t address, int kind) {
  HostObject *o = object_at(address, kind);
  return o ? o->data : NULL;
}

static void host_drop(int64_t address, int kind) {
  HostObject *o = object_at(address, kind);
  if (o && o->data) {
    host_end(kind, o->data);
    o->data = NULL;
  }
}
#endif

static int64_t host_copy_text(const char *text) {
  return host_copy(text, text ? strlen(text) : 0);
}

/* ---- sockets ---- */

typedef struct {
  int fd;
  /* The addresses of the host, and the next one to try. */
  struct addrinfo *found, *next, *own;
  SSL_CTX *context;
  SSL *ssl;
  long number;
  char problem[256];
} Socket;

static int64_t socket_problem(Socket *s, long number, const char *text) {
  s->number = number;
  snprintf(s->problem, sizeof s->problem, "%s", text);
  return ZM_FAILED;
}

static int64_t socket_errno(Socket *s) {
  int number = errno;
  return socket_problem(s, number, strerror(number));
}

static void socket_close(Socket *s) {
  if (s->fd >= 0) {
    close(s->fd);
    s->fd = -1;
  }
}

static void socket_end(Socket *s) {
  if (s->ssl) {
    SSL_free(s->ssl);
  }
  SSL_CTX_free(s->context);
  socket_close(s);
  if (s->found) {
    freeaddrinfo(s->found);
  }
  if (s->own) {
    freeaddrinfo(s->own);
  }
  free(s);
}

static void host_end(int kind, void *data) {
  if (kind == HOST_SOCKET) {
    socket_end(data);
  } else {
    fclose(data);
  }
}

static int socket_new(int family) {
  int fd = socket(family, SOCK_STREAM, 0);
  if (fd >= 0 && (fcntl(fd, F_SETFD, FD_CLOEXEC) < 0 ||
                  fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK) < 0)) {
    int number = errno;
    close(fd);
    errno = number;
    return -1;
  }
  return fd;
}

/* Begin to connect to the next address. */
static int64_t socket_next(Socket *s) {
  while (s->next) {
    const struct addrinfo *a = s->next;
    s->next = a->ai_next;
    socket_close(s);
    s->fd = socket_new(a->ai_family);
    if (s->fd < 0) {
      socket_errno(s);
      continue;
    }
    if (a->ai_family != AF_UNIX) {
      const int on = 1;
      setsockopt(s->fd, IPPROTO_TCP, TCP_NODELAY, &on, sizeof on);
      setsockopt(s->fd, SOL_SOCKET, SO_KEEPALIVE, &on, sizeof on);
    }
    const struct addrinfo *own = s->own;
    while (own && own->ai_family != a->ai_family) {
      own = own->ai_next;
    }
    if (s->own && (!own || bind(s->fd, own->ai_addr, own->ai_addrlen))) {
      if (!own) {
        errno = EADDRNOTAVAIL;
      }
      socket_errno(s);
      continue;
    }
    if (!connect(s->fd, a->ai_addr, a->ai_addrlen)) {
      return 0;
    }
    if (errno == EINPROGRESS || errno == EINTR) {
      return ZM_WAIT_WRITE;
    }
    socket_errno(s);
  }
  socket_close(s);
  return ZM_FAILED;
}

static int64_t socket_unix(Socket *s, const char *path) {
  struct sockaddr_un to = {.sun_family = AF_UNIX};
  size_t size = strlen(path);
  /* A path that starts with @ is a name without a file, as in the server's option. */
  bool abstract = path[0] == '@';
  if (size >= sizeof to.sun_path) {
    errno = ENAMETOOLONG;
    return socket_errno(s);
  }
  memcpy(to.sun_path, path, size);
  if (abstract) {
    to.sun_path[0] = 0;
  }
  s->fd = socket_new(AF_UNIX);
  if (s->fd < 0) {
    return socket_errno(s);
  }
  socklen_t length =
      (socklen_t)(offsetof(struct sockaddr_un, sun_path) + size + !abstract);
  /* A local socket either takes the connection now or has no room for it. */
  while (connect(s->fd, (struct sockaddr *)&to, length)) {
    if (errno == EAGAIN) {
      poll(NULL, 0, 5);
    } else if (errno != EINTR) {
      socket_errno(s);
      socket_close(s);
      return ZM_FAILED;
    }
  }
  return 0;
}

static int64_t socket_find(Socket *s, const char *host, int port, const char *own) {
  struct addrinfo hints = {.ai_family = AF_UNSPEC, .ai_socktype = SOCK_STREAM};
  char service[12];
  snprintf(service, sizeof service, "%d", port);
  int failed = getaddrinfo(host, service, &hints, &s->found);
  if (failed) {
    return socket_problem(s, failed, gai_strerror(failed));
  }
  if (own && (failed = getaddrinfo(own, NULL, &hints, &s->own))) {
    return socket_problem(s, failed, gai_strerror(failed));
  }
  s->next = s->found;
  return socket_next(s);
}

static void op_connect(int64_t *at) {
  Socket *s = calloc(1, sizeof *s);
  const char *host = host_text(at[2]), *own = host_text(at[4]);
  if (!s || !host) {
    free(s);
    at[0] = ZM_FAILED;
    return;
  }
  s->fd = -1;
  host_keep(at[0], HOST_SOCKET, s);
  at[0] = at[1] == ZM_KIND_UNIX ? socket_unix(s, host)
                                : socket_find(s, host, (int)at[3], own);
}

static Socket *socket_at(const int64_t *at) {
  Socket *s = host_find(at[0], HOST_SOCKET);
  return s && s->fd >= 0 ? s : NULL;
}

static int64_t socket_connected(Socket *s) {
  int number = 0;
  socklen_t size = sizeof number;
  struct pollfd p = {.fd = s->fd, .events = POLLOUT};
  if (!poll(&p, 1, 0)) {
    return ZM_WAIT_WRITE;
  }
  if (getsockopt(s->fd, SOL_SOCKET, SO_ERROR, &number, &size)) {
    number = errno;
  }
  if (!number) {
    return 0;
  }
  errno = number;
  socket_errno(s);
  return socket_next(s);
}

static void op_connected(int64_t *at) {
  Socket *s = socket_at(at);
  at[0] = s ? socket_connected(s) : ZM_FAILED;
}

static int64_t host_now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int64_t socket_wait(Socket *s, int64_t events, int64_t limit) {
  int64_t end = host_now() + limit;
  struct pollfd p = {.fd = s->fd,
                     .events = (short)((events & ZM_READABLE ? POLLIN : 0) |
                                       (events & ZM_WRITABLE ? POLLOUT : 0))};
  if ((events & ZM_READABLE) && s->ssl && SSL_pending(s->ssl)) {
    return ZM_READABLE;
  }
  for (;;) {
    int64_t left = limit < 0 ? -1 : end - host_now();
    int ready = poll(&p, 1, left > INT_MAX ? INT_MAX : left < -1 ? 0 : (int)left);
    if (ready > 0) {
      bool ended = (p.revents & (POLLERR | POLLHUP | POLLNVAL)) != 0;
      return (p.revents & POLLIN || ended ? events & ZM_READABLE : 0) |
             (p.revents & POLLOUT || ended ? events & ZM_WRITABLE : 0);
    }
    if (!ready && limit >= 0 && host_now() >= end) {
      return 0;
    }
    if (ready < 0 && errno != EINTR) {
      return socket_errno(s);
    }
  }
}

static void op_wait(int64_t *at) {
  Socket *s = socket_at(at);
  at[0] = s ? socket_wait(s, at[1], at[2]) : ZM_FAILED;
}

/* ---- TLS ---- */

static int64_t tls_problem(Socket *s, const char *what) {
  unsigned long number = ERR_get_error();
  char text[200] = "";
  if (number) {
    const char *reason = ERR_reason_error_string(number);
    snprintf(text, sizeof text, "%s", reason ? reason : "unknown TLS error");
  }
  ERR_clear_error();
  s->number = (long)number;
  snprintf(s->problem, sizeof s->problem, "%s%s%s", what, *what && *text ? ": " : "",
           text);
  return ZM_FAILED;
}

/* OpenSSL writes with write(), which would end the program when the server is gone. */
static int tls_send(BIO *bio, const char *data, int size) {
  Socket *s = BIO_get_data(bio);
  ssize_t count = send(s->fd, data, (size_t)size, MSG_NOSIGNAL);
  BIO_clear_retry_flags(bio);
  if (count < 0 && (errno == EAGAIN || errno == EINTR)) {
    BIO_set_retry_write(bio);
  }
  return (int)count;
}

static int tls_receive(BIO *bio, char *data, int size) {
  Socket *s = BIO_get_data(bio);
  ssize_t count = recv(s->fd, data, (size_t)size, 0);
  BIO_clear_retry_flags(bio);
  if (count < 0 && (errno == EAGAIN || errno == EINTR)) {
    BIO_set_retry_read(bio);
  } else if (!count) {
    BIO_set_flags(bio, BIO_FLAGS_IN_EOF);
  }
  return (int)count;
}

static long tls_control(BIO *bio, int command, long number, void *data) {
  (void)number;
  (void)data;
  return command == BIO_CTRL_FLUSH ||
         (command == BIO_CTRL_EOF && BIO_test_flags(bio, BIO_FLAGS_IN_EOF));
}

static BIO *tls_channel(Socket *s) {
  static BIO_METHOD *method;
  if (!method) {
    method = BIO_meth_new(BIO_get_new_index() | BIO_TYPE_SOURCE_SINK, "mysql");
    if (!method || !BIO_meth_set_write(method, tls_send) ||
        !BIO_meth_set_read(method, tls_receive) ||
        !BIO_meth_set_ctrl(method, tls_control)) {
      return NULL;
    }
  }
  BIO *bio = BIO_new(method);
  if (bio) {
    BIO_set_data(bio, s);
    BIO_set_init(bio, 1);
  }
  return bio;
}

static bool tls_is_address(const char *name) {
  unsigned char bytes[16];
  return inet_pton(AF_INET, name, bytes) == 1 || inet_pton(AF_INET6, name, bytes) == 1;
}

/* The versions of a list such as TLSv1.2,TLSv1.3. Older ones are not safe. */
static bool tls_versions(SSL_CTX *c, const char *list) {
  bool v12 = !list, v13 = !list;
  while (list && *list) {
    size_t size = strcspn(list, ", ");
    if (size == 7 && !strncasecmp(list, "TLSv1.2", 7)) {
      v12 = true;
    } else if (size == 7 && !strncasecmp(list, "TLSv1.3", 7)) {
      v13 = true;
    }
    list += size;
    list += strspn(list, ", ");
  }
  return (v12 || v13) &&
         SSL_CTX_set_min_proto_version(c, v12 ? TLS1_2_VERSION : TLS1_3_VERSION) &&
         SSL_CTX_set_max_proto_version(c, v13 ? TLS1_3_VERSION : TLS1_2_VERSION);
}

static int tls_passphrase(char *buffer, int size, int writing, void *data) {
  const char *text = data;
  size_t length = text ? strlen(text) : 0;
  (void)writing;
  if (!length || length > (size_t)size) {
    return 0;
  }
  memcpy(buffer, text, length);
  return (int)length;
}

static int64_t tls_files(Socket *s, const ZmSecure *in) {
  SSL_CTX *c = s->context;
  const char *ca = host_text((int64_t)in->ca);
  const char *ca_path = host_text((int64_t)in->ca_path);
  const char *cert = host_text((int64_t)in->cert), *key = host_text((int64_t)in->key);
  const char *crl = host_text((int64_t)in->crl);
  const char *crl_path = host_text((int64_t)in->crl_path);
  /* One file can have both the certificate and its key. */
  const char *key_file = key ? key : cert, *cert_file = cert ? cert : key;
  if (ca || ca_path) {
    if (!SSL_CTX_load_verify_locations(c, ca, ca_path)) {
      return tls_problem(s, "The CA certificates cannot be read");
    }
  } else if (!SSL_CTX_set_default_verify_paths(c)) {
    return tls_problem(s, "The CA certificates of this computer cannot be read");
  }
  if (cert_file) {
    SSL_CTX_set_default_passwd_cb(c, tls_passphrase);
    SSL_CTX_set_default_passwd_cb_userdata(
        c, (void *)(uintptr_t)host_text((int64_t)in->passphrase));
    if (SSL_CTX_use_certificate_chain_file(c, cert_file) != 1) {
      return tls_problem(s, "The client certificate cannot be read");
    }
    if (SSL_CTX_use_PrivateKey_file(c, key_file, SSL_FILETYPE_PEM) != 1 ||
        SSL_CTX_check_private_key(c) != 1) {
      return tls_problem(s, "The key of the client certificate cannot be used");
    }
  }
  if (crl || crl_path) {
    X509_STORE *store = SSL_CTX_get_cert_store(c);
    if (!X509_STORE_load_locations(store, crl, crl_path) ||
        !X509_STORE_set_flags(store,
                              X509_V_FLAG_CRL_CHECK | X509_V_FLAG_CRL_CHECK_ALL)) {
      return tls_problem(s, "The list of revoked certificates cannot be read");
    }
  }
  return 0;
}

static int64_t tls_session(Socket *s, const char *text) {
  BIO *in = BIO_new_mem_buf(text, -1);
  SSL_SESSION *session = in ? PEM_read_bio_SSL_SESSION(in, NULL, NULL, NULL) : NULL;
  int used = session && SSL_set_session(s->ssl, session);
  SSL_SESSION_free(session);
  BIO_free(in);
  /* A new session replaces one that does not work. */
  ERR_clear_error();
  return used;
}

/* Prepare TLS on a connected socket. The certificate is only judged by op_peer, since
 * a client can also trust a server that proves that it knows the password. */
static int64_t tls_start(Socket *s, const ZmSecure *in) {
  const char *name = host_text((int64_t)in->name);
  const char *ciphers = host_text((int64_t)in->ciphers);
  const char *suites = host_text((int64_t)in->suites);
  const char *session = host_text((int64_t)in->session);
  ERR_clear_error();
  s->context = SSL_CTX_new(TLS_client_method());
  if (!s->context) {
    return tls_problem(s, "TLS is not available");
  }
  SSL_CTX_set_verify(s->context, SSL_VERIFY_NONE, NULL);
  SSL_CTX_set_mode(s->context,
                   SSL_MODE_ENABLE_PARTIAL_WRITE | SSL_MODE_ACCEPT_MOVING_WRITE_BUFFER);
  SSL_CTX_set_session_cache_mode(s->context, SSL_SESS_CACHE_CLIENT);
  if (!tls_versions(s->context, host_text((int64_t)in->versions))) {
    return tls_problem(s, "TLS version is invalid");
  }
  if (tls_files(s, in)) {
    return ZM_FAILED;
  }
  if ((ciphers && !SSL_CTX_set_cipher_list(s->context, ciphers)) ||
      (suites && !SSL_CTX_set_ciphersuites(s->context, suites))) {
    return tls_problem(s, "The TLS ciphers cannot be used");
  }
  s->ssl = SSL_new(s->context);
  BIO *bio = s->ssl ? tls_channel(s) : NULL;
  if (!bio) {
    return tls_problem(s, "TLS is not available");
  }
  SSL_set_bio(s->ssl, bio, bio);
  if (name && *name && !tls_is_address(name) &&
      !SSL_set_tlsext_host_name(s->ssl, name)) {
    return tls_problem(s, "The name of the server cannot be used for TLS");
  }
  if (session) {
    tls_session(s, session);
  }
  SSL_set_connect_state(s->ssl);
  return 0;
}

static void op_secure(int64_t *at) {
  Socket *s = socket_at(at);
  ZmSecure in;
  memcpy(&in, host_bytes(at[1], sizeof in), sizeof in);
  at[0] = s && !s->ssl ? tls_start(s, &in) : ZM_FAILED;
}

/* What the socket has to wait for after a TLS call returned STATUS, or the problem. */
static int64_t tls_status(Socket *s, int status) {
  int number = errno;
  switch (SSL_get_error(s->ssl, status)) {
  case SSL_ERROR_WANT_READ:
    return ZM_WAIT_READ;
  case SSL_ERROR_WANT_WRITE:
    return ZM_WAIT_WRITE;
  case SSL_ERROR_ZERO_RETURN:
    return 0;
  case SSL_ERROR_SYSCALL:
    if (!ERR_peek_error()) {
      errno = number ? number : ECONNRESET;
      return socket_errno(s);
    }
    break;
  }
  return tls_problem(s, "");
}

static void op_handshake(int64_t *at) {
  Socket *s = socket_at(at);
  if (!s || !s->ssl) {
    at[0] = ZM_FAILED;
    return;
  }
  ERR_clear_error();
  errno = 0;
  int status = SSL_do_handshake(s->ssl);
  if (status == 1) {
    at[0] = 0;
    return;
  }
  at[0] = tls_status(s, status);
  if (!at[0]) {
    at[0] = socket_problem(s, ECONNRESET, "The server ended the connection");
  }
}

static void op_read(int64_t *at) {
  Socket *s = socket_at(at);
  size_t size = at[2] > INT_MAX ? INT_MAX : (size_t)at[2], done = 0;
  void *to = host_bytes(at[1], size);
  if (!s) {
    at[0] = ZM_FAILED;
    return;
  }
  errno = 0;
  if (s->ssl) {
    ERR_clear_error();
    int status = SSL_read_ex(s->ssl, to, size, &done);
    at[0] = status ? (int64_t)done : tls_status(s, status);
    return;
  }
  ssize_t count;
  do {
    count = recv(s->fd, to, size, 0);
  } while (count < 0 && errno == EINTR);
  at[0] = count >= 0 ? count : errno == EAGAIN ? ZM_WAIT_READ : socket_errno(s);
}

static void op_write(int64_t *at) {
  Socket *s = socket_at(at);
  size_t size = at[2] > INT_MAX ? INT_MAX : (size_t)at[2], done = 0;
  const void *from = host_bytes(at[1], size);
  if (!s) {
    at[0] = ZM_FAILED;
    return;
  }
  errno = 0;
  if (s->ssl) {
    ERR_clear_error();
    int status = SSL_write_ex(s->ssl, from, size, &done);
    at[0] = status ? (int64_t)done : tls_status(s, status);
    if (!at[0]) {
      at[0] = socket_problem(s, EPIPE, strerror(EPIPE));
    }
    return;
  }
  ssize_t count;
  do {
    count = send(s->fd, from, size, MSG_NOSIGNAL);
  } while (count < 0 && errno == EINTR);
  at[0] = count >= 0 ? count : errno == EAGAIN ? ZM_WAIT_WRITE : socket_errno(s);
}

/* The bytes that a memory BIO has. */
static int64_t tls_give(BIO *out, int written, int64_t *size) {
  char *data = NULL;
  long length = written ? BIO_get_mem_data(out, &data) : 0;
  *size = length;
  int64_t address = length > 0 ? host_copy(data, (size_t)length) : 0;
  BIO_free(out);
  return address;
}

static int64_t tls_certificate(SSL *ssl, int64_t *size) {
  X509 *peer = SSL_get1_peer_certificate(ssl);
  BIO *out = BIO_new(BIO_s_mem());
  int64_t address = tls_give(out, peer && out && i2d_X509_bio(out, peer), size);
  X509_free(peer);
  return address;
}

static int64_t tls_export(SSL *ssl, int64_t *size) {
  SSL_SESSION *session = SSL_get1_session(ssl);
  BIO *out = BIO_new(BIO_s_mem());
  int64_t address = tls_give(out,
                             session && out && SSL_SESSION_is_resumable(session) &&
                                 PEM_write_bio_SSL_SESSION(out, session),
                             size);
  SSL_SESSION_free(session);
  return address;
}

static int64_t tls_named(SSL *ssl, const char *name) {
  X509 *peer = SSL_get1_peer_certificate(ssl);
  int same = peer && name &&
             (tls_is_address(name) ? X509_check_ip_asc(peer, name, 0)
                                   : X509_check_host(peer, name, 0, 0, NULL)) == 1;
  X509_free(peer);
  return same;
}

static void op_peer(int64_t *at) {
  Socket *s = socket_at(at);
  int64_t kind = at[1], size = 0, result = 0;
  if (kind == ZM_PEER_DESCRIPTOR) {
    at[0] = s ? s->fd : -1;
    return;
  }
  if (s && s->ssl) {
    long trust;
    switch (kind) {
    case ZM_PEER_CIPHER:
      result = host_copy_text(SSL_get_cipher_name(s->ssl));
      break;
    case ZM_PEER_VERSION:
      result = host_copy_text(SSL_get_version(s->ssl));
      break;
    case ZM_PEER_CERTIFICATE:
      result = tls_certificate(s->ssl, &size);
      break;
    case ZM_PEER_TRUST:
      trust = SSL_get_verify_result(s->ssl);
      if (trust != X509_V_OK) {
        result = host_copy_text(X509_verify_cert_error_string(trust));
      }
      break;
    case ZM_PEER_NAME:
      result = tls_named(s->ssl, host_text(at[2]));
      break;
    case ZM_PEER_SESSION:
      result = tls_export(s->ssl, &size);
      break;
    case ZM_PEER_REUSED:
      result = SSL_session_reused(s->ssl);
      break;
    }
  }
  at[0] = result;
  at[1] = size;
}

static void op_problem(int64_t *at) {
  Socket *s = host_find(at[0], HOST_SOCKET);
  at[0] = s ? s->number : ENOMEM;
  at[1] = host_copy_text(s ? s->problem : strerror(ENOMEM));
}

/* Every operation on the socket fails from now on, also one in another thread. */
static void op_stop(int64_t *at) {
  Socket *s = socket_at(at);
  at[0] = s ? shutdown(s->fd, SHUT_RDWR) : ZM_FAILED;
}

static void op_close(int64_t *at) {
  Socket *s = socket_at(at);
  if (s && s->ssl) {
    /* Tell the server, but do not wait for its answer. */
    ERR_clear_error();
    SSL_shutdown(s->ssl);
    ERR_clear_error();
  }
  host_drop(at[0], HOST_SOCKET);
}

/* Encrypt a password with the public key of a server. */
static void op_encrypt(int64_t *at) {
  const char *text = host_text(at[0]);
  size_t in_size = (size_t)at[2], size = 0;
  const unsigned char *data = host_bytes(at[1], in_size);
  unsigned char *result = NULL;
  BIO *in = text ? BIO_new_mem_buf(text, -1) : NULL;
  EVP_PKEY *key = in ? PEM_read_bio_PUBKEY(in, NULL, NULL, NULL) : NULL;
  EVP_PKEY_CTX *c = key ? EVP_PKEY_CTX_new(key, NULL) : NULL;
  at[0] = at[1] = 0;
  if (c && EVP_PKEY_is_a(key, "RSA") && EVP_PKEY_encrypt_init(c) > 0 &&
      EVP_PKEY_CTX_set_rsa_padding(c, RSA_PKCS1_OAEP_PADDING) > 0 &&
      EVP_PKEY_encrypt(c, NULL, &size, data, in_size) > 0 && (result = malloc(size)) &&
      EVP_PKEY_encrypt(c, result, &size, data, in_size) > 0) {
    at[0] = host_copy(result, size);
    at[1] = (int64_t)size;
  }
  free(result);
  EVP_PKEY_CTX_free(c);
  EVP_PKEY_free(key);
  BIO_free(in);
  ERR_clear_error();
}

/* ---- files ---- */

/* Whether a file is in a folder, after all links. */
static bool is_inside(const char *path, const char *folder) {
  char *file = realpath(path, NULL), *place = realpath(folder, NULL);
  size_t size = place ? strlen(place) : 0;
  bool inside = file && place && !strncmp(file, place, size) &&
                (file[size] == '/' || (size && place[size - 1] == '/'));
  free(file);
  free(place);
  return inside;
}

static void op_file_open(int64_t *at) {
  const char *path = host_text(at[1]), *folder = host_text(at[2]);
  struct stat about;
  if (path && folder && !is_inside(path, folder)) {
    at[0] = EACCES;
    return;
  }
  int fd = path ? open(path, O_RDONLY | O_CLOEXEC) : -1;
  FILE *file = NULL;
  if (fd >= 0 && fstat(fd, &about)) {
    close(fd);
    fd = -1;
  } else if (fd >= 0 && S_ISDIR(about.st_mode)) {
    close(fd);
    fd = -1;
    errno = EISDIR;
  }
  if (fd >= 0) {
    file = fdopen(fd, "rb");
  }
  if (!file) {
    at[0] = path ? errno : ENOENT;
    return;
  }
  host_keep(at[0], HOST_FILE, file);
  at[0] = 0;
}

static void op_file_read(int64_t *at) {
  FILE *file = host_find(at[0], HOST_FILE);
  size_t size = (size_t)at[2];
  void *to = host_bytes(at[1], size);
  if (!file) {
    at[0] = -EBADF;
    return;
  }
  size_t count = fread(to, 1, size, file);
  at[0] = !count && ferror(file) ? -EIO : (int64_t)count;
}

static void op_file_close(int64_t *at) {
  host_drop(at[0], HOST_FILE);
}

static int by_name(const struct dirent **a, const struct dirent **b) {
  return strcmp((*a)->d_name, (*b)->d_name);
}

static bool append(char **text, size_t *size, const char *part) {
  size_t more = strlen(part);
  char *grown = realloc(*text, *size + more + 1);
  if (!grown) {
    return false;
  }
  memcpy(grown + *size, part, more + 1);
  *text = grown;
  *size += more;
  return true;
}

/* The names in a folder, one on each line. */
static void op_folder(int64_t *at) {
  const char *path = host_text(at[0]);
  struct dirent **found = NULL;
  int count = path ? scandir(path, &found, NULL, by_name) : -1;
  char *text = NULL;
  size_t size = 0;
  for (int i = 0; i < count; i++) {
    if (!strchr(found[i]->d_name, '\n') && append(&text, &size, found[i]->d_name)) {
      append(&text, &size, "\n");
    }
    free(found[i]);
  }
  free(found);
  at[0] = host_copy_text(text);
  free(text);
}

/* ---- the computer ---- */

static int dns_number(const unsigned char *data) {
  return data[0] << 8 | data[1];
}

static void op_service(int64_t *at) {
  const char *name = host_text(at[0]);
  unsigned char reply[NS_MAXMSG];
  struct __res_state state;
  char *text = NULL;
  size_t size = 0;
  int length = -1;
  memset(&state, 0, sizeof state);
  if (name && !res_ninit(&state)) {
    length = res_nquery(&state, name, ns_c_in, ns_t_srv, reply, sizeof reply);
    res_nclose(&state);
  }
  if (length > (int)sizeof reply) {
    length = -1;
  }
  /* A header of 12 bytes begins the answer, with the numbers of questions and records.
   */
  const unsigned char *at_record = reply + 12,
                      *end = reply + (length < 12 ? 12 : length);
  int questions = length < 12 ? 0 : dns_number(reply + 4);
  int records = length < 12 ? 0 : questions + dns_number(reply + 6);
  for (int i = 0; i < records; i++) {
    int skipped = dn_skipname(at_record, end), rest = i < questions ? 4 : 10;
    if (skipped < 0 || end - at_record < skipped + rest) {
      break;
    }
    const unsigned char *head = at_record + skipped, *data = head + rest;
    at_record = data;
    if (i < questions) {
      continue;
    }
    int type = dns_number(head), part = dns_number(head + 8);
    if (part > end - data) {
      break;
    }
    at_record = data + part;
    char host[NS_MAXDNAME], line[NS_MAXDNAME + 40];
    if (type == ns_t_srv && part >= 7 &&
        dn_expand(reply, end, data + 6, host, sizeof host) >= 0) {
      snprintf(line, sizeof line, "%d %d %d %s\n", dns_number(data),
               dns_number(data + 2), dns_number(data + 4), host);
      append(&text, &size, line);
    }
  }
  at[0] = host_copy_text(text);
  free(text);
}

static void op_password(int64_t *at) {
  const char *question = host_text(at[0]);
  FILE *terminal = fopen("/dev/tty", "r+");
  FILE *in = terminal ? terminal : stdin, *out = terminal ? terminal : stderr;
  struct termios shown, hidden;
  char text[512];
  fputs(question ? question : "Enter password: ", out);
  fflush(out);
  bool quiet = !tcgetattr(fileno(in), &shown);
  if (quiet) {
    hidden = shown;
    hidden.c_lflag &= (tcflag_t) ~(ECHO | ISIG | ICANON);
    hidden.c_lflag |= ICANON;
    tcsetattr(fileno(in), TCSADRAIN, &hidden);
  }
  bool given = fgets(text, sizeof text, in) != NULL;
  if (quiet) {
    tcsetattr(fileno(in), TCSADRAIN, &shown);
    fputc('\n', out);
  }
  if (terminal) {
    fclose(terminal);
  }
  text[given ? strcspn(text, "\r\n") : 0] = 0;
  at[0] = host_copy_text(text);
  OPENSSL_cleanse(text, sizeof text);
}

static void op_about(int64_t *at) {
  char text[256] = "";
  const struct passwd *account;
  const char *found = NULL;
  switch (at[0]) {
  case ZM_ABOUT_USER:
    account = getpwuid(geteuid());
    found = account ? account->pw_name : getenv("USER");
    break;
  case ZM_ABOUT_HOME:
    found = getenv("HOME");
    break;
  case ZM_ABOUT_HOST:
    found = gethostname(text, sizeof text - 1) ? NULL : text;
    break;
  case ZM_ABOUT_PROCESS:
    snprintf(text, sizeof text, "%ld", (long)getpid());
    found = text;
    break;
  case ZM_ABOUT_ERROR:
    found = strerror((int)at[1]);
    break;
  }
  at[0] = host_copy_text(found);
}

static void op_clock(int64_t *at) {
  at[0] = host_now();
}

#define HOST_ENTRY(name, function) op_##function,
static void (*const operations[])(int64_t *) = {ZM_OPERATIONS(HOST_ENTRY)};

#ifdef ZM_NATIVE
int64_t zm_host_call(int operation, int64_t *at) {
  operations[operation](at);
  return at[0];
}
#else
static ZxValue host_native(ZxRuntime *r, ZxValue self, const ZxValue *args,
                           size_t count) {
  (void)self;
  if (count != 2 || args[0].type != ZX_NUMBER || !(args[0].number >= 0) ||
      args[0].number >= ZM_OP_COUNT || args[1].type != ZX_NUMBER ||
      !(args[1].number > 0 && args[1].number <= UINT32_MAX)) {
    zx_throw(r, zx_utf8(r, "mysql.host: unknown operation"));
  }
  int64_t address = (int64_t)args[1].number, at[ZM_SLOTS];
  host_runtime = r;
  memcpy(at, host_bytes(address, sizeof at), sizeof at);
  operations[(int)args[0].number](at);
  memcpy(host_bytes(address, sizeof at), at, sizeof at);
  host_forget_texts();
  return zx_number((double)at[0]);
}

void zx_mysql_host_register(ZxRuntime *r, void *platform) {
  (void)platform;
  zx_register_native(r, "mysql.host", host_native);
}
#endif
