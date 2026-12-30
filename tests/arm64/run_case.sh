#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs an arm64 test program and compares its output and exit code with the reference (tests/arm64/expected).
set -u
runner=$1 program=$2 expected=$3 code=$4
shift 4
actual=$(echo "hi there" | RUSSET_TEST=yes "$runner" "$program" "$@")
got=$?
[ "$got" = "$code" ] || { echo "exit code $got, not $code" >&2; exit 1; }
diff -u "$expected" <(printf '%s\n' "$actual")
