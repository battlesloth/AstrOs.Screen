# T-002: Version builds from VERSION and git

<!-- File: .docs/tasks/T-002-versioning.md. Branch: feature/T-002-versioning. PR title: "T-002: Version builds from VERSION and git". -->

## Context

- **Release pipeline (C).** Design §4: `.docs/specs/20261205-1114-workflow-and-release-pipeline-design.md`. Needs T-001 (`./idf.sh`).
- **Today** the firmware has no version. ESP-IDF embeds `PROJECT_VER` in `esp_app_desc_t.version` and logs it at boot (`App version:`), so setting `PROJECT_VER` before `project()` versions the binary without touching firmware source.
- **The model is AstrOs.ESP's `scripts/version_gen.py`, with one deliberate change.** The dev number counts all commits, not commits since the last tag. RC tags land on `main`'s merge commits, which are never reachable from `develop`; ESP's `develop` still counts from `v1.2.0-RC.6`. With no tags yet, ESP's rule would read `1.0.0-dev.0` on every Screen dev build.
- **Two tags on one commit:** when `release/rel_X.Y` is cut at an RC-tagged commit, that commit carries `vX.Y.0-RC.N` and `vX.Y.0`. `git describe` picks between them unpredictably, so the resolver chooses explicitly.

## Contract (pinned — do not change)

- **`VERSION`** (repo root): the single line `1.0.0`.
- **Version tags** match `^v\d+\.\d+\.\d+(-RC\.\d+)?$`. Other tags are ignored.
- **Resolution:**
  - **One or more version tags on HEAD:** the highest release tag (no suffix) wins. If there is none, the highest RC wins, compared numerically. The leading `v` is stripped.
  - **Otherwise:** `<base>-dev.<N>`, with N = `git rev-list --count HEAD` and `base` = `VERSION`, all whitespace removed, then any `-RC.<n>` suffix removed (case-insensitive).
  - **Git failure** (not a repo, git missing, dubious ownership): `<base>-dev.0`.
  - A missing `VERSION` counts as `0.0.0`, with a warning on stderr.
- **`scripts/version_gen.py`** (stdlib only; Python ≥ 3.8 via `from __future__ import annotations`, because it runs inside the container). Its git calls use argv lists, never a shell.
  - `read_base_version(path: Path) -> str`: strips all whitespace, including CRLF.
  - `VERSION_TAG_RE`: the tag pattern above, compiled.
  - `resolve_version(base_version: str, head_tags: list[str], commit_count: int | None) -> str`: pure, the unit-test seam. `commit_count=None` means git failed.
  - **CLI** `python3 scripts/version_gen.py [--repo PATH] [--deps]`. `--repo` defaults to the parent of `scripts/`.
    - Without `--deps`: prints the version on stdout. Exits 0 when git answered, or 3 when it fell back, with the reason on stderr.
    - With `--deps`: prints one absolute path per line, existing paths only, whose change must re-run CMake configure:
      - `VERSION`
      - git's `HEAD` (`git rev-parse --git-path HEAD`, which is worktree-aware)
      - the loose ref HEAD points to, when it exists. When it doesn't (the branch is packed, e.g. after `git gc`), the nearest existing directory above where it would be.
      - `packed-refs`, when it exists

      *Amended 2026-12-05 during implementation:* the original list had no entry for a packed branch. The next commit then creates a loose ref and touches none of the listed files, so the build kept the old number (Review focus 4). Creating that file changes its directory's mtime, which is what Ninja compares. Pinned by `test_commit_after_pack_refs_touches_a_listed_path`.

      Always exits 0; on git failure it prints only `VERSION`.
  - T-004's `next_tag.py` imports `read_base_version` and `VERSION_TAG_RE`.
- **Root `CMakeLists.txt`:**
  - Before `include($ENV{IDF_PATH}/tools/cmake/project.cmake)`, run the script with `${PYTHON}` if defined (idf.py passes it), else `python3`. Set `PROJECT_VER` from its output.
  - Append the `--deps` paths to the directory property `CMAKE_CONFIGURE_DEPENDS`.
  - Exit 3: `message(WARNING "version_gen: git unavailable; building as <version>")`.
  - Any other non-zero exit, or empty output: `FATAL_ERROR`.
- No firmware source change.

## Task

