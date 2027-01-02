# Changelog Generation Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** Generate `changelog.md` at release time from squash-merge commit titles that follow the `Added:` / `Changed:` / `Fixed:` / `Removed:` convention, via `make changelog`.

**Architecture:** A standalone bash script `tools/generate_changelog.sh` operating on the current working directory: find the newest `release-*` tag, collect commit subjects since it, keep prefixed ones, group them in the README's current category order, rewrite `(#NNN)` suffixes into PR links, and insert a new `### Build YYYYMMDD` section into `changelog.md`. A Makefile target is the front door; the changelog content migrates out of README.md.

**Tech Stack:** bash, git, sed/awk, GNU coreutils. No new dependencies.

**Spec:** `docs/superpowers/specs/2027-01-02-changelog-generation-design.md`

## Global Constraints

- Bash only — no Python, no other runtimes. Only git, sed, awk, grep, coreutils.
- Entry filter regex: `^(Added|Changed|Fixed|Removed):` followed by a space.
- Group order in generated sections: Added, Changed, Fixed, Removed.
- PR link rewrite: `(#NNN)` → `[#NNN](https://github.com/Chordian/sidfactory2/pull/NNN)` — digits only, so titles like `(F6)` or `(Big Sur)` are untouched.
- Section header: `### Build YYYYMMDD` from the current date (`date +%Y%m%d`).
- Exit codes: 0 on success; 1 with a stderr message when no `release-*` tag exists or no prefixed commits are found — in error cases `changelog.md` must not be touched.
- Non-prefixed commits are skipped silently (no warnings for them).
- Development happens on a feature branch, never on master.

## Review Focus

- Repository with no `release-*` tag yet (fresh history): script prints an error to stderr and exits 1 without creating or modifying `changelog.md`. → Task 3 test.
- No prefixed commits since the last release tag: exit 1, `changelog.md` untouched. → Task 3 test.
- `changelog.md` does not exist: script creates it with a `# Changelog` heading. → Task 1 test.
- Existing `changelog.md` with no `### Build ` section: generated section is appended at the end. → Task 2 test.
- Titles containing parentheses that are not PR references, e.g. `Crash after packing from the utilities dialog (F6)`: the parenthetical stays as-is, no link is produced. → Task 1 test.

---

### Task 1: Test harness + happy path

**Files:**
- Create: `tools/test_generate_changelog.sh`
- Create: `tools/generate_changelog.sh`

**Interfaces:**
- Consumes: nothing.
- Produces: `tools/generate_changelog.sh` — no arguments, operates on the current working directory, writes/updates `changelog.md` there, prints a one-line summary to stdout, errors to stderr, exit 0 on success. `tools/test_generate_changelog.sh` — no arguments, builds throwaway git repos in `mktemp -d` dirs, prints `PASS`/`FAIL` lines plus a final count, exits non-zero if any test failed. Test helpers: `assert_eq <desc> <expected> <actual>`, `assert_contains <desc> <needle> <haystack>`, and a `fixture` helper that creates a temp git repo (with `user.name`/`user.email` configured and an initial empty commit) and a `commit <subject>` helper using `git commit --allow-empty`.

- [ ] **Step 1: Write the failing test**

`tools/test_generate_changelog.sh` with helpers as above and this test:

```bash
test_happy_path() {
  fixture
  commit "Added: Native USBSID-Pico output over USB (#231)"
  commit "USBSID-Pico: Sync driver"                # skipped: no prefix
  commit "build(macos): replace hdiutil (#235)"    # skipped: conventional style
  commit "Fixed: Crash after packing from the utilities dialog (F6)"
  commit "Changed: Intel Macs now need macOS 11"
  git tag release-20260314
  commit "Added: Choose which USBSID-Pico boards to play on (F2)"
  commit "Update the changelog for the next release (#232)"  # after tag, no prefix

  bash "$SCRIPT_DIR/generate_changelog.sh" >"$tmp/out.log" 2>"$tmp/err.log"

  assert_eq "exit code" "0" "$?"
  assert_contains "changelog created with title" "# Changelog" "$(cat changelog.md)"
  assert_contains "section header present" "^### Build [0-9]{8}$" "$(grep -E '^### Build [0-9]{8}$' changelog.md)"
  assert_contains "added entry kept with link" "- Added: Native USBSID-Pico output over USB \[#231\](https://github.com/Chordian/sidfactory2/pull/231)" "$(cat changelog.md)"
  assert_contains "unprefixed commit skipped" "Sync driver" "not-in-output"
  assert_contains "conventional commit skipped" "hdiutil" "not-in-output"
  assert_contains "post-tag unprefixed skipped" "Update the changelog" "not-in-output"
  assert_contains "non-PR parenthesis untouched" "utilities dialog (F6)" "$(cat changelog.md)"
  assert_eq "group order" "Added: Choose which" "first entry under Added"   # see note
}
```

