# AGENTS.md

Conventions for working in this repository. The release tooling depends on
some of these mechanically — deviations silently break things.

## Commit and PR titles

Every PR must be squash-merged with the PR title used as the commit message.
The title must follow this format:

```text
<PREFIX>: <user-oriented, functional description>
```

- `<PREFIX>` is exactly one of: `Added:`, `Changed:`, `Fixed:`, `Removed:`
  (capitalised, followed by a single space).
- The description is **user-oriented and functional**: what the user gets or
  notices, not how it is implemented. Good: `Added: Choose which SIDs to play
  on (F3)`. Bad: `Added: Refactor SID selector widget`.

This is mechanically enforced by `make prepare_release`
(`tools/generate_changelog.sh`), which generates a new section in
`CHANGELOG.md` from the commit titles since the newest `release-*` tag:

- Titles without a valid prefix are **silently left out** of the changelog.
- A trailing `(#NNN)` is rewritten into a PR link; other parentheticals
  (e.g. `(F6)`) are kept as-is.
- One topic per PR: each title must read as a standalone changelog line.

## Releases

1. Squash-merge PRs per the title convention above.
2. Run `make prepare_release`, review and hand-edit the new section in
   `CHANGELOG.md` (entries are grouped Added → Changed → Fixed → Removed).
   A section with today's `### Build YYYYMMDD` header is never rewritten on
   re-runs, and tagged releases are never touched.
3. Commit `CHANGELOG.md`, then tag `release-YYYYMMDD` (e.g.
   `release-20260314`).

## Git hygiene

- Never develop on `master`; use a feature branch and squash-merge it.
- PRs are **never merged locally** on a developer's machine — always through
  GitHub, and always as a **squash merge** with the PR title as the commit
  message. The changelog generator relies on this: it reads the squash-merge
  commit titles on `master`.
- Do not amend or rewrite history of commits that are already on `master` —
  the changelog is derived from commit titles, and rewriting them breaks the
  correspondence with merged PRs.
