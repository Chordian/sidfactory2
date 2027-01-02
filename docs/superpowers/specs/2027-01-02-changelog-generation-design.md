# Automatic changelog generation — design

## Intent and why

The changelog currently lives in README.md and is maintained by hand. PR
titles already describe changes in a user-oriented, functional way, and the
changelog lines follow a `Added:` / `Changed:` / `Fixed:` / `Removed:`
prefix convention. By adopting the same convention for PR titles, always
squash-merging, and using the PR title as the commit message, the changelog
can be generated from git history at release time.

Why: writing the changelog happens naturally while writing the PR title; no
separate hand-maintained list.

## Goals

- Generate a `changelog.md` from commit messages that follow the prefix
  convention.
- Move the changelog out of README.md.
- Entries are user-oriented and functional, written once in the PR title.

## Non-goals

- No CI automation (no GitHub Action generating or committing the changelog).
- No tracking of unreleased changes ("Next release" section) — released
  sections only.
- No enforcement mechanism (CI title checks) for the convention.

## Constraints

- Script must be bash only (no Python or other runtimes).
- Must work with the existing manual release process: releases are prepared
  by hand and tagged `release-YYYYMMDD` (e.g. `release-20260314`).

## Approaches

1. **Standalone bash script in `tools/`, run via a Makefile target** (chosen).
   `tools/generate_changelog.sh` collects squash-merge commit titles since
   the newest `release-*` tag, filters the prefixed ones, and inserts a new
   dated section at the top of `changelog.md`. `make changelog` runs it.
   Fits the manual release process; the developer reviews and can hand-edit
   the diff before committing.
2. **GitHub Action on `release-*` tags.** Rejected: CI commits to master are
   awkward and remove the chance to proofread before publishing.
3. **Regenerate the whole changelog from all tags.** Rejected: re-renders
   already curated history and conflicts with existing hand-written entries.

## The design

- `tools/generate_changelog.sh` (bash, git + sed/awk only):
  - Find newest release tag: `git describe --match 'release-*' --abbrev=0`.
  - Collect subjects since the tag: `git log <tag>..HEAD --pretty=%s`.
  - Keep lines matching `^(Added|Changed|Fixed|Removed):` followed by a space.
  - Group them in the README's current order: Added, Changed, Fixed, Removed.
  - Rewrite `(#NNN)` suffixes to `[#NNN](https://github.com/Chordian/sidfactory2/pull/NNN)`.
  - Insert a new `### Build YYYYMMDD` section at the top of `changelog.md`
    (after the title/intro), newest section first.
- Root `Makefile` gains a `changelog` target calling the script.
- `README.md`'s Changelog section shrinks to a one-line link to
  `changelog.md`; badges stay.
- `DEVELOPMENT.md` documents the release step: run `make changelog`, review,
  commit, tag.
- Migration: the current "Next release" section from README.md becomes the
  first generated `### Build <date>` section when the next release is cut;
  existing dated sections move verbatim into `changelog.md`.
- Commits/PRs without a valid prefix are skipped silently.

## What's left to the builder

- Exact sed/awk implementation of grouping and link rewriting.
- Behavior when no release tag exists yet or no prefixed commits are found
  (sensible default: create the section with whatever is found, or report
  and exit non-zero when nothing is found — builder's call, kept simple).
