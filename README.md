# MySQL client strings

`<mysql.h>` provides `mysql_hex_string(to, from, length)` and
`mysql_escape_string(to, from, length)`. Pass a byte count and a separate
output buffer of at least `2 * length + 1` bytes. Both return the byte count
without the final NUL. Embedded zeros are data. The ZX entry `ziran/mysql/mysql`
exposes each function as `(input: string) => string` over UTF-8 text.

Use hex for binary diagnostics. The legacy escape operation has no connection,
character set negotiation or SQL mode. Do not use it to secure queries. Use
parameter binding in a database client. This module does not connect to a server.

## Compatibility and reuse

Checked Oracle MySQL 8.4.4 `include/mysql.h`, `libmysql/libmysql.cc` and
libmysqlclient (GPL-2.0 with the Universal FOSS Exception for the client).
This independent BSD implementation uses the Ziran BSD-3-Clause bytes module
for UTF-8 sizing and hex encoding. The adapter owns uppercase conversion and
the seven MySQL escapes. No upstream source or client library ships with it.
The C functions allocate no memory and run in linear time.

Run from the SDK root with MySQL 8.4.4 development files on the compiler
and linker paths. The test rejects other versions and checks lengths, output,
terminators and guard bytes for every byte and byte pair, empty input, the
full byte range and UTF-8 text.

```sh
cc -std=c99 $(mysql_config --cflags) modules/mysql/tests/reference.c $(mysql_config --libs) -o "$TMPDIR/mysql-reference"
"$TMPDIR/mysql-reference"
./ziran run modules/mysql/tests/client.c
```
