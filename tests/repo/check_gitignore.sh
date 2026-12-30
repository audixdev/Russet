#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# .gitignore keeps these out, and does not swallow Russet's own files.
set -euo pipefail
repo=${1:?usage: check_gitignore.sh REPO}
git -C "$repo" rev-parse --git-dir >/dev/null 2>&1 || { echo "not a git checkout: skipped"; exit 77; }
bad=0
for f in UniversalMac_27.3.1_26C91_Restore.ipsw x/y.IPSW a.dmg a.dmg.aea a.dmg.aea.key DeviceTree.j313ap.im4p \
  systems/26C91/root/bin/ls machines/default/volume/upper/x firmware/a cache/jit/x \
  tests/dyld_shared_cache_arm64e.01 kernelcache.release.mac13g .env .env.local a.pem id_ed25519 secrets/token \
  build/icore result iDroid-v0.14.1.apk Russet-0.1.0-x86_64.AppImage; do
  git -C "$repo" check-ignore -q --no-index -- "$f" || { echo "not ignored: $f" >&2; bad=1; }
done
for f in flake.nix flake.lock .env.example icore/kernel/main.cpp src/launcher/firmware/page.cpp tools/fwprep/aea/key.go \
  tests/repo/check_gitignore.sh packaging/appimage.sh; do
  if git -C "$repo" check-ignore -q --no-index -- "$f"; then echo "wrongly ignored: $f" >&2; bad=1; fi
done
exit "$bad"
