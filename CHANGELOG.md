# Changelog

## [Unreleased]

- Fetch prepared results and escape texts several times faster on ZX.
- Use the shared SQL core for buffers, result memory, number text and the calls to the computer.
- Read the values of rows in the binary log with `mariadb_rpl_extract_rows`, unpack compressed events, and confirm transactions in the semi-synchronous mode.
- Convert texts between character sets with `mariadb_convert_string`, and add `mysql_get_server_name`.
- Connect to MariaDB and MySQL servers with Ziran's own client. It replaces libmysqlclient, which programs no longer need.
- Sign in with ed25519 and PARSEC, let a server prove itself with the password, and check certificate fingerprints.
- Add MariaDB's API: nonblocking calls with `_start` and `_cont`, bulk statements, connection texts, field types and binary log events.
- Report progress and session changes through `zx_mysql_callbacks`, and wait for a connection with `zx_mysql_wait`.
- Protect a character that a text cuts off when escaping in GB18030.
- Remove `my_getopt.h`, `my_default.h` and the option parser, which were internal parts of MySQL's library.
- Send local files, read the binary log, find servers through DNS, and read option files.
- Read MySQL server metadata, result counters, warnings and pending result status.
- Select MySQL client character sets and escape strings and identifiers across multibyte boundaries.
- Own and release buffered MySQL rows and fields, seek cursors and fetch binary data without blocking.
- Configure offline statement handles and inspect diagnostics through reset and client close.
- Initialize and close offline MySQL handles, store client options and manage connection attributes.
- Encode MySQL uppercase hexadecimal strings and escape client strings without a connection.
