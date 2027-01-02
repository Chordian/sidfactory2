#!/usr/bin/env bash
# Tests for tools/generate_changelog.sh — builds throwaway git repos in temp dirs.
set -u

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PASS=0
FAIL=0

assert_eq() { # desc expected actual
  if [ "$2" = "$3" ]; then
    PASS=$((PASS + 1))
  else
    FAIL=$((FAIL + 1))
    echo "FAIL: $1"
    echo "  expected: $2"
    echo "  actual:   $3"
  fi
}

assert_contains() { # desc needle haystack
  if grep -qF -- "$2" <<<"$3"; then
    PASS=$((PASS + 1))
  else
    FAIL=$((FAIL + 1))
    echo "FAIL: $1 (missing: $2)"
  fi
}

assert_not_contains() { # desc needle haystack
  if grep -qF -- "$2" <<<"$3"; then
    FAIL=$((FAIL + 1))
    echo "FAIL: $1 (unexpectedly present: $2)"
  else
    PASS=$((PASS + 1))
  fi
}

# Creates a temp git repo, cd's into it, and provides commit <subject>.
fixture() {
  tmp="$(mktemp -d)"
  cd "$tmp" || exit 1
  git init -q .
  git config user.name test
  git config user.email test@example.com
}

commit() {
  git commit -q --allow-empty -m "$1"
}

summary() {
  echo
  echo "PASS: $PASS FAIL: $FAIL"
  [ "$FAIL" -eq 0 ]
}

test_same_day_rerun_after_tagging() {
  fixture
  commit "Initial"
  git tag release-20260314
  commit "Added: First feature (#240)"
  bash "$SCRIPT_DIR/generate_changelog.sh" >/dev/null 2>&1
  git tag "release-$(date +%Y%m%d)"
  cp CHANGELOG.md "$tmp/before.md"

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"
  assert_eq "exit code after tagging" "0" "$?"
  assert_eq "changelog untouched after tagging" "identical" "$(cmp -s CHANGELOG.md "$tmp/before.md" && echo identical || echo changed)"
}

test_same_day_guard_tolerant() {
  fixture
  commit "Initial"
  git tag release-20260314
  commit "Added: New feature (#240)"
  printf '### Build %s \r\n' "$(date +%Y%m%d)" > CHANGELOG.md   # trailing space + CRLF
  cp CHANGELOG.md "$tmp/before.md"

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"
  assert_eq "exit code" "0" "$?"
  assert_eq "CRLF/trailing-space section untouched" "identical" "$(cmp -s CHANGELOG.md "$tmp/before.md" && echo identical || echo changed)"
  assert_eq "no duplicate section" "1" "$(grep -c '^### Build' CHANGELOG.md)"
}

test_happy_path() {
  fixture
  commit "Added: Pre-release entry that must be excluded (#200)"  # before the tag: excluded
  git tag release-20260314
  commit "Added: Native USBSID-Pico output over USB (#231)"
  commit "USBSID-Pico: Sync driver"                # skipped: no prefix
  commit "build(macos): replace hdiutil (#235)"    # skipped: conventional style
  commit "Fixed: Crash after packing from the utilities dialog (F6)"
  commit "Changed: Intel Macs now need macOS 11"
  commit "Added: Choose which USBSID-Pico boards to play on (F2)"
  commit "Update the changelog for the next release (#232)"  # no prefix

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"
  assert_eq "exit code" "0" "$?"

  local content
  content="$(cat CHANGELOG.md)"
  assert_contains "changelog created with title" "# Changelog" "$content"
  assert_eq "section header present" "yes" "$(grep -Eq '^## release-[0-9]{8}$' CHANGELOG.md && echo yes || echo no)"
  assert_contains "added entry kept with link" "- Added: Native USBSID-Pico output over USB [#231](https://github.com/Chordian/sidfactory2/pull/231)" "$content"
  assert_not_contains "unprefixed commit skipped" "Sync driver" "$content"
  assert_not_contains "conventional commit skipped" "hdiutil" "$content"
  assert_not_contains "post-tag unprefixed skipped" "Update the changelog" "$content"
  assert_not_contains "pre-tag entry excluded" "Pre-release entry" "$content"
  assert_contains "non-PR parenthesis untouched" "utilities dialog (F6)" "$content"

  # Group order: first - Added: line before first - Changed: and - Fixed: lines.
  local added changed fixed
  added=$(grep -n '^- Added:' CHANGELOG.md | head -1 | cut -d: -f1)
  changed=$(grep -n '^- Changed:' CHANGELOG.md | head -1 | cut -d: -f1)
  fixed=$(grep -n '^- Fixed:' CHANGELOG.md | head -1 | cut -d: -f1)
  assert_eq "group order" "yes" "$([ -n "$added" ] && { [ -z "$changed" ] || [ "$added" -lt "$changed" ]; } && { [ -z "$fixed" ] || [ "$added" -lt "$fixed" ]; } && echo yes || echo no)"
}

