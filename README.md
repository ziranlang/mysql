# MySQL client

This module gives C99 programs on ZX the API of libmysqlclient 8.4.4: connections, queries, prepared statements, nonblocking calls, session tracking, client plugins, the binary log and the functions that need no server.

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

Connections run on Linux with Oracle's libmysqlclient 8.4.4. Get it with `python3 -B build-linux.py`, which prints the `PKG_CONFIG_PATH` to set before `ziran run` or `ziran build`. The script downloads a fixed archive, compares its SHA-256 digest and puts the client in `build/linux`. Programs that make no connection do not need the library.

libmysqlclient has the GPL-2.0 license with the Universal FOSS Exception. This module does not contain it. Read those terms before you ship the library with a program.

Results, errors and texts behave as in libmysqlclient. A stored result lives in the memory of the program, so it stays valid after `mysql_close`. These parts differ:

- A callback can read its connection, but not run commands on it or close it.
- `mysql_client_register_plugin` accepts authentication plugins that the program implements. `<mysql/client_plugin.h>` declares them.
- The library loads its own plugins from its default folder or `LIBMYSQL_PLUGIN_DIR`. `MYSQL_PLUGIN_DIR` is stored, but not used. `mysql_load_plugin` cannot pass arguments.
- `mysql_plugin_options` sets text options of the library's plugins.
- Certificates, option files, public keys and files for `LOAD DATA LOCAL` are files of the computer, as in libmysqlclient.
- `<my_getopt.h>` and `<my_default.h>` declare the option parser and option file reader that the library exports without a header.

`python3 -B build-linux.py --server` also gets a MySQL server for the tests. `python3 -B tests/engine.py` starts private servers in a temporary folder, runs the test programs natively and from saved ZX images, compares the text and stops the servers.

## Handles and options

 `mysql_init(NULL)` allocates a handle and
`mysql_init(&storage)` initializes caller-owned `MYSQL` storage. Check for
NULL, then call `mysql_close` once per successful initialization. It releases
all owned values and frees only library-allocated handles. Treat `MYSQL` as
opaque and never copy an initialized handle.

```c
MYSQL *client = mysql_init(NULL);
if (!client) return 1;
unsigned int timeout = 5, saved = 0;
int failed = mysql_options(client, MYSQL_OPT_CONNECT_TIMEOUT, &timeout) ||
             mysql_get_option(client, MYSQL_OPT_CONNECT_TIMEOUT, &saved) ||
             saved != timeout;
mysql_close(client);
return failed;
```

The `mysql_option` enum lists the supported per-handle settings. Set timeouts,
protocol, retry count, local infile and SSL mode with `unsigned int *`, packet
size with `unsigned long *` and flags with `bool *`. Read with the same types.
`MYSQL_OPT_COMPRESS` enables compression and `MYSQL_OPT_NAMED_PIPE` selects
pipe protocol even with a NULL argument. NULL also enables local infile.
String setters copy NUL-terminated input. Read into `char *` via its address.
The returned string is borrowed until replacement or close.

Use `mysql_options4(client, MYSQL_OPT_CONNECT_ATTR_ADD, key, value)` to store
an attribute. Use `mysql_options` with `MYSQL_OPT_CONNECT_ATTR_DELETE` and a
key or `MYSQL_OPT_CONNECT_ATTR_RESET` and NULL. The encoded limit is 65,536
bytes per handle. Check the return code first. `mysql_errno`, `mysql_error`
and `mysql_sqlstate` retain attribute errors across successful option calls.
Unknown options return 1. Storing settings performs no I/O or TLS negotiation.

## Handle metadata

`mysql_get_host_info`, `mysql_get_proto_info`, `mysql_thread_id` and
`mysql_get_server_info` read stored connection metadata.
`mysql_get_server_version` converts a version such as `8.4.4-commercial` to
80404. With no server version it returns zero and sets error 2014 (`HY000`).

`mysql_info`, `mysql_affected_rows`, `mysql_insert_id`, `mysql_field_count`
and `mysql_warning_count` read result status. `mysql_more_results`
tests the `SERVER_MORE_RESULTS_EXISTS` bit without advancing the result.
Strings are borrowed. Fresh handles have NULL strings and zero counters.

