#ifndef ZIRAN_MYSQL_DIGEST_H
#define ZIRAN_MYSQL_DIGEST_H

/* What authentication plugins compute from a password. */
#include "../../crypto/digest32.h"
#include "../../crypto/sha512.h"
#include "wire.h"

/* The SHA-1 (20 bytes) or SHA-256 (32 bytes) digest of two parts. */
static inline bool zm_digest(int size, const void *first, size_t first_size,
                             const void *second, size_t second_size,
                             unsigned char *out) {
  ZsqlBuffer all = {0};
  uint32_t words[8];
  zsql_put(&all, first, first_size);
  zsql_put(&all, second, second_size);
  bool done = !all.failed;
  if (done) {
    zx_digest32_words(size == 20 ? ZX_CRYPTO_SHA1 : ZX_CRYPTO_SHA256, all.data,
                      all.size, words);
    for (int i = 0; i < size; i++) {
      out[i] = (unsigned char)(words[i / 4] >> (24 - 8 * (i % 4)));
    }
  }
  zsql_drop(&all);
  return done;
}

/* HMAC-SHA-512 with a key that is already padded to a block. */
static inline void zm_hmac512(const unsigned char key[128], const unsigned char *data,
                              size_t size, unsigned char out[64]) {
  unsigned char inner[128 + 128], outer[128 + 64];
  for (int i = 0; i < 128; i++) {
    inner[i] = key[i] ^ 0x36;
    outer[i] = key[i] ^ 0x5c;
  }
  memcpy(inner + 128, data, size);
  zx_sha512_bytes(inner, 128 + size, outer + 128);
  zx_sha512_bytes(outer, sizeof outer, out);
  zsql_wipe(inner, sizeof inner);
  zsql_wipe(outer, sizeof outer);
}

/* The first 32 bytes of PBKDF2 with HMAC-SHA-512. The salt has at most 64 bytes. */
static inline void zm_pbkdf2(const char *password, const unsigned char *salt,
                             size_t salt_size, uint32_t rounds, unsigned char out[32]) {
  unsigned char key[128] = {0}, block[128], sum[64], part[64];
  size_t length = strlen(password);
  if (length > sizeof key) {
    zx_sha512_bytes((const uint8_t *)password, length, key);
  } else {
    memcpy(key, password, length);
  }
  memcpy(block, salt, salt_size);
  memcpy(block + salt_size, "\0\0\0\1", 4);
  zm_hmac512(key, block, salt_size + 4, part);
  memcpy(sum, part, sizeof sum);
  while (--rounds) {
    zm_hmac512(key, part, sizeof part, part);
    for (int i = 0; i < 64; i++) {
      sum[i] ^= part[i];
    }
  }
  memcpy(out, sum, 32);
  zsql_wipe(key, sizeof key);
  zsql_wipe(sum, sizeof sum);
  zsql_wipe(part, sizeof part);
}

/* ---- Ed25519 signatures (RFC 8032) ---- */

/* A number modulo 2^255 - 19 in 16 parts of 16 bits. Between operations a part can be
 * a little larger or negative. Nothing here depends on the value of a secret: neither
 * a branch nor an address. */
typedef struct {
  int64_t part[16];
} ZmField;

typedef struct {
  ZmField x, y, z, t;
} ZmPoint;

static inline void zm_field_carry(ZmField *a) {
  for (int round = 0; round < 2; round++) {
    for (int i = 0; i < 16; i++) {
      int64_t carry = a->part[i] >> 16;
      a->part[i] -= carry * 65536;
      if (i < 15) {
        a->part[i + 1] += carry;
      } else {
        /* 2^256 is 38 more than a multiple of the prime. */
        a->part[0] += 38 * carry;
      }
    }
  }
}

static inline void zm_field_add(ZmField *out, const ZmField *a, const ZmField *b) {
  for (int i = 0; i < 16; i++) {
    out->part[i] = a->part[i] + b->part[i];
  }
}

static inline void zm_field_subtract(ZmField *out, const ZmField *a, const ZmField *b) {
  for (int i = 0; i < 16; i++) {
    out->part[i] = a->part[i] - b->part[i];
  }
}

static inline void zm_field_multiply(ZmField *out, const ZmField *a, const ZmField *b) {
  int64_t wide[32] = {0};
  for (int i = 0; i < 16; i++) {
    for (int j = 0; j < 16; j++) {
      wide[i + j] += a->part[i] * b->part[j];
    }
  }
  for (int i = 0; i < 16; i++) {
    out->part[i] = wide[i] + 38 * wide[i + 16];
  }
  zm_field_carry(out);
}