test_insert_before_existing_build_section() {
  fixture
  commit "Added: Old-style entry (#230)"
  git tag release-20260314
  commit "Added: New feature (#240)"
  printf '# Changelog\n\n### Build 20260314\n\n- Added: Old\n' > CHANGELOG.md

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"
  assert_eq "exit code" "0" "$?"

  local content order
  content="$(cat CHANGELOG.md)"
  order=$(grep -n '^# Changelog\|^## release-\|^### Build' CHANGELOG.md | cut -d: -f2- | tr '\n' '|')
  assert_eq "new section between title and old build section" "# Changelog|## release-$(date +%Y%m%d)|### Build 20260314|" "$order"
  assert_contains "old entry kept" "- Added: Old" "$content"
  assert_eq "blank line before existing build section" "yes" "$(awk '/^- Added: New feature/ { getline nxt; exit (nxt == "" ? 0 : 1) }' CHANGELOG.md && echo yes || echo no)"
}

test_append_when_no_build_section() {
  fixture
  commit "Initial"
  git tag release-20260314
  commit "Added: New feature (#240)"
  printf '# Changelog\n\nSome intro text.\n' > CHANGELOG.md

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"
  assert_eq "exit code" "0" "$?"

  local content order
  content="$(cat CHANGELOG.md)"
  order=$(grep -n '^# Changelog\|^## release-' CHANGELOG.md | cut -d: -f2- | tr '\n' '|')
  assert_eq "section appended after intro" "# Changelog|## release-$(date +%Y%m%d)|" "$order"
  assert_contains "intro kept" "Some intro text." "$content"
}

test_no_release_tag() {
  fixture
  commit "Added: Something (#240)"

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"
  assert_eq "exit code" "1" "$?"
  assert_eq "stderr non-empty" "yes" "$([ -s "$tmp/err.log" ] && echo yes || echo no)"
  assert_eq "changelog not created" "no" "$([ -f CHANGELOG.md ] && echo yes || echo no)"
}

test_no_prefixed_entries() {
  fixture
  commit "Initial"
  git tag release-20260314
  commit "Update the changelog for the next release (#232)"
  printf '# Changelog\n\nOld content.\n' > CHANGELOG.md
  cp CHANGELOG.md "$tmp/before.md"

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"
  assert_eq "exit code" "1" "$?"
  assert_eq "stderr non-empty" "yes" "$([ -s "$tmp/err.log" ] && echo yes || echo no)"
  assert_eq "changelog untouched" "identical" "$(cmp -s CHANGELOG.md "$tmp/before.md" && echo identical || echo changed)"
}

test_same_day_section_untouched() {
  fixture
  commit "Initial"
  git tag release-20260314
  commit "Added: First feature (#240)"
  bash "$SCRIPT_DIR/generate_changelog.sh" >/dev/null 2>&1
  commit "Added: Second feature (#241)"
  cp CHANGELOG.md "$tmp/before.md"

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"
  assert_eq "exit code" "0" "$?"
  assert_eq "changelog untouched on same-day re-run" "identical" "$(cmp -s CHANGELOG.md "$tmp/before.md" && echo identical || echo changed)"
  assert_not_contains "later entry not merged in" "Second feature" "$(cat CHANGELOG.md)"
}

test_happy_path
test_insert_before_existing_build_section
test_append_when_no_build_section
test_no_release_tag
test_no_prefixed_entries
test_same_day_section_untouched
test_same_day_rerun_after_tagging
test_same_day_guard_tolerant
summary
