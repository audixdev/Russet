#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Fails when git tracks, or would add, a file of Apple's, installed macOS data or a secret. .gitignore keeps such files
# out by name; this also looks at what is in them, for one that was renamed or added with -f.
set -euo pipefail
repo=${1:?usage: check_tracked_files.sh REPO}
git -C "$repo" rev-parse --git-dir >/dev/null 2>&1 || { echo "not a git checkout: skipped"; exit 77; }

bad=0
report() { printf 'must not be in the repository (%s): %s\n' "$2" "$1" >&2; bad=1; }

while IFS= read -r -d '' file; do
  path=$repo/$file
  [ -f "$path" ] && [ ! -L "$path" ] || continue
  shopt -s nocasematch
  case ${file##*/} in
    *.ipsw | *.dmg | *.aea | *.im4p | *.im4m | *.trustcache | *.shsh | *.shsh2 | kernelcache* | dyld_shared_cache* | \
      BuildManifest.plist | Restore.plist | SystemVersion.plist) report "$file" "an Apple file by name" ;;
    *.apk) report "$file" "a release package" ;;
    .env.example) ;;
    .env | .env.* | *.pem | *.p12 | *.pfx | *.mobileprovision | id_rsa* | id_ed25519* | .netrc) report "$file" "a secret by name" ;;
  esac
  shopt -u nocasematch
  # the first 8 bytes, as hex
  magic=$(head -c 8 -- "$path" | od -An -v -tx1 | tr -d ' \n')
  case $magic in
    41454131*) report "$file" "an Apple Encrypted Archive" ;;
    64796c645f7631*) report "$file" "a dyld shared cache" ;;
    cffaedfe* | cefaedfe* | feedfacf* | feedface*) report "$file" "a Mach-O program" ;;
    cafebabe000000*) report "$file" "a universal Mach-O program" ;;
  esac
  if LC_ALL=C grep -qaE -- '-----BEGIN ([A-Z]+ )*PRIVATE KEY( BLOCK)?-----' "$path"; then report "$file" "a private key"; fi
  if [ "$(stat -c %s -- "$path")" -gt $((8 * 1024 * 1024)) ]; then report "$file" "over 8 MB"; fi
done < <(git -C "$repo" ls-files -z --cached --others --exclude-standard)
exit "$bad"