/* The inverse of A, which is A to the power of the prime minus two. */
static inline void zm_field_invert(ZmField *out, const ZmField *a) {
  ZmField power = *a;
  for (int bit = 253; bit >= 0; bit--) {
    zm_field_multiply(&power, &power, &power);
    if (bit != 2 && bit != 4) {
      zm_field_multiply(&power, &power, a);
    }
  }
  *out = power;
}

/* The 32 bytes of a number, fully reduced. */
static inline void zm_field_bytes(unsigned char out[32], const ZmField *a) {
  ZmField now = *a, less;
  for (int i = 0; i < 2; i++) {
    zm_field_carry(&now);
  }
  /* Subtract the prime where the result is not negative, at most twice. */
  for (int round = 0; round < 2; round++) {
    int64_t borrow = 0;
    for (int i = 0; i < 16; i++) {
      int64_t prime = i == 0 ? 0xffed : i == 15 ? 0x7fff : 0xffff;
      int64_t part = now.part[i] - prime + borrow;
      borrow = part >> 16;
      less.part[i] = part & 0xffff;
    }
    /* BORROW is -1 when NOW was already less than the prime. */
    for (int i = 0; i < 16; i++) {
      now.part[i] = (now.part[i] & borrow) | (less.part[i] & ~borrow);
    }
  }
  for (int i = 0; i < 16; i++) {
    out[2 * i] = (unsigned char)now.part[i];
    out[2 * i + 1] = (unsigned char)(now.part[i] >> 8);
  }
}

/* The sum of two points of the curve, also when they are equal. */
static inline void zm_point_add(ZmPoint *out, const ZmPoint *p, const ZmPoint *q) {
  static const ZmField twice_d = {{0xf159, 0x26b2, 0x9b94, 0xebd6, 0xb156, 0x8283,
                                   0x149a, 0x00e0, 0xd130, 0xeef3, 0x80f2, 0x198e,
                                   0xfce7, 0x56df, 0xd9dc, 0x2406}};
  ZmField a, b, c, d, e, f, g, h, one, two;
  zm_field_subtract(&one, &p->y, &p->x);
  zm_field_subtract(&two, &q->y, &q->x);
  zm_field_multiply(&a, &one, &two);
  zm_field_add(&one, &p->y, &p->x);
  zm_field_add(&two, &q->y, &q->x);
  zm_field_multiply(&b, &one, &two);
  zm_field_multiply(&c, &p->t, &q->t);
  zm_field_multiply(&c, &c, &twice_d);
  zm_field_multiply(&d, &p->z, &q->z);
  zm_field_add(&d, &d, &d);
  zm_field_subtract(&e, &b, &a);
  zm_field_subtract(&f, &d, &c);
  zm_field_add(&g, &d, &c);
  zm_field_add(&h, &b, &a);
  zm_field_multiply(&out->x, &e, &f);
  zm_field_multiply(&out->y, &g, &h);
  zm_field_multiply(&out->z, &f, &g);
  zm_field_multiply(&out->t, &e, &h);
}

/* The bytes of SCALAR times the base point. */
static inline void zm_point_of(unsigned char out[32], const unsigned char scalar[32]) {
  static const ZmPoint base = {
      {{0xd51a, 0x8f25, 0x2d60, 0xc956, 0xa7b2, 0x9525, 0xc760, 0x692c, 0xdc5c, 0xfdd6,
        0xe231, 0xc0a4, 0x53fe, 0xcd6e, 0x36d3, 0x2169}},
      {{0x6658, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666,
        0x6666, 0x6666, 0x6666, 0x6666, 0x6666, 0x6666}},
      {{1}},
      {{0xdda3, 0xa5b7, 0x8ab3, 0x6dde, 0x52f5, 0x7751, 0x9f80, 0x20f0, 0xe37d, 0x64ab,
        0x4e8e, 0x66ea, 0x7665, 0xd78b, 0x5f0f, 0x6787}}};
  ZmPoint sum = {{{0}}, {{1}}, {{1}}, {{0}}}, more;
  for (int bit = 255; bit >= 0; bit--) {
    int64_t mask = -(int64_t)(scalar[bit / 8] >> (bit % 8) & 1);
    zm_point_add(&sum, &sum, &sum);
    zm_point_add(&more, &sum, &base);
    for (int i = 0; i < 16; i++) {
      sum.x.part[i] ^= mask & (sum.x.part[i] ^ more.x.part[i]);
      sum.y.part[i] ^= mask & (sum.y.part[i] ^ more.y.part[i]);
      sum.z.part[i] ^= mask & (sum.z.part[i] ^ more.z.part[i]);
      sum.t.part[i] ^= mask & (sum.t.part[i] ^ more.t.part[i]);
    }
  }
  ZmField inverse, x, y;
  unsigned char side[32];
  zm_field_invert(&inverse, &sum.z);
  zm_field_multiply(&x, &sum.x, &inverse);
  zm_field_multiply(&y, &sum.y, &inverse);
  zm_field_bytes(out, &y);
  zm_field_bytes(side, &x);
  out[31] ^= (unsigned char)(side[0] << 7);
  zsql_wipe(&sum, sizeof sum);
  zsql_wipe(&more, sizeof more);
}

