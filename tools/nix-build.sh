#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Builds a package of the flake, giving Nix only the files it needs (as tools/dev.sh): tools/nix-build.sh NAME [ARGUMENT]...
set -euo pipefail
repo=$(cd "$(dirname "$0")/.." && pwd)
"$repo/tools/dev.sh" --copy
# What Russet's own package is built from
flake=$repo/work/flake
for f in CMakeLists.txt LICENSE NOTICE UPSTREAM.md src icore packaging branding tools; do
  rm -rf "${flake:?}/$f"
  cp -r "$repo/$f" "$flake/"
done
name=$1
shift
exec nix build "path:$repo/work/flake#$name" --no-link --print-out-paths "$@"
