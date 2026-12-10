# T-013: Release-pipeline guards: no RC after its release, no release from a mistyped branch, no malformed VERSION

<!-- File: .docs/tasks/completed/T-013-release-guards.md. Branch: feature/T-013-release-guards. PR title: "T-013: Release-pipeline guards". -->

## Context

T-004's final review (2026-12-05) found three ways the pipeline can publish something wrong without failing. Jeff chose to guard all three before the first `develop` → `main` merge (2026-12-07, `PLAN.md` § Standalone tasks). On 2026-12-09, when he asked to cut the first release, he chose to do T-013 first.

1. **An RC after its release.** `next_tag.py rc` keeps issuing `v1.0.0-RC.N` after `v1.0.0` is released, if `VERSION` wasn't bumped after the cut (CLAUDE.md § Release workflow, step 4). T-004 pinned this as `test_other_versions_and_releases_ignored` and noted it.
2. **A release from a mistyped branch.** `next_tag.py release release/rel_1.1` publishes `v1.1.0` from a `main` whose `VERSION` says `1.0.0`. Its binary would say `1.1.0`, because the release tag wins in `version_gen.py`.
3. **A malformed VERSION.** `version_gen.py` builds whatever `VERSION` holds: `1.0` builds as `1.0-dev.N`. The mistake only surfaces at the next RC, where `next_tag.py` refuses it, after the merge to `main`. A UTF-8 byte-order mark, which some Windows editors write, gets into the version string, and `next_tag.py` rejects it.

## Contract (pinned — do not change)

- The tag formats (`vX.Y.Z`, `vX.Y.Z-RC.N`), the release branch format (`release/rel_X.Y`), and the release artifact names.
- `next_tag.py`'s exits: it prints the tag and exits 0; exit 2 for refused input, with the reason on stderr and nothing on stdout; exit 1 when `git tag -l` fails. The workflows already fail the run on any non-zero exit, so they don't change.
- `version_gen.py`'s rules for a well-formed `VERSION` (T-002): the tags on HEAD, `-dev.<rev-list count>`, exit 3 and `-dev.0` when git is unusable, and a missing `VERSION` counting as `0.0.0`. CMake's handling stays as it is: exit 3 is a warning, any other non-zero exit is `FATAL_ERROR`.
- **Amended by Jeff's choice of guard 3:** T-002 let `VERSION` carry an `-RC.N` suffix, stripped case-insensitively. Strict `X.Y.Z` rejects it. A suffix can never reach an RC anyway (`next_tag.py rc` already requires `X.Y.Z`), so tolerating it would let exactly the bad bump through that guard 3 is for.

## Task

Tests first (`superpowers:test-driven-development`), seen failing, then the code.

1. **`scripts/version_gen.py`:**
   - `BASE_VERSION_RE` moves here from `next_tag.py`.
   - New `validate_base_version(base: str) -> None` raises `ValueError` naming the value unless it is `X.Y.Z` (ASCII digits).
   - `read_base_version` reads the file as `utf-8-sig`, so a byte-order mark is dropped.
   - `resolve_version` stops stripping an `-RC.N` suffix.
   - `main()` validates `VERSION` before git, when the file exists. A malformed or undecodable file prints the reason on stderr, prints nothing on stdout, and exits 2, so CMake's configure fails. `--deps` doesn't validate.
2. **`scripts/next_tag.py`:**
   - `next_rc_tag(base_version, tags)` also raises `ValueError` when a release tag `v<VERSION>` exists, saying to bump `VERSION`.
   - `next_release_tag(branch, base_version, tags)` takes `VERSION` too, validates it, and raises when the branch's X.Y isn't `VERSION`'s, naming the branch it expected. Only X.Y is compared, so a patch on `release/rel_1.0` still works whatever `VERSION`'s patch number is.
   - The `release` command reads `VERSION`: missing gives exit 2, as for `rc`.
3. **Tests:**
   - `test_next_tag.py` and `test_version_gen.py` cover each guard, through the functions and through the CLI.
   - The case T-004 pinned (`test_other_versions_and_releases_ignored`) no longer lists `v1.0.0` among the tags.
   - T-002's two suffix tests become rejections.
4. **Docs:**
   - `CLAUDE.md` § Release workflow (versioning, compute-tag);
   - `scripts/README.md`;
   - both scripts' docstrings;
   - a `local-build.md` case: a malformed `VERSION` fails the build.

## Acceptance criteria

- [x] `python3 -m unittest discover -s scripts -p 'test_*.py'` passes, with each new test seen failing first.
- [x] `next_tag.py rc` exits 2 once `v<VERSION>` is tagged, and still prints `v1.0.0-RC.1` in this repo today.
- [x] `next_tag.py release release/rel_1.1` exits 2 here, naming `release/rel_1.0`. `release/rel_1.0` prints `v1.0.0`.
- [x] `VERSION` set to `1.0` makes `./idf.sh reconfigure` fail with the reason. A `VERSION` with a byte-order mark builds as `1.0.0-dev.N`.
- [x] `./idf.sh build` passes with the real `VERSION`.
- [x] Docs updated.

## Out of scope

- The workflows. Their compute-tag step already stops on exit 2.
- A missing `VERSION` file. It still builds as `0.0.0` with a warning (T-002).
- Other release checks, such as `VERSION` going backwards or a patch number above 0 in `VERSION`.
- T-012, and the release itself (T-004's GitHub criteria).

## Verification

- `python3 -m unittest discover -s scripts -p 'test_*.py' -v` passes on the host.
- In this repo: `python3 scripts/next_tag.py rc` prints `v1.0.0-RC.1`. `python3 scripts/next_tag.py release release/rel_1.0` prints `v1.0.0`, and `release/rel_1.1` exits 2.
- A throwaway local tag `v1.0.0` (deleted after, never pushed) makes `next_tag.py rc` exit 2.
- `printf '1.0\n' > VERSION && ./idf.sh reconfigure` fails with `version_gen failed (exit 2)` naming `1.0`. A `VERSION` with a byte-order mark reconfigures as `1.0.0-dev.N`. Then `git checkout VERSION`.
- `./idf.sh build` passes.

## Implementation checklist

- [x] Tests first: 18 new in `test_next_tag.py` and `test_version_gen.py`, and T-002's two suffix tests removed. Seen failing: 11 failures and 24 errors, all from the missing guards, the missing `validate_base_version` and the new `VERSION` argument.
- [x] `version_gen.py`: `validate_base_version`, `utf-8-sig`, exit 2; no more suffix stripping.
- [x] `next_tag.py`: the RC-after-release and branch-vs-`VERSION` guards.
- [x] Green: 65 tests, also under `LC_ALL=C`.
- [x] End to end here:
  - `rc` printed `v1.0.0-RC.1`;
  - `release release/rel_1.0` printed `v1.0.0`;
  - `release/rel_1.1` exited 2, naming `release/rel_1.0`;
  - a throwaway local `v1.0.0` tag made `rc` exit 2 (the tag was deleted, never pushed).
- [x] In the container: `VERSION` `1.0` made `./idf.sh reconfigure` exit 2 with `version_gen failed (exit 2) … got '1.0'`. A byte-order mark plus CRLF configured as `1.0.0-dev.151`. `./idf.sh build` passes with the real `VERSION`.
- [x] Docs: `CLAUDE.md` (versioning, compute-tag), `scripts/README.md`, both docstrings, `local-build.md` case 16.

