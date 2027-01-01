# MariaDB and MySQL client

This module gives C99 programs on ZX a client for MariaDB and MySQL servers: connections with TLS, queries, prepared statements, stored procedures, nonblocking calls, client plugins and the binary log. `<mysql.h>` has the C API that existing programs use, with the additions of MariaDB.

The client is Ziran's own C99 code and speaks the client/server protocol itself. No other client library is needed to build or run a program, and none is shipped with it.

## Connect to a server

```c
#include <mysql.h>
#include <stdio.h>

int main(void) {
  MYSQL *client = mysql_init(NULL);
  if (!mysql_real_connect(client, "localhost", "shop", "secret", "shop", 0, NULL, 0) ||
      mysql_query(client, "SELECT name, price FROM items")) {
    fprintf(stderr, "%s\n", mysql_error(client));
    mysql_close(client);
    return 1;
  }
  MYSQL_RES *items = mysql_store_result(client);
  MYSQL_ROW row;
  while ((row = mysql_fetch_row(items))) {
    printf("%s: %s\n", row[0], row[1]);
  }
  mysql_free_result(items);
  mysql_close(client);
  return 0;
}
```

`localhost` or a NULL host uses the Unix socket, any other host uses TCP. A program can also give several hosts, such as `"one:3307,two"`, a DNS service name to `mysql_real_connect_dns_srv`, or one text to `mariadb_connect`, such as `"host=db;user=shop;password=secret"`. A value in that text cannot contain a semicolon.

Sockets, TLS and files belong to the computer, so they go through the small host file `host.c`, which uses OpenSSL. It is written for Linux and has been tested there. There is no such file for Android, Windows and browsers yet, so programs cannot connect on them.

## Security

| Setting | Behaviour |
| --- | --- |
| TLS | Used when the server offers it. Set `MYSQL_OPT_SSL_MODE` to `SSL_MODE_REQUIRED`, `SSL_MODE_VERIFY_CA` or `SSL_MODE_VERIFY_IDENTITY` to insist on it and on a certificate |
| `MYSQL_OPT_SSL_VERIFY_SERVER_CERT` | Checks the certificate and the name. A MariaDB 11.4 server without a trusted certificate can prove with the password that it is the right one |
| Fingerprints | `MARIADB_OPT_TLS_PEER_FP` has the one of the certificate, `MARIADB_OPT_TLS_PEER_FP_LIST` names a file with them |
| Passwords without TLS | `caching_sha2_password` and `sha256_password` then need the key of the server. Give it with `MYSQL_SERVER_PUBLIC_KEY`, or let the client ask for it with `MYSQL_OPT_GET_SERVER_PUBLIC_KEY` |
| Passwords as clear text | Refused, unless `MYSQL_ENABLE_CLEARTEXT_PLUGIN` is on |
| `LOAD DATA LOCAL` | Off. `MYSQL_OPT_LOCAL_INFILE` lets the server ask for any file, `MYSQL_OPT_LOAD_DATA_LOCAL_DIR` for the files of one folder |

The client signs in with `mysql_native_password`, `caching_sha2_password`, `sha256_password`, `client_ed25519`, `parsec`, `dialog` and `mysql_clear_password`. An account with the `auth_socket` or `unix_socket` plugin of a server needs none of them, because the server knows who opened the socket. `MARIADB_OPT_RESTRICTED_AUTH` limits this list, and `mysql_client_register_plugin` adds a plugin that the program contains.

Prefer prepared statements to texts that you escape yourself. `mysql_real_escape_string` follows the character set of the connection. `mysql_escape_string` knows no connection, so do not use it to secure queries. `mysql_real_escape_string_quote` also escapes identifiers in backticks. All of them need `2 * length + 1` bytes.

The client checks every length that a server sends. `python3 -B tests/fuzz.py` changes recorded answers of both servers and reads them with checks for addresses and undefined behaviour.

## Nonblocking calls

Both kinds work and can be mixed with blocking calls on other connections. The functions that end in `_nonblocking` return `NET_ASYNC_NOT_READY` until they are done. Those with `_start` and `_cont` return the events to wait for. On ZX, `poll` does not know the socket of a connection, so wait with `zx_mysql_wait(client, events)`, which also ends at the read timeout. A plugin of the program blocks while it signs in.

## Results of the program

`zx_mysql_buffer_create(count, fields)` makes a stored result for rows of the program. It copies the columns, or has none if `fields` is NULL. `zx_mysql_buffer_append(result, values, lengths)` copies one row, where a NULL value is SQL NULL, and returns 1 if there is no memory. All functions for stored results work on it.

## Character sets

`mysql_set_character_set` selects one of the 41 client encodings, and `utf8` means `utf8mb3`. New connections use `utf8mb4`, and a handle without a connection begins with `latin1`. `auto` and files with other character sets are not supported.

## Text functions without a client

