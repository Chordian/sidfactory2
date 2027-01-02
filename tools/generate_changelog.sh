#!/usr/bin/env bash
# Generate a changelog section from squash-merge commit titles.
#
# Collects commit subjects since the newest release-* tag that start with
# Added:, Changed:, Fixed: or Removed:, groups them in that order, rewrites
# "(#NNN)" suffixes into PR links, and inserts a "### Build YYYYMMDD"
# section into changelog.md in the current working directory.
set -euo pipefail

REPO_URL="https://github.com/Chordian/sidfactory2"

if ! tag=$(git describe --match 'release-*' --tags --abbrev=0 2>/dev/null); then
  echo "error: no release-* tag found" >&2
  exit 1
fi

entries=$(git log "$tag"..HEAD --pretty=%s | grep -E '^(Added|Changed|Fixed|Removed): ' || true)

section=""
for category in Added Changed Fixed Removed; do
  lines=$(sed -n "s/^$category: /- $category: /p" <<<"$entries" | sed -E "s|\(#([0-9]+)\)|[#\1]($REPO_URL/pull/\1)|g")
  if [ -n "$lines" ]; then
    section+="$lines"$'\n'
  fi
done

count=$(grep -c . <<<"$entries" || true)
if [ "$count" -eq 0 ]; then
  echo "error: no changelog entries since $tag" >&2
  exit 1
fi

if [ -f changelog.md ] && grep -q "^### Build $(date +%Y%m%d)\$" changelog.md; then
  echo "Section for today already exists in changelog.md; leaving it untouched."
  exit 0
fi

section="### Build $(date +%Y%m%d)"$'\n\n'"$section"

if [ -f changelog.md ]; then
  section_file=$(mktemp)
  printf '%s' "$section" > "$section_file"
  awk '/^### Build / && !done { if (prev !~ /^$/) print ""; system("cat \"'"$section_file"'\""); print ""; done = 1 } { print; prev = $0 } END { if (!done) { if (prev !~ /^$/) print ""; system("cat \"'"$section_file"'\"") } }' changelog.md > changelog.md.tmp
  rm -f "$section_file"
  mv changelog.md.tmp changelog.md
else
  printf '# Changelog\n\n%s' "$section" > changelog.md
fi

echo "Added $count entries to changelog.md"