1. **Tests first:** `scripts/test_version_gen.py` (unittest). Integration tests make a temp repo with `git init`, a `VERSION` file and `git commit --allow-empty`, then call the CLI with `--repo`. The tests set `GIT_AUTHOR_NAME/EMAIL` and `GIT_COMMITTER_NAME/EMAIL` in their subprocess environment, so they pass on a CI runner with no git identity. Model file: `../AstrOs.ESP/scripts/version_gen.py`.
   - **Pure:**
     - `resolve_version("1.0.0", ["v1.0.0"], 5) == "1.0.0"`
     - `resolve_version("1.0.0", ["v1.0.0-RC.3"], 5) == "1.0.0-RC.3"`
     - `resolve_version("1.0.0", ["v1.0.0-RC.3", "v1.0.0"], 9) == "1.0.0"` (review focus 1)
     - `resolve_version("1.0.0", ["v1.0.0-RC.2", "v1.0.0-RC.10"], 9) == "1.0.0-RC.10"`
     - `resolve_version("1.0.0", [], 42) == "1.0.0-dev.42"`
     - `resolve_version("1.0.0", ["v.0.3.0", "test", "v1.0"], 7) == "1.0.0-dev.7"`
     - `resolve_version("1.1.0-RC.2", [], 3) == "1.1.0-dev.3"`, and the same with `-rc.2`
     - `resolve_version("1.0.0", [], None) == "1.0.0-dev.0"`
     - `read_base_version` on a file containing `"1.0.0\r\n"` returns `"1.0.0"` (review focus 5)
   - **CLI:**
     - Three commits print `1.0.0-dev.3` and exit 0.
     - `git checkout --detach HEAD~1` prints `1.0.0-dev.2` (review focus 4).
     - A tag `v1.0.0-RC.1` on HEAD prints `1.0.0-RC.1`.
     - A non-repo directory with `VERSION` prints `1.0.0-dev.0` and exits 3.
   - **`--deps`:**
     - On a branch: lists `VERSION`, `HEAD` and `refs/heads/<branch>`.
     - After `git pack-refs --all`: lists `packed-refs`, and every listed path exists (review focus 4).
     - After `git pack-refs --all`, a new commit on the branch changes the mtime of at least one listed path (amended, see Contract).
     - Detached HEAD: lists `HEAD` and no ref file.
   - Run: `python3 -m unittest discover -s scripts -p 'test_*.py' -v`. All fail before step 2.
2. **Implement `scripts/version_gen.py`** to the contract until the tests pass.
3. **`VERSION`** file and the root `CMakeLists.txt` hook-up.
4. **Docs:**
   - `CLAUDE.md` § Release workflow: the version rules and where the version shows (the `App version:` boot line, `build/project_description.json`).
   - `CLAUDE.md` § Build / flash: a new tag alone doesn't re-run configure, so run `./idf.sh reconfigure`. CI always builds clean.
   - A `scripts/README.md` like ESP's.

## Acceptance criteria

- [x] `python3 -m unittest discover -s scripts -p 'test_*.py'` passes on the host.
- [x] After `./idf.sh build`:
  - `build/project_description.json`'s `project_version` equals `1.0.0-dev.<git rev-list --count HEAD>`.
  - `grep -c` of that string in `build/main.bin` is at least 1.
- [x] On a scratch branch, `git commit --allow-empty -m scratch` then `./idf.sh build` (no reconfigure, no fullclean) gives `project_version` N+1. Delete the scratch branch afterwards.
- [x] A local tag `v1.0.0-RC.99` on HEAD, then `./idf.sh reconfigure build`, gives `project_version` `1.0.0-RC.99`. Delete the tag afterwards; it is never pushed.
- [x] `./idf.sh exec env GIT_DIR=/nonexistent idf.py reconfigure` prints the CMake warning naming `1.0.0-dev.0`. Run `./idf.sh reconfigure` afterwards.
- [x] Two `./idf.sh build`s in a row: the second doesn't re-run configure (no "-- Configuring done" line), so there is no reconfigure loop.
- [x] **Bench (Jeff):** the boot log shows `App version:      1.0.0-dev.N`.
- [x] Docs updated.

## Out of scope

- Tags and CI (T-003, T-004).
- A generated C header, or showing the version in the UI (Backlog).
- Renaming the CMake project (Backlog).
- Any change to ESP's resolver in AstrOs.ESP.

## Verification

- The unit tests, then the acceptance commands in order.

## Implementation checklist

- [x] Task file: this checklist
- [x] Tests first: `scripts/test_version_gen.py`, seen failing
- [x] `scripts/version_gen.py` until the tests pass
- [x] `VERSION` and the root `CMakeLists.txt` hook-up
- [x] Acceptance: `project_version`, commit bump, tag, git-failure warning, no reconfigure loop
- [x] Docs: `CLAUDE.md`, `scripts/README.md`
- [x] Bench (Jeff, 2026-12-05): the `App version:` boot line

## Results (2026-12-05)

All acceptance criteria pass. Everything but the bench was scripted and run from scratch on the final commit:

- 20 unittests pass on the host (Python 3.12) and in the container (3.10).
- `project_version` is `1.0.0-dev.30`, and the string is in `main.bin`.
- An empty commit builds as `-dev.31` with no manual reconfigure.
- A local `v1.0.0-RC.99` tag builds as `1.0.0-RC.99`.
- With `GIT_DIR=/nonexistent`, configure warns `version_gen: git unavailable; building as 1.0.0-dev.0`.
- Back-to-back builds don't re-run configure.
- Review focus 4, checked in a throwaway clone: after `git pack-refs --all`, the next commit builds as the new number, and a detached HEAD builds with its own count. Neither loops.

Other findings:
- **Contract amended:** `--deps` for a packed branch ref; see the note in Contract. The pinned list would have left the first commit after `git gc` building with the previous number. A RED unittest proved it before the fix.
- **`read_base_version` lets a missing `VERSION` raise;** the CLI maps that to `0.0.0` with a warning. T-004's `next_tag.py` must fail rather than tag `v0.0.0`.
- **Builds before this task** (`git checkout` of an older commit) get ESP-IDF's own `git describe` version, e.g. `710cd0f`, because they predate the hook.
- `scripts/__pycache__/` is now gitignored (the tests import the module).
- **Bench (2026-12-05):** the Screen's boot log showed `App version:      1.0.0-dev.51`, and after T-001's GT911 fix `1.0.0-dev.52`, each matching `python3 scripts/version_gen.py` for its commit. The firmware they replaced reported `e31d374-dirty`, ESP-IDF's own `git describe`.
