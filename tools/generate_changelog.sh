#!/usr/bin/env bash
# Generate a changelog section from squash-merge commit titles.
#
# Collects commit subjects since the newest release-* tag that start with
# Added:, Changed:, Fixed: or Removed:, groups them in that order, rewrites
# "(#NNN)" suffixes into PR links, and inserts a "## release-YYYYMMDD"
# section (the header matches the release tag to create afterwards) into
# CHANGELOG.md in the current working directory, above the newest release
# section. Headerless bullets at the top of CHANGELOG.md are open,
# release-less changes and are left untouched above the inserted section.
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

# Sections, once written, are never touched: if a section with today's header
# exists (tolerating trailing whitespace or CRLF line endings), change nothing.
# Legacy "### Build YYYYMMDD" and "### release-YYYYMMDD" headers (the formats
# used before the ## release-YYYYMMDD header level) are still honoured as
# no-ops for sections generated before this format.
if [ -f CHANGELOG.md ] && grep -qE "^#{2,3} (release-|Build )$(date +%Y%m%d)[[:space:]]*\r?$" CHANGELOG.md; then
  echo "Section for today already exists in CHANGELOG.md; leaving it untouched."
  exit 0
fi

count=$(grep -c . <<<"$entries" || true)
if [ "$count" -eq 0 ]; then
  echo "error: no changelog entries since $tag" >&2
  exit 1
fi

section="## release-$(date +%Y%m%d)"$'\n\n'"$section"

if [ -f CHANGELOG.md ]; then
  section_file=$(mktemp)
  printf '%s' "$section" > "$section_file"
  awk '/^#{2,3} (Build |release-)/ && !done { if (prev !~ /^$/) print ""; system("cat \"'"$section_file"'\""); print ""; done = 1 } { print; prev = $0 } END { if (!done) { if (prev !~ /^$/) print ""; system("cat \"'"$section_file"'\"") } }' CHANGELOG.md > CHANGELOG.md.tmp
  rm -f "$section_file"
  mv CHANGELOG.md.tmp CHANGELOG.md
else
  printf '# Changelog\n\n%s' "$section" > CHANGELOG.md
fi

echo "Added $count entries to CHANGELOG.md"