`<mysql.h>` has `mysql_hex_string(to, from, length)` and `mysql_escape_string(to, from, length)`. The ZX entry `ziran/mysql/mysql` gives both to other languages as `(input: string) => string` over UTF-8 text.

## Differences from other clients

- ZX has no address for a function that a `void *` could hold. Use `zx_mysql_callbacks(client, progress, tell, data)` in place of `MYSQL_PROGRESS_CALLBACK` and `MARIADB_OPT_STATUS_CALLBACK`, which fail with error 2054.
- `mysql_load_plugin` loads no native files. `MYSQL_PLUGIN_DIR` is stored, but not used.
- `mysql_options` refuses unknown options, `MARIADB_OPT_CONNECTION_READ_ONLY`, `MARIADB_OPT_SKIP_READ_RESPONSE` and FIPS mode with error 2054.
- The whole client is in headers. Registered plugins, the server key of `mysql_reset_server_public_key` and `mysql_set_local_infile_default` therefore belong to the C file that sets them, so call them in the file that connects.
- An account with `sha256_password` also needs one of the options for the key of the server, because a false server could otherwise get the password.
- `mysql_stmt_close` cancels every result of the statement that the program did not read, also after it stored the first one.
- Listing processes, `mysql_kill`, `mysql_refresh` and `mysql_shutdown` send SQL statements.
- A read timeout applies to each wait for the server, and options stay after a failed connection.
- Option files that a program names must exist and be well formed, or connecting fails with error 2000. A size such as `2M` counts in mebibytes.
- Escaping in `gb18030` also protects a character that the text cuts off, so that a quote after it cannot end the SQL text.
- With `MYSQL_OPT_RECONNECT`, a connection that ends inside a transaction gives error 2013 once before the client connects again. Statements of the old connection then give error 2056, and need a new `mysql_stmt_init`. A server that closed the connection before a command gives error 2006.
- `MYSQL_FIELD.max_length` of a stored prepared result has the exact length of dates and times.
- Bound results keep the sign of negative times, report an unsigned number that does not fit a signed buffer, and give type -1 for an invalid date. A number that is too long for a text buffer is cut and reported.
- `MY_CHARSET_INFO.state` is always 0.
- `mariadb_convert_string`, which always fails in MariaDB's standard build, converts between all character sets of both servers except `binary`. Sizes and errors are those of `iconv`.
- `mariadb_rpl_extract_rows` also reads `CHAR`, `BINARY`, `ENUM`, `SET`, `UUID`, `INET4`, `INET6` and compressed columns, where MariaDB's library fails. With `binlog_row_metadata = FULL` on the server, numbers have their sign. The log has no spaces or zero bytes at the end of `CHAR` and `BINARY` values.
- The binary log reader unpacks compressed events only with `MARIADB_RPL_UNCOMPRESS`, except for rows, which are always unpacked.
- `mariadb_get_infov` does not know the values for the error table and for certificate details.

## Tests

`python3 -B tests/download.py` gets a MariaDB 11.8.10 and a MySQL 8.4.4 server for Linux on x86-64. They are official builds with fixed SHA-256 digests, go to `build` and are used by tests only. Each test starts its own servers in a temporary folder and stops them at the end. Sockets need a short path, so keep `TMPDIR` short.

```sh
python3 -B tests/run.py              # every program, natively with checks and as a ZX image
python3 -B tests/run.py signin       # one program
python3 -B tests/reference.py        # compare with the client library that comes with the MySQL server
python3 -B tests/fuzz.py 60          # change recorded answers for 60 seconds, needs Clang
```

`tests/reference.txt` lists the lines where this client prints something else on purpose.

## Compatibility and reuse

The client was written from public documentation: the [protocol](https://mariadb.com/docs/server/reference/clientserver-protocol), [client API](https://mariadb.com/docs/connectors/mariadb-connector-c) and [nonblocking API](https://mariadb.com/docs/server/reference/product-development/mariadb-internals/using-mariadb-with-your-programs-api/non-blocking-client-library) of MariaDB, the [client/server protocol](https://dev.mysql.com/doc/dev/mysql-server/8.4.4/PAGE_PROTOCOL.html), [C API](https://dev.mysql.com/doc/c-api/8.4/en/) and [error messages](https://dev.mysql.com/doc/mysql-errors/8.4/en/client-error-reference.html) of MySQL, and from the answers of both servers. It contains no source of either project. The members of `MARIADB_RPL_ROW` and `MARIADB_RPL_VALUE` have their names from MariaDB's public header `mariadb_rpl.h`, because the documentation does not list them. Names of functions, options and errors, error texts and the numbers of character sets are the same, because programs and servers depend on them.

It uses `ziran/crypto` for SHA-1, SHA-256 and SHA-512, `ziran/zip` for compression, `ziran/bytes` for hexadecimal texts and `ziran/text` for UTF-8. Everything here has the BSD-3-Clause license.