For the group-order assertion, extract the entries after the `### Build` line and verify the first `- Added:` line comes before the first `- Changed:` and `- Fixed:` lines (e.g. capture line numbers with `grep -n` and compare). `SCRIPT_DIR` is the directory of the test script; `$tmp` is a scratch dir per test. The "not-in-output" assertions are `! grep -q` checks written in the same helper style.

- [ ] **Step 2: Run the test to verify it fails**

Run: `bash tools/test_generate_changelog.sh`
Expected: FAIL — `tools/generate_changelog.sh` does not exist.

- [ ] **Step 3: Implement the script**

`tools/generate_changelog.sh`, `set -euo pipefail`:

1. `tag=$(git describe --match 'release-*' --abbrev=0)`; failure → stderr message, exit 1.
2. Collect: `git log "$tag"..HEAD --pretty=%s | grep -E '^(Added|Changed|Fixed|Removed): '` (grep finding nothing is the Task 3 error case; tolerate with `|| true` for now but count entries).
3. Rewrite links: `sed -E 's/\(#([0-9]+)\)/[#\1](https:\/\/github.com\/Chordian\/sidfactory2\/pull\/\1)/g'`.
4. Group into the four categories in fixed order; each non-empty category contributes its lines as `- <subject>` list items.
5. Assemble the section: blank line, `### Build $(date +%Y%m%d)`, blank line, entries.
6. If `changelog.md` does not exist, create it with `# Changelog`, a blank line, then the section; otherwise append the section (Task 2 refines insertion).
7. Print `Added N entries to changelog.md` (N = number of entries) to stdout.

- [ ] **Step 4: Run the test to verify it passes**

Run: `bash tools/test_generate_changelog.sh`
Expected: all PASS, exit 0.

- [ ] **Step 5: Commit**

```bash
git add tools/generate_changelog.sh tools/test_generate_changelog.sh
git commit -m "Add changelog generation script with tests"
```

### Task 2: Insertion into an existing changelog.md

**Files:**
- Modify: `tools/generate_changelog.sh`
- Modify: `tools/test_generate_changelog.sh`

**Interfaces:**
- Consumes: Task 1's script and test harness.
- Produces: insertion rule — the new section is inserted immediately before the first line matching `^### Build ` in an existing `changelog.md`; if no such line exists, appended at the end after a trailing blank line.

- [ ] **Step 1: Write the failing tests**

Two tests in `tools/test_generate_changelog.sh`, reusing `fixture`:

```bash
test_insert_before_existing_build_section()   # fixture with a tagged prefixed commit; pre-seed changelog.md:
                                              # "# Changelog\n\n### Build 20260314\n\n- Added: Old\n"
                                              # expected: new "### Build" section sits between "# Changelog" and "### Build 20260314"

test_append_when_no_build_section()           # pre-seed changelog.md: "# Changelog\n\nSome intro text.\n"
                                              # expected: new section appended at end
```

- [ ] **Step 2: Run the tests to verify they fail**

Run: `bash tools/test_generate_changelog.sh`
Expected: both new tests FAIL (Task 1 appends naively or would insert at the wrong place).

- [ ] **Step 3: Implement the insertion**

Replace the naive append: with awk, print the assembled section before the first `/^### Build /` line, else at `END`. Write to a temp file, `mv` over `changelog.md`.

- [ ] **Step 4: Run all tests**

Run: `bash tools/test_generate_changelog.sh`
Expected: all PASS, including Task 1's.

