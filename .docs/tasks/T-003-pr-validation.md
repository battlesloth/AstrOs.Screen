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

- [ ] `python3 -m unittest discover -s scripts -p 'test_*.py'` passes on the host with `CLANG_FORMAT=~/.platformio/penv/bin/clang-format`, and none of the format tests is skipped.
- [ ] After the baseline, `scripts/check-format.sh 4b825dc642cb6eb9a060e54bf8d69288fbee4904 HEAD` (the empty tree, so every file is checked) passes.
- [ ] The whitespace-stripped comparison shows only the two known files, with diffs exactly as described in Context.
- [ ] `./idf.sh fullclean && ./idf.sh build` passes after the baseline.
- [ ] **Hook:** with `core.hooksPath` set, a staged misformatted `main/` file is reformatted and re-staged, and a staged misformatted `main/ui/` file is left alone. Revert both test edits.
- [ ] **GitHub (Jeff pushes and opens the PR):**
  - `build`, `format` and `script-tests` are green.
  - A throwaway commit with a misformatted line in a `main/` file and a compile error turns `format` and `build` red. Drop it before merge.
- [ ] `CLAUDE.md` updated.

## Out of scope

- RC and release workflows (T-004).
- Formatting or changing the excluded folders.
- Lint beyond clang-format.
- Any code change beyond the baseline.

## Verification

- The acceptance criteria in order. The comparison loop for step 4:
  `for f in $(git diff --name-only HEAD~1 HEAD); do [ "$(git show HEAD~1:$f | tr -d ' \t\n')" = "$(git show HEAD:$f | tr -d ' \t\n')" ] || echo "differs: $f"; done`

## Implementation checklist

- [ ] Task file: this checklist
- [ ] `.clang-format` and `.githooks/pre-commit`
- [ ] Tests first: `scripts/test_check_format.py`, seen failing
- [ ] `scripts/check-format.sh` until the tests pass
- [ ] Baseline commit (formatting only) and the whitespace comparison
- [ ] `.git-blame-ignore-revs`
- [ ] `.github/workflows/pr-validation.yml`
- [ ] Acceptance: full check from the empty tree, clean build, hook behavior
- [ ] Docs: `CLAUDE.md`
- [ ] GitHub (Jeff): the three jobs green; a throwaway bad commit turns `format` and `build` red
