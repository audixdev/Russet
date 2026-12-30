#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Stands in for fwprep: the same arguments and output, no Apple files. FAKE_FWPREP=fail|hang changes how it ends.
set -eu
shift
while [ $# -gt 0 ]; do
  case $1 in
    -firmware) firmware=$2; shift 2 ;;
    -root) root=$2; shift 2 ;;
    -ikernel | -device) shift 2 ;;
    *) shift ;;
  esac
done
echo "step system"
mkdir -p "$root/private/readonly"
ls "$firmware" > "$root/seen"
echo secret > "$root/private/readonly/file"
chmod 500 "$root/private/readonly"
echo "progress 1000 1"
case ${FAKE_FWPREP:-} in
  fail) echo "error the volume is bad"; exit 1 ;;
  hang) sleep 60 & echo $! > "$root/../child"; wait ;;
esac
wc -c > "$root/stdin"
echo "step done"