- [ ] **Step 5: Commit**

```bash
git add tools/generate_changelog.sh tools/test_generate_changelog.sh
git commit -m "Insert generated section before existing build sections"
```

### Task 3: Error cases — no tag, no entries

**Files:**
- Modify: `tools/generate_changelog.sh`
- Modify: `tools/test_generate_changelog.sh`

**Interfaces:**
- Consumes: Task 1's script and test harness.
- Produces: exit 1 + stderr message + `changelog.md` untouched for both error cases.

- [ ] **Step 1: Write the failing tests**

```bash
test_no_release_tag()    # fixture, one prefixed commit, no tag
                         # expected: exit 1, stderr non-empty, changelog.md does not exist afterwards
test_no_prefixed_entries()  # fixture, tag release-20260314, one unprefixed commit after it
                         # expected: exit 1, stderr non-empty, pre-seeded changelog.md byte-identical (cmp)
```

- [ ] **Step 2: Run the tests to verify they fail**

Run: `bash tools/test_generate_changelog.sh`
Expected: both FAIL.

- [ ] **Step 3: Implement the error paths**

No tag: `git describe` already fails — make the message explicit (`error: no release-* tag found`) and exit 1 before touching anything. No entries: after collection, if zero entries → stderr `error: no changelog entries since <tag>`, exit 1.

- [ ] **Step 4: Run all tests**

Run: `bash tools/test_generate_changelog.sh`
Expected: all PASS.

- [ ] **Step 5: Commit**

```bash
git add tools/generate_changelog.sh tools/test_generate_changelog.sh
git commit -m "Fail cleanly when no release tag or no entries"
```

### Task 4: Makefile target

**Files:**
- Modify: `Makefile` (repo root)

**Interfaces:**
- Consumes: `tools/generate_changelog.sh`.
- Produces: `make changelog` runs the generator from the repo root.

- [ ] **Step 1: Add the target**

Add to the root `Makefile` alongside the existing targets:

```make
changelog:
	bash tools/generate_changelog.sh
```

- [ ] **Step 2: Verify**

Run: `make -n changelog`
Expected: prints `bash tools/generate_changelog.sh` and nothing else.

- [ ] **Step 3: Commit**

```bash
git add Makefile
git commit -m "Add make changelog target"
```

### Task 5: Migration — changelog.md, README, DEVELOPMENT.md

**Files:**
- Create: `changelog.md` (repo root)
- Modify: `README.md`
- Modify: `DEVELOPMENT.md`

**Interfaces:**
- Consumes: nothing from earlier tasks (content migration is by hand).
- Produces: `changelog.md` as the canonical changelog; README links to it.

- [ ] **Step 1: Create `changelog.md`**

Move the changelog content from README.md verbatim: `# Changelog` heading, a one-line intro ("Changes per release; new entries come from squash-merged PR titles using the Added:/Changed:/Fixed:/Removed: convention."), then the current `### Next release` section followed by all existing dated `### Build …` sections in current order. Remove nothing from the entry text.

- [ ] **Step 2: Shrink README's Changelog section**

Replace the `### Next release` and all dated build sections in README.md with a single line linking to `changelog.md`. Keep the badges and the issue-tracker line where they are.

- [ ] **Step 3: Document the release step in DEVELOPMENT.md**

In the "Releases and nightly builds" section, add: at release preparation, run `make changelog`, review the `changelog.md` diff and hand-polish entries if needed, commit, then tag `release-YYYYMMDD` as before. Also note the convention: PR titles must start with `Added:`, `Changed:`, `Fixed:` or `Removed:` and be user-oriented; non-conforming titles are silently excluded.

- [ ] **Step 4: Verify**

Run: `bash tools/test_generate_changelog.sh && make -n changelog && grep -c "^### Build" changelog.md`
Expected: tests pass; make prints the script command; `changelog.md` contains at least the migrated build sections (≥ 4 occurrences of `### Build`/`### Next release` content moved over).

- [ ] **Step 5: Commit**

```bash
git add changelog.md README.md DEVELOPMENT.md
git commit -m "Move changelog out of README and document the release step"
```
