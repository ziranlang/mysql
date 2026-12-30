/* The way the client goes on where it stopped, on ZX. */
#include "../client/channel.h"
#include "../client/digest.h"
#include <stdio.h>

static inline const MY_CHARSET_INFO *zm_charset_named(const char *name) {
  (void)name;
  return NULL;
}

static ZmStatus once(int *times) {
  return ++*times % 2 ? NET_ASYNC_NOT_READY : NET_ASYNC_COMPLETE;
}

static ZmStatus steps(int *place, int *i, int *times) {
  ZM_BEGIN(*place);
  printf("begin\n");
  for (*i = 0; *i < 3; ++*i) {
    if (*i != 1) {
      ZM_STEP(*place, once(times));
      printf("step %d\n", *i);
    } else {
      ZM_PLACE(*place);
      ZmStatus status = once(times);
      if (status != NET_ASYNC_COMPLETE) {
        return status;
      }
      printf("place %d\n", *i);
    }
  }
  ZM_END(*place);
}

int main(void) {
  int place = 0, i = 0, times = 0, calls = 0;
  unsigned char seed[32] = {0x9d, 0x61, 0xb1, 0x9d, 0xef, 0xfd, 0x5a, 0x60,
                            0xba, 0x84, 0x4a, 0xf4, 0x92, 0xec, 0x2c, 0xc4,
                            0x44, 0x49, 0xc5, 0x69, 0x7b, 0x32, 0x69, 0x19,
                            0x70, 0x3b, 0xac, 0x03, 0x1c, 0xae, 0x7f, 0x60};
  unsigned char secret[64], signature[64], key[32];
  while (steps(&place, &i, &times) == NET_ASYNC_NOT_READY) {
    calls++;
  }
  printf("calls %d place %d\n", calls, place);
  zx_sha512_bytes(seed, 32, secret);
  zm_sign(secret, (const unsigned char *)"", 0, signature, key);
  for (int k = 0; k < 32; k++) {
    printf("%02x", key[k]);
  }
  printf("\n");
  for (int k = 0; k < 64; k++) {
    printf("%02x", signature[k]);
  }
  printf("\n");
  return 0;
}
