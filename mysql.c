#include "client/escape.h"
#include "../bytes/utf8.h"
#include <stdlib.h>
#include <zx.h>

static Value transform(Value hex, Value args) {
  Value input = zx_get(args, 0);
  if (!zxv_is_string(input)) {
    zxv_throw(zxv_type_error(zx("expected a string")));
  }
  double size = utf8_length(input);
  if (size > UINT32_MAX / 2) {
    zxv_throw(zxv_error(zx("MySQL string too large")));
  }
  unsigned long length = (unsigned long)size;
  char *from = zxv_utf8(input);
  char *to = malloc(2 * length + 1);
  if (!from || !to) {
    free(from);
    free(to);
    zxv_throw(zxv_error(zx("out of memory")));
  }
  unsigned long used = zxv_truth(hex) ? mysql_hex_string(to, from, length)
                                      : mysql_escape_string(to, from, length);
  Value result = zxv_string_from_utf8(to, used);
  free(from);
  free(to);
  return result;
}

static void zx_module_init(void) {
  zxv_type_source(
      "export declare const mysql_hex_string: (input: string) => string;\n"
      "export declare const mysql_escape_string: (input: string) => string;\n");
  zxv_export("mysql_hex_string", zxv_bind(transform, zx_bool(1)));
  zxv_export("mysql_escape_string", zxv_bind(transform, zx_bool(0)));
}
