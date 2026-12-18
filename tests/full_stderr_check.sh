#!/bin/sh
# Usage: full_stderr_check.sh OPENCONF_CHECK FIXTURE
#
# A syntax error exits 1 when standard error can be written. When every write
# to standard error fails, the exit status must be 2 instead. The test skips
# when the system has no device whose writes always fail.
set -u

bin="$1"
fixture="$2"

if [ ! -e /dev/full ]; then
	echo "SKIP: this system has no /dev/full"
	exit 77
fi
if dd if=/dev/zero of=/dev/full bs=1 count=1 2>/dev/null; then
	echo "SKIP: writes to /dev/full succeed on this system"
	exit 77
fi

"$bin" "$fixture" 2>/dev/null
normal=$?
if [ "$normal" -ne 1 ]; then
	echo "expected exit 1 with a working standard error, got $normal" >&2
	exit 1
fi

"$bin" "$fixture" 2>/dev/full
failing=$?
if [ "$failing" -ne 2 ]; then
	echo "expected exit 2 with a failing standard error, got $failing" >&2
	exit 1
fi
exit 0