## Statements before preparation

`mysql_stmt_init(client)` allocates an unprepared `MYSQL_STMT`. Check for
NULL. Call `mysql_stmt_close(stmt)` once for every successful allocation,
even if `mysql_close(client)` has already detached the statement.

`mysql_stmt_attr_set` and `mysql_stmt_attr_get` return false on success.
Pass a pointer to the indicated value for each attribute.

| Attribute | Type | Default | NULL setter |
| --- | --- | --- | --- |
| `STMT_ATTR_UPDATE_MAX_LENGTH` | `bool` | false | clears flag |
| `STMT_ATTR_CURSOR_TYPE` | `unsigned long` | `CURSOR_TYPE_NO_CURSOR` | clears cursor |
| `STMT_ATTR_PREFETCH_ROWS` | `unsigned long` | 1 | fails and retains value |

Only no cursor and read-only cursor are accepted. Inspect `mysql_stmt_errno`,
`mysql_stmt_sqlstate` and `mysql_stmt_error` on the individual statement.
Before preparation, `mysql_stmt_reset` preserves attributes and diagnostics.
Closing the client sets statement error 2056. Reset after detachment fails
with 2013.

## Buffered results in C99

For an existing buffered `MYSQL_RES`, use `mysql_num_rows`, `mysql_num_fields`
and `mysql_result_metadata` to inspect its shape. `mysql_fetch_fields` and
`mysql_fetch_field_direct` borrow metadata without moving the field cursor.
`mysql_fetch_field` advances only when it returns a field. Metadata can be
absent even when the column count is positive.

`mysql_field_tell` and `mysql_row_tell` identify the next field and row.
`mysql_field_seek` and `mysql_row_seek` return the old position. Keep row
positions within the same result. `mysql_data_seek` walks from the first row
using a zero-based index. Either row seek invalidates `mysql_fetch_lengths`.
Stop when `mysql_fetch_row` returns NULL. `mysql_eof` reports the stored flag,
which can already be true before the first buffered row is read.

`mysql_fetch_row_nonblocking(result, &row)` completes immediately with
`NET_ASYNC_COMPLETE` for buffered data. It shares the blocking cursor. At the
end it writes NULL and keeps the previous row available to `mysql_fetch_lengths`.
A blocking fetch at the end clears that row.

### Owned buffers

Use `zx_mysql_buffer_create(column_count, fields)` to import a positive number
of columns. Pass NULL for absent metadata. The helper copies each field string
using its declared byte length. Private field extensions are unsupported. Check
for NULL on failure. `zx_mysql_buffer_append(result, values, lengths)` copies
one row from arrays of `const char *` and `unsigned long`, one entry per column.
A NULL pointer represents SQL NULL. Non-NULL values can contain zero bytes.
Failed appends return 1 without changing the buffer. Appending at the end of
an exhausted cursor makes the new row available on the next fetch.

Call `mysql_free_result` or `mysql_free_result_nonblocking` once to release
all rows, metadata and the result itself. The latter returns `NET_ASYNC_COMPLETE`.
Both accept NULL. All borrowed pointers into the owned result expire on free.

### Borrowed buffers

For a zero-initialized caller-owned `MYSQL_RES`, both free functions leave
storage untouched. The caller owns the field array, `MYSQL_DATA` list and lengths buffer (one
`unsigned long` per column). Set `data_cursor` to the first node or call
`mysql_data_seek(result, 0)`. Each row uses MySQL's packed layout. Non-NULL
values occupy consecutive bytes with one terminator each. SQL NULL has a NULL
pointer and occupies no bytes. The extra pointer at `row[field_count]` points
just beyond the last terminator. This lets `mysql_fetch_lengths` count embedded
zeros. Check the column pointer to distinguish SQL NULL from an empty value.
Native library objects cannot cross into a program.

## Character sets and escaping

