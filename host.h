#ifndef ZIRAN_MYSQL_HOST_H
#define ZIRAN_MYSQL_HOST_H
#include <stdint.h>

/* What the client asks of the computer that it runs on. Everything about the protocol
 * is in the client itself. Each operation takes an array of slots, which hold numbers
 * and addresses in the memory of the program, and returns its result in the first. */
enum { ZM_SLOTS = 8 };

#define ZM_OPERATIONS(X)                                                               \
  X(CONNECT, connect)     /* handle, kind, host or path, port, own address */          \
  X(CONNECTED, connected) /* handle */                                                 \
  X(WAIT, wait)           /* handle, events, milliseconds, returns the events */       \
  X(READ, read)           /* handle, buffer, size */                                   \
  X(WRITE, write)         /* handle, data, size */                                     \
  X(SECURE, secure)       /* handle, ZmSecure */                                       \
  X(HANDSHAKE, handshake) /* handle */                                                 \
  X(PEER, peer)           /* handle, a ZM_PEER, name, returns text or bytes, size */   \
  X(PROBLEM, problem)     /* handle, returns the number, text */                       \
  X(STOP, stop)           /* handle, whose socket ends for both sides */               \
  X(CLOSE, close)         /* handle */                                                 \
  X(ENCRYPT, encrypt)     /* PEM key, data, size, returns bytes, size */               \
  X(FILE_OPEN, file_open) /* handle, path, its folder or 0, returns 0 or errno */      \
  X(FILE_READ, file_read) /* handle, buffer, size, returns the size or -errno */       \
  X(FILE_CLOSE, file_close)                                                            \
  X(FOLDER, folder)     /* path, returns the names of its files */                     \
  X(SERVICE, service)   /* DNS name, returns lines of priority, weight, port, host */  \
  X(PASSWORD, password) /* question, returns the text */                               \
  X(ABOUT, about)       /* a ZM_ABOUT, number of an error, returns text */             \
  X(CLOCK, clock)       /* returns milliseconds */

#define ZM_OPERATION_ID(name, function) ZM_OP_##name,

enum { ZM_OPERATIONS(ZM_OPERATION_ID) ZM_OP_COUNT };

#undef ZM_OPERATION_ID

enum { ZM_KIND_TCP = 1, ZM_KIND_UNIX };

/* What a socket waits for. */
enum { ZM_READABLE = 1, ZM_WRITABLE = 2 };

/* Results below zero of operations on a socket. PROBLEM tells more about a failure. */
enum { ZM_FAILED = -1, ZM_WAIT_READ = -2, ZM_WAIT_WRITE = -3 };

/* Settings of an encrypted connection. Texts are addresses, or 0. */
typedef struct {
  uint64_t name, ca, ca_path, cert, key, passphrase, crl, crl_path;
  uint64_t versions, ciphers, suites, session;
} ZmSecure;

enum {
  ZM_PEER_CIPHER = 1,
  ZM_PEER_VERSION,
  ZM_PEER_CERTIFICATE, /* DER */
  ZM_PEER_TRUST,       /* the reason why the certificate is not trusted, or 0 */
  ZM_PEER_NAME,        /* returns 1 if the certificate is for the given name */
  ZM_PEER_SESSION,     /* PEM */
  ZM_PEER_REUSED,
  ZM_PEER_DESCRIPTOR
};

enum {
  ZM_ABOUT_USER = 1,
  ZM_ABOUT_HOST,
  ZM_ABOUT_HOME,
  ZM_ABOUT_PROCESS,
  ZM_ABOUT_ERROR
};
#endif
