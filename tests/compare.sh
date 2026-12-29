#!/bin/sh
set -eu
cd "$(dirname "$0")/.."
work=$(mktemp -d "$TMPDIR/mysql-test.XXXXXXXX")
trap 'rm -rf "$work"' EXIT
cc -std=c99 $MYSQL_CFLAGS tests/reference.c $MYSQL_LIBS -o "$work/strings"
"$work/strings"
cc -std=c99 -DREFERENCE $MYSQL_CFLAGS tests/trace.c $MYSQL_LIBS -o "$work/oracle"
"$work/oracle" > "$work/expected"
cc -std=c99 -DREFERENCE $MYSQL_CFLAGS tests/statements.c $MYSQL_LIBS -o "$work/oracle-statements"
"$work/oracle-statements"
cc -std=c99 -DREFERENCE $MYSQL_CFLAGS tests/results.c $MYSQL_LIBS -o "$work/oracle-results"
"$work/oracle-results"
for test in trace options statements results; do
  cc -std=c99 -Wall -Wextra -Werror -I. ${CHECK_FLAGS:-} tests/$test.c -o "$work/$test"
  "$work/$test" > "$work/$test.out"
done
diff -u "$work/expected" "$work/trace.out"
