#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Apple's own command-line programs under iCore, each compared with what a Mac prints. Needs an installed macOS, named
# by RUSSET_TEST_SYSTEM (…/macOS-…); without one it is skipped.
set -u
session=$1
export RUSSET_ICORE=$2
[ -f "${RUSSET_TEST_SYSTEM:-}/.ready" ] || { echo "RUSSET_TEST_SYSTEM names no installed macOS: skipped"; exit 77; }
machine=$(mktemp -d "${RUSSET_TEST_MACHINES:-$RUSSET_TEST_SYSTEM/..}/test-XXXXXX")
# overlayfs leaves an unreadable folder in work/
trap 'chmod -R u+rwx "$machine" 2>/dev/null; rm -rf "$machine"' EXIT
failures=0

expect() { # NAME CODE OUTPUT PROGRAM [ARGUMENT]...
  local name=$1 code=$2 want=$3 got status
  shift 3
  got=$(timeout 60 "$session" run --system "$RUSSET_TEST_SYSTEM" --machine "$machine" "$@" 2>"$machine.err")
  status=$?
  if [ "$got" = "$want" ] && [ $status = "$code" ]; then
    echo "ok   $name"
  else
    echo "FAIL $name: exit $status, not $code; printed:"
    printf '%s\n' "$got" | head -5
    tail -3 "$machine.err"
    failures=$((failures + 1))
  fi
  rm -f "$machine.err"
}

expect "echo" 0 "hello from macOS" /bin/echo hello from macOS
expect "sw_vers" 0 $'ProductName:\t\tmacOS\nProductVersion:\t\t27.3.1\nBuildVersion:\t\t26C91' /usr/bin/sw_vers
expect "ls" 0 $'/Applications\n/Library\n/System\n/Users\n/Volumes' /bin/ls -d /Applications /Library /System /Users /Volumes
expect "exit code of a failure" 1 "" /bin/ls /nope
expect "uname" 0 "Darwin arm64" /usr/bin/uname -sm
expect "a shell, a pipe and an exit code" 7 "n3" /bin/zsh -c 'for i in 1 2 3; do echo n$i; done | tail -1; exit 7'
expect "input" 0 "PIPE IN" /bin/zsh -c 'echo pipe in | tr a-z A-Z'
expect "a file written" 0 "made" /bin/zsh -c 'echo made > /tmp/file; cat /tmp/file'
expect "and still there for the next program" 0 "made" /bin/cat /tmp/file
[ ! -e "$RUSSET_TEST_SYSTEM/root/private/tmp/file" ] || { echo "FAIL the installed system was changed"; failures=$((failures + 1)); }
expect "floating point" 0 "1.4142135623731" /usr/bin/perl -e 'print 2**0.5'
sum=$(sha256sum "$RUSSET_TEST_SYSTEM/root/usr/lib/dyld" | cut -d' ' -f1)
expect "SHA-256 of a large file" 0 "$sum" /bin/zsh -c 'shasum -a 256 /usr/lib/dyld | cut -d" " -f1'
expect "ended by a signal" 139 "" /bin/zsh -c 'kill -SEGV $$'
expect "ended by SIGQUIT" 131 "" /usr/bin/perl -e 'kill QUIT => $$; sleep 1; print "alive"'
expect "ended by its own abort" 134 "" /usr/bin/perl -e 'use POSIX; POSIX::abort()'
expect "a signal it catches" 0 "caught USR1" /usr/bin/perl -e '$SIG{USR1} = sub { print "caught $_[0]" }; use POSIX; raise(SIGUSR1); sleep 1'
expect "a signal it ignores" 0 "alive" /usr/bin/perl -e '$SIG{TERM} = "IGNORE"; kill TERM => $$; print "alive"'
expect "many processes" 0 "100" /bin/zsh -c 'for i in {1..100}; do /bin/echo $i & done | wc -l | tr -d " "'
exit $((failures > 0))