`mysql_character_set_name` and `mysql_get_character_set_info` report the active
client character set, initially `latin1`. `MYSQL_SET_CHARSET_NAME` stores a
preference. Call `mysql_set_character_set(client, "utf8mb4")` to select an
encoding immediately. Check for zero before escaping. Names are ASCII
case-insensitive and `utf8` means `utf8mb3`. The portable table covers the
37 explicit client encodings in `mysql_charset.h`. Host locale detection
(`auto`) and loading external charset files are unavailable. The directory
option is reflected in metadata and errors. The header tracks lazy Latin-1
registration flags within each translation unit.

`mysql_real_escape_string(client, out, input, length)` and
`mysql_real_escape_string_quote(client, out, input, length, quote)` take
byte lengths and require separate `2 * length + 1` output storage. They copy
valid multibyte sequences intact. String quoting protects malformed lead bytes
when MySQL recognizes a multibyte prefix. Backtick quoting doubles only
standalone backticks. No server SQL mode is assumed beyond the unconnected
client defaults. After a failed selection, select a valid charset before reuse.
The portable escape functions return `(unsigned long)-1` while selection is invalid.

## Client strings

`<mysql.h>` provides `mysql_hex_string(to, from, length)` and
`mysql_escape_string(to, from, length)`. Pass a byte count and a separate
output buffer of at least `2 * length + 1` bytes. Both return the byte count
without the final NUL. Embedded zeros are data. The ZX entry `ziran/mysql/mysql`
exposes each function as `(input: string) => string` over UTF-8 text.

Use hex for binary diagnostics. The legacy escape operation has no connection,
character set negotiation or SQL mode. Do not use it to secure queries. Use
prepared statements instead.

## Compatibility and reuse

Checked Oracle MySQL 8.4.4 `include/mysql.h`, `sql-common/client.cc`,
`libmysql/libmysql.cc`, `mysys/charset.cc`, the `strings/ctype-*` handlers and
libmysqlclient (GPL-2.0 with the Universal FOSS Exception for the client).
The parts without a server are an independent BSD implementation, which uses the Ziran BSD-3-Clause bytes module
for UTF-8 sizing and hex encoding, and BSD-3-Clause `ziran/text` for strict
UTF-8 decoding. MySQL-specific byte boundaries and invalid leads stay local. The adapter owns uppercase conversion and
the seven MySQL escapes. No upstream source ships with it.
The two string encoders allocate no memory and run in linear time.
Handle ownership, option typing and attribute accounting are MySQL-specific
and implemented locally. The ZX string bindings remain unchanged.

Run from the SDK root with MySQL 8.4.4 development files on the compiler
and linker paths. The test rejects other versions and checks lengths, output,
terminators and guard bytes for every byte and byte pair, empty input, the
full byte range and UTF-8 text.

```sh
MYSQL_CFLAGS="$(mysql_config --cflags)" MYSQL_LIBS="$(mysql_config --libs)" sh modules/mysql/tests/compare.sh
./ziran run modules/mysql/tests/client.c
./ziran run modules/mysql/tests/options.c
./ziran run modules/mysql/tests/statements.c
./ziran run modules/mysql/tests/results.c
```

`tests/charset.c` compares metadata and byte-for-byte escaping with Oracle,
including every byte pair for the multibyte encodings and truncated sequences.
`tests/client.c` checks charset APIs, disconnected diagnostics and public
metadata fields on both clients and ZX. The getters reuse the handle and C99
`strtoul` for the MySQL-specific version encoding.
`tests/results.c` checks buffered traversal and NULL releases on both clients.
Owned buffers use the module's allocator and are tested on native C and ZX.
Only the native test obtains the Oracle method table from `mysql_init`.
The linked cursor and packed length rules are specific to MySQL and implemented
locally without allocating or copying rows.
The same `tests/statements.c` assertions run against Oracle and the portable
header, including both close orders and statement-specific errors.
The comparison builds `tests/trace.c` twice and diffs defaults, replacements,
flags, diagnostics and attribute limits. Set `CHECK_FLAGS=-fsanitize=address,undefined`
to instrument the portable handle tests.
