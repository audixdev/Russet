#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# boot.sh RUSSET_SESSION: starts all of an installed macOS without a window, uses its shell, restarts it, and shuts it down.
#
# RUSSET_TEST_SYSTEM names the installed macOS (…/macOS-…), RUSSET_TEST_MACHINES a folder for a machine of the test's own
# that stays for the next run, and RUSSET_TEST_CACHE one for translated programs. Takes some 5 GB of memory.
set -uo pipefail
session=$1
[ -n "${RUSSET_TEST_SYSTEM:-}" ] && [ -n "${RUSSET_TEST_MACHINES:-}" ] || { echo "RUSSET_TEST_SYSTEM and RUSSET_TEST_MACHINES are not set"; exit 77; }
machine=$RUSSET_TEST_MACHINES/boot-test cache=${RUSSET_TEST_CACHE:-$RUSSET_TEST_MACHINES/cache}
said=$(mktemp)
failures=0
check() { # WHAT COMMAND...
  if "${@:2}"; then echo "ok      $1"; else echo "FAILED  $1"; failures=$((failures + 1)); fi
}
mac() { "$session" shell --machine "$machine" "$@" 2>/dev/null; }
up() { for _ in $(seq 120); do [ "$(mac 'echo up')" = up ] && return; sleep 1; kill -0 "$pid" 2>/dev/null || return 1; done; return 1; }
ended() { for _ in $(seq "$1"); do kill -0 "$pid" 2>/dev/null || return 0; sleep 0.5; done; return 1; }
start() { "$session" start --system "$RUSSET_TEST_SYSTEM" --machine "$machine" --cache "$cache" --shell >"$said" 2>&1 & pid=$!; }
nothing_left() { ! pgrep -f -- "--root $machine/" >/dev/null && ! grep -q "$machine" /proc/mounts; }
trap 'kill -KILL $pid 2>/dev/null; rm -f "$said"' EXIT

start
check "macOS starts, and its shell answers" up
check "it is the installed one" test "$(mac 'sw_vers -buildVersion')" = "$(basename "$RUSSET_TEST_SYSTEM" | sed 's/.*_//')"
check "launchd is process 1" test "$(mac 'ps -o comm= -p 1')" = /sbin/launchd
check "it is the administrator's" test "$(mac 'id -u')" = 0
# loginwindow starts after the shell. Without this, a slow start leaves the desktop without its menu bar.
waits() { for _ in $(seq 60); do grep -aq "loginwindow waits up to 240 s" "$machine/logs/macos.log" && return; sleep 0.5; done; return 1; }
check "loginwindow waits for the desktop" waits
mac 'exit 7'; check "exit codes come through" test $? = 7
word=$RANDOM$RANDOM
mac "echo $word > /Users/Shared/word; sync"
check "a second start is refused" bash -c '! "$0" start --system "$1" --machine "$2" --cache "$3" 2>/dev/null' "$session" "$RUSSET_TEST_SYSTEM" "$machine" "$cache"

mac 'touch /private/var/run/before; shutdown -r now' >/dev/null
for _ in $(seq 60); do grep -q restarts "$said" && break; sleep 0.5; done
check "macOS restarts" grep -q restarts "$said"
check "and is there again" up
check "with its files" test "$(mac 'cat /Users/Shared/word')" = "$word"

kill -TERM "$pid"
check "SIGTERM has it shut down" ended 50
check "in order" grep -q "macOS shut down" "$said"
wait "$pid"; check "with exit code 0" test $? = 0
check "nothing of it is left running" nothing_left

start
for _ in $(seq 40); do grep -q "macOS starts" "$said" && break; sleep 0.25; done
sleep 3
kill -KILL "$pid"
sleep 1.5
check "even a killed russet-session leaves nothing" nothing_left
[ $failures = 0 ] || cat "$said"
exit $((failures > 0))
