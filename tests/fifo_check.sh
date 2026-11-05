#!/bin/sh
# Usage: fifo_check.sh OPENCONF_CHECK SCRATCH_DIR
#
# Writes an invalid line into a FIFO and checks that openconf-check reads it,
# reports the syntax error at 1:4, and exits 1. A FIFO has no size on disk, so
# this shows that the input limit counts the bytes actually read.
# POSIX only: it needs sh and mkfifo.

set -u

bin="$1"
dir="$2"
fifo="$dir/openconf_fifo_input"
errors="$dir/openconf_fifo_errors.txt"

rm -f "$fifo" "$errors"
if ! mkfifo "$fifo"; then
    echo "cannot create FIFO $fifo" >&2
    exit 1
fi

printf 'bad\n' > "$fifo" &
writer=$!

"$bin" "$fifo" 2> "$errors"
status=$?
wait "$writer"
rm -f "$fifo"

if [ "$status" -ne 1 ]; then
    echo "expected exit 1 for FIFO input, got $status" >&2
    cat "$errors" >&2
    rm -f "$errors"
    exit 1
fi
if ! grep -q ":1:4: error: missing '='" "$errors"; then
    echo "FIFO diagnostic not found:" >&2
    cat "$errors" >&2
    rm -f "$errors"
    exit 1
fi
rm -f "$errors"
exit 0