/* Reduce a number of 64 bytes modulo the order of the base point. */
static inline void zm_scalar_reduce(unsigned char out[32], const uint32_t wide[16]) {
  static const uint32_t order[8] = {0x5cf5d3ed, 0x5812631a, 0xa2f79cd6, 0x14def9de,
                                    0,          0,          0,          0x10000000};
  uint32_t rest[8] = {0};
  for (int bit = 511; bit >= 0; bit--) {
    uint32_t carry = wide[bit / 32] >> (bit % 32) & 1, less[8];
    int64_t borrow = 0;
    for (int i = 0; i < 8; i++) {
      uint32_t next = rest[i] >> 31;
      rest[i] = rest[i] << 1 | carry;
      carry = next;
    }
    for (int i = 0; i < 8; i++) {
      int64_t part = (int64_t)rest[i] - order[i] + borrow;
      less[i] = (uint32_t)part;
      borrow = part >> 32;
    }
    for (int i = 0; i < 8; i++) {
      rest[i] = (rest[i] & (uint32_t)borrow) | (less[i] & ~(uint32_t)borrow);
    }
  }
  for (int i = 0; i < 32; i++) {
    out[i] = (unsigned char)(rest[i / 4] >> (8 * (i % 4)));
  }
  zsql_wipe(rest, sizeof rest);
}

static inline void zm_scalar_words(uint32_t *out, const unsigned char *data,
                                   int count) {
  for (int i = 0; i < count; i++) {
    out[i] = (uint32_t)zm_load(data + 4 * i, 4);
  }
}

/* Sign up to 128 bytes. SECRET is the 64 bytes that RFC 8032 derives from a private
 * key. KEY gets the public key. */
static inline void zm_sign(const unsigned char secret[64], const unsigned char *message,
                           size_t size, unsigned char signature[64],
                           unsigned char key[32]) {
  unsigned char scalar[32], hash[64], text[64 + 128], nonce[32], challenge[32];
  uint32_t wide[16], a[8], k[8];
  memcpy(scalar, secret, 32);
  scalar[0] &= 248;
  scalar[31] = (scalar[31] & 127) | 64;
  zm_point_of(key, scalar);
  memcpy(text, secret + 32, 32);
  memcpy(text + 32, message, size);
  zx_sha512_bytes(text, 32 + size, hash);
  zm_scalar_words(wide, hash, 16);
  zm_scalar_reduce(nonce, wide);
  zm_point_of(signature, nonce);
  memcpy(text, signature, 32);
  memcpy(text + 32, key, 32);
  memcpy(text + 64, message, size);
  zx_sha512_bytes(text, 64 + size, hash);
  zm_scalar_words(wide, hash, 16);
  zm_scalar_reduce(challenge, wide);
  /* The second half is NONCE + CHALLENGE * SCALAR. */
  zm_scalar_words(a, scalar, 8);
  zm_scalar_words(k, challenge, 8);
  memset(wide, 0, sizeof wide);
  zm_scalar_words(wide, nonce, 8);
  for (int i = 0; i < 8; i++) {
    uint64_t carry = 0;
    for (int j = 0; j < 8; j++) {
      carry += (uint64_t)k[i] * a[j] + wide[i + j];
      wide[i + j] = (uint32_t)carry;
      carry >>= 32;
    }
    for (int j = i + 8; j < 16; j++) {
      carry += wide[j];
      wide[j] = (uint32_t)carry;
      carry >>= 32;
    }
  }
  zm_scalar_reduce(signature + 32, wide);
  zsql_wipe(scalar, sizeof scalar);
  zsql_wipe(nonce, sizeof nonce);
  zsql_wipe(a, sizeof a);
  zsql_wipe(wide, sizeof wide);
  zsql_wipe(text, sizeof text);
}
#endif
