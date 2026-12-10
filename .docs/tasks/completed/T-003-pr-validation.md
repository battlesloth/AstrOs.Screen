# T-003: Validate PRs and set the formatting baseline

<!-- File: .docs/tasks/T-003-pr-validation.md. Branch: ci/T-003-pr-validation. PR title: "T-003: Validate PRs and set the formatting baseline". -->

## Context

- **Release pipeline (C).** Design §5: `.docs/specs/20261205-1114-workflow-and-release-pipeline-design.md`. Needs T-001 (`./idf.sh`) and T-002 (`scripts/test_version_gen.py` runs in CI).
- **Measured 2026-12-05** with clang-format 18.1.8 (on Jeff's machine at `~/.platformio/penv/bin/clang-format`) against AstrOs.ESP's `.clang-format`:
  - 14 files in `main/` (outside `main/ui/`) fail. `main.cpp` (2-space indent) fails worst at 496 warnings, then `storage/strorage_manager.cpp` at 120.
  - `.squareline/assets/*.c` (generated fonts) also fail.
- **With `SortIncludes: Never`,** stripping all whitespace leaves two files that still differ:
  - `main/httpclient/astros_http_client.cpp`: two long comments re-wrapped.
  - `main/lvgl_macros.h`: `CONFIG_LV_ASSERT_HANDLER` split onto `\` continuation lines.
- **ESP's precedent:** it did one full-repo reformat as a baseline, then checks changed files only.
- **Model files** (sibling checkout): `../AstrOs.ESP/.clang-format`, `../AstrOs.ESP/.githooks/pre-commit`, `../AstrOs.ESP/.git-blame-ignore-revs`, and `../AstrOs.ESP/.github/workflows/pr-validation.yml` (its `clang-format` job).

## Contract (pinned — do not change)

- **`.clang-format`** = AstrOs.ESP's file plus `SortIncludes: Never`, with the header comment adapted.
- **clang-format version:** 18.1.8 (PyPI `clang-format==18.1.8`).
- **Exclusions,** identical in the hook, the check script and CI: `main/ui/`, `.squareline/`, `components/`.
- **The baseline commit is formatting-only.** Its SHA goes in `.git-blame-ignore-revs`.
- **`scripts/check-format.sh <base-ref> <head-ref>`:**
  - Checks the C/C++ files (`*.c *.cpp *.h *.hpp`) added, copied, modified or renamed between the two refs, minus the exclusions, with `clang-format --dry-run --Werror`.
  - When no files are left, it prints `No C/C++ files to check.` and exits 0. On a violation it exits non-zero.
  - The binary is `$CLANG_FORMAT` if set, else `clang-format` on `PATH`, else `~/.platformio/penv/bin/clang-format`.
  - CI and Jeff run the same script.
- **`.github/workflows/pr-validation.yml`:**
  - Triggers: PRs to `main`, `develop` and `release/rel_*`, plus `workflow_dispatch`. Concurrency `pr-validation-<PR or ref>`, `cancel-in-progress: true`.
  - **`build`:** checkout with `fetch-depth: 0`, then `IDF_CONTAINER_ENGINE=docker ./idf.sh build`.
  - **`format`:** checkout with `fetch-depth: 0`; `pip install 'clang-format==18.1.8'`; `scripts/check-format.sh <PR base SHA> <PR head SHA>`. Under `workflow_dispatch`, compare `origin/develop` to `HEAD`.
  - **`script-tests`:** `pip install 'clang-format==18.1.8'`, then `python3 -m unittest discover -s scripts -p 'test_*.py' -v`.
- No firmware behavior change.

## Task

1. **`.clang-format`** and **`.githooks/pre-commit`:**
   - The hook is ESP's: it formats staged C/C++ files in place and re-stages them, and skips with a message when clang-format is missing.
   - Its skip list becomes `main/ui/*|.squareline/*|components/*`.
2. **Tests first:** `scripts/test_check_format.py` (unittest; skipped when no clang-format is found). Each test builds a temp repo containing the repo's `.clang-format`, commits as a fixed identity (`GIT_AUTHOR_*` / `GIT_COMMITTER_*` env) and calls the script:
   - `test_no_cpp_changes_passes`: only a `.md` file changed; exit 0, prints `No C/C++ files to check.`
   - `test_excluded_only_passes`: a badly formatted `main/ui/x.c` changed; exit 0.
   - `test_misformatted_fails`: a badly formatted `main/x.cpp`; non-zero exit.
   - `test_clean_passes`: a well-formatted `main/x.cpp`; exit 0.
3. **Implement `scripts/check-format.sh`** until those tests pass.
4. **Baseline commit:**
   - Run `clang-format -i` on every tracked C/C++ file outside the exclusions.
   - Commit it as `style: apply .clang-format baseline`. Nothing else goes in that commit.
   - Then run the whitespace-stripped comparison of every changed file against `HEAD~1`. Only the two files in Context may differ, and only as described. Record the result in this file.
5. **`.git-blame-ignore-revs`** with the baseline SHA, in the next commit.
6. **`.github/workflows/pr-validation.yml`.**
7. **Docs (`CLAUDE.md`):**
   - The Style convention and how to activate the hook: `git config core.hooksPath .githooks`.
   - What PR validation runs.
   - Drop "no linter yet" and the `main.cpp` 2-space note.

## Acceptance criteria

- [x] `python3 -m unittest discover -s scripts -p 'test_*.py'` passes on the host with `CLANG_FORMAT=~/.platformio/penv/bin/clang-format`, and none of the format tests is skipped.
- [x] After the baseline, `scripts/check-format.sh 4b825dc642cb6eb9a060e54bf8d69288fbee4904 HEAD` (the empty tree, so every file is checked) passes.
- [x] The whitespace-stripped comparison shows only the two known files, with diffs exactly as described in Context.
- [x] `./idf.sh fullclean && ./idf.sh build` passes after the baseline.
- [x] **Hook:** with `core.hooksPath` set, a staged misformatted `main/` file is reformatted and re-staged, and a staged misformatted `main/ui/` file is left alone. Revert both test edits.
- [x] **GitHub (Jeff pushes and opens the PR):**
  - `build`, `format` and `script-tests` are green.
  - A throwaway commit with a misformatted line in a `main/` file and a compile error turns `format` and `build` red. Drop it before merge.
- [x] `CLAUDE.md` updated.

## Out of scope

- RC and release workflows (T-004).
- Formatting or changing the excluded folders.
- Lint beyond clang-format.
- Any code change beyond the baseline.

## Verification

- The acceptance criteria in order. The comparison loop for step 4:
  `for f in $(git diff --name-only HEAD~1 HEAD); do [ "$(git show HEAD~1:$f | tr -d ' \t\n')" = "$(git show HEAD:$f | tr -d ' \t\n')" ] || echo "differs: $f"; done`

## Implementation checklist

- [x] Task file: this checklist
- [x] `.clang-format` and `.githooks/pre-commit`
- [x] Tests first: `scripts/test_check_format.py`, seen failing
- [x] `scripts/check-format.sh` until the tests pass
- [x] Baseline commit (formatting only) and the whitespace comparison
- [x] `.git-blame-ignore-revs`
- [x] `.github/workflows/pr-validation.yml`
- [x] Acceptance: full check from the empty tree, clean build, hook behavior
- [x] Docs: `CLAUDE.md`
- [x] GitHub (Jeff): the three jobs green; a throwaway bad commit turns `format` and `build` red

## Results (2026-12-05)

All acceptance criteria pass. The local ones, scripted and run from scratch on the final commit:

- 27 unittests pass, none skipped.
- `check-format.sh` from the empty tree passes on all 16 files.
- `./idf.sh fullclean && ./idf.sh build` passes.
- The hook (tested in a throwaway clone): formats and re-stages a `main/` file, leaves `main/ui/` alone, and leaves a partly staged file untouched.
- actionlint (with shellcheck) passes on the workflow.

GitHub, on PR #2 (`ci/T-003-github-check` into `develop`, a throwaway, not merged, because T-003 was already merged locally):

- **Green:** run 47605816796, head `bfd749e`, one empty commit. All three jobs pass.
  - `build`: `-- App "main" version: 1.0.0-dev.63`. The branch tip counts 62 commits; GitHub builds the PR's merge commit, one more.
  - `format`: `No C/C++ files to check.`
  - `script-tests`: 43 tests, OK.
- **Red:** run 47606084747, head `24fd225`, which adds `int  t003_red_check =;` to `main/main.cpp`.
  - `format` fails: `main/main.cpp:22:4: error: code should be clang-formatted`, then `FAIL  main/main.cpp`.
  - `build` fails: `main/main.cpp:22:22: error: expected primary-expression before ';' token`.
  - `script-tests` stays green.
- The checks reported under the names branch protection requires on `develop`; the three rules match the job `name:`s exactly.

Findings:
- **Baseline:** 11 files reformatted (+712 / −687), not the 14 in Context. Context was measured without `SortIncludes: Never`, so 3 files differed only in include order.
  - The whitespace-stripped comparison flags exactly the two expected files.
  - `astros_http_client.cpp`: one block comment and one `//` comment re-wrapped.
  - `lvgl_macros.h`: `CONFIG_LV_ASSERT_HANDLER`'s `while(1);` on `\` continuation lines.
  - The empty constructor and destructor bodies that collapsed to `{}` are whitespace-only.
- **T-001 bug, fixed here as a quick fix** (`fix(T-001)` commit): the image's git 2.34.1 honors `safe.directory` only from system or global config, so `idf.sh`'s `GIT_CONFIG_COUNT` override was ignored. Under CI's rootful docker every build would have been `-dev.0`.
  - Rootless podman hid it.
  - It was reproduced with `podman --userns=keep-id --user 0`, and `idf.sh` now writes a throwaway `GIT_CONFIG_GLOBAL` inside the container.
- **The hook's departures from ESP's:**
  - It skips and names partly staged files instead of re-staging the whole file.
  - It honors `$CLANG_FORMAT`.
- **`check-format.sh` reads files at `<head-ref>`,** so a local run checks what would be pushed, whatever the working tree holds.
- **The `format` job passes `merge-base(base, head)`,** because `base.sha` is the base branch's tip.
- **AstrOs.ESP's `.git-blame-ignore-revs` uses an abbreviated SHA** (`e46b482`), which git rejects (`fatal: invalid object name`). It's out of scope here and reported to Jeff. This repo's file uses the full SHA.
