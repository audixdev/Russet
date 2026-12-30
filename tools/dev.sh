#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Runs a command in the dev shell, or opens the shell: tools/dev.sh [COMMAND [ARGUMENT]...]
#
# `nix develop` sees only files git tracks, and `nix develop path:.` copies this whole folder into the Nix store each
# time, downloads and all. The shell needs the flake's own files only, so this gives Nix just those.
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
flake=$repo/work/flake
mkdir -p "$flake"
rm -rf "$flake"/*  # tools/nix-build.sh adds more to it
cp -r "$repo/flake.nix" "$repo/flake.lock" "$repo/nix" "$flake/"
if [ "${1:-}" = --copy ]; then exit; fi
if [ $# -eq 0 ]; then exec nix develop "path:$flake"; fi
exec nix develop "path:$flake" -c "$@"
