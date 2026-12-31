#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-or-later
# Writes a release's text: the pull requests and commits since the last published release (or all, for the first one).
# tools/release-notes.sh TAG COMMIT, with GH_TOKEN and GITHUB_REPOSITORY (owner/name) set. Only reads.
set -euo pipefail
tag=${1:?usage: release-notes.sh TAG COMMIT}
commit=$(git rev-parse --verify "${2:?usage: release-notes.sh TAG COMMIT}^{commit}")
repo=${GITHUB_REPOSITORY:?}
url=https://github.com/$repo

# Titles are other people's text: they notify nobody, and are no Markdown or HTML of ours.
plain() { sed -e 's/[][\\`*_<>|~]/\\&/g' -e 's/@/@\&#8203;/g'; }

# "Not Found" means there is no release yet; anything else is a real failure.
if answer=$(gh api "repos/$repo/releases/latest" --jq .tag_name 2>&1); then last=$answer
elif grep -q 'HTTP 404' <<< "$answer"; then last=
else echo "$answer" >&2; exit 1
fi
range=$commit
if [ -n "$last" ]; then
  git rev-parse --quiet --verify "refs/tags/$last^{commit}" > /dev/null || { echo "the tag $last is not here" >&2; exit 1; }
  range=refs/tags/$last..$commit
fi

pulls=
for c in $(git rev-list "$range"); do
  pulls+=$(gh api "repos/$repo/commits/$c/pulls" --jq '.[] | select(.merged_at) | "\(.number)\t\(.user.login)\t\(.title)"')$'\n'
done

if [ -n "$last" ]; then echo "Changes since [$last]($url/releases/tag/$last)."; else echo "The first release."; fi
printf '\n## Pull requests\n\n'
if [ -n "${pulls//$'\n'/}" ]; then
  sed '/^$/d' <<< "$pulls" | sort -t $'\t' -k1,1n -u | while IFS=$'\t' read -r number who title; do
    printf -- '- %s ([#%s](%s/pull/%s)) by %s\n' "$(plain <<< "$title")" "$number" "$url" "$number" "$(plain <<< "$who")"
  done
else
  echo "None."
fi
printf '\n## Commits\n\n'
git log --no-merges --format='%h%x09%H%x09%s' "$range" | while IFS=$'\t' read -r short full title; do
  # shellcheck disable=SC2016 # the backticks are Markdown
  printf -- '- %s ([`%s`](%s/commit/%s))\n' "$(plain <<< "$title")" "$short" "$url" "$full"
done
printf '\n## Install\n\nDownload the AppImage, make it executable and open it. An earlier AppImage updates itself from its Updates screen.\n'
[ -z "$last" ] || printf '\n[All changes](%s/compare/%s...%s)\n' "$url" "$last" "$tag"
