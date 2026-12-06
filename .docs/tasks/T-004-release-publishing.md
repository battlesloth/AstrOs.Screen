# T-004: Publish RC and release builds to GitHub Releases

<!-- File: .docs/tasks/T-004-release-publishing.md. Branch: ci/T-004-release-publishing. PR title: "T-004: Publish RC and release builds to GitHub Releases". -->

## Context

- **Release pipeline (C), last task.** Design §6: `.docs/specs/20261205-1114-workflow-and-release-pipeline-design.md`.
- **Needs:**
  - T-001: `./idf.sh`, `./idf.sh exec`.
  - T-002: `read_base_version`, `VERSION_TAG_RE`, the resolver's two-tag rule.
  - T-003: `script-tests` runs the new tests in CI.
- **The model is AstrOs.ESP's `rc-build.yml` and `release-build.yml`,** using the same tag rules and the same three jobs (compute-tag → build → release). Three changes:
  - Tag computation moves into a tested script, so malformed input fails fast.
  - The build runs through `./idf.sh`.
  - Offsets come from `build/flash_args` instead of a hardcoded matrix, so project D's partition change needs no workflow edit.
- **Model files** (sibling checkout): `../AstrOs.ESP/.github/workflows/rc-build.yml` and `../AstrOs.ESP/.github/workflows/release-build.yml`.
- **Known ESP behavior, kept:** compute-tag pushes the tag before the build. A failed build leaves a tag with no release, and a re-run takes the next RC number.

## Contract (pinned — do not change)

- **Tag rules:**
  - **RC:** `v<base>-RC.<N+1>`, where N is the highest existing `v<base>-RC.*`, compared numerically (`RC.10` > `RC.9`). The first RC is `-RC.1`.
  - **Release** from branch `release/rel_<X.Y>`: `v<X.Y>.0` if no release tag `v<X.Y>.<n>` exists (RC tags don't count), else `v<X.Y>.<highest n + 1>`.
  - `base` is read with `read_base_version` and must match `^\d+\.\d+\.\d+$`. The branch must match `^release/rel_\d+\.\d+$`. Anything else is an error, never a tag.
- **`scripts/next_tag.py`** (stdlib, Python ≥ 3.8, imports from `version_gen`):
  - `next_rc_tag(base_version: str, tags: list[str]) -> str`
  - `next_release_tag(branch: str, tags: list[str]) -> str`
  - Both raise `ValueError` on malformed input.
  - **CLI:** `python3 scripts/next_tag.py rc` or `python3 scripts/next_tag.py release <branch>`. It reads `VERSION` and `git tag -l` and prints the tag. On `ValueError` it prints the message to stderr and exits 2.
- **Artifacts** (consumed later by project D; names must not change):
  - `astros-screen-<version>-wz8048c050-flash.bin`: merged image, flash at `0x0`.
  - `astros-screen-<version>-wz8048c050-app.bin`: the app only.
  - `astros-screen-<version>-wz8048c050.elf`: symbols.
- **`scripts/package.sh <version> <variant>`** runs inside the image (`./idf.sh exec scripts/package.sh …`) and writes into `artifacts/` (gitignored).
  - It exits non-zero, writing nothing, when `build/project_description.json`'s `project_version` ≠ `<version>`. The binary's embedded version must equal its filename's.
  - The merged image comes from `esptool.py --chip esp32s3 merge_bin -o <out> @flash_args`, run in `build/`.
- **Workflows:**
  - **`rc-build.yml`:** on push to `main` + `workflow_dispatch`. Concurrency group `rc-build`, `cancel-in-progress: false`. `permissions: contents: write`.
  - **`release-build.yml`:** on push to `release/rel_*` + `workflow_dispatch`. Group `release-build-${{ github.ref }}`, `cancel-in-progress: false`. `permissions: contents: write`.
  - **compute-tag:** checkout with `fetch-depth: 0`; `next_tag.py`; annotated tag as `github-actions[bot]`; push with `GITHUB_TOKEN`.
  - **build:** checkout with `fetch-depth: 0` and `git fetch --tags`; `IDF_CONTAINER_ENGINE=docker ./idf.sh build`; package; `upload-artifact`, retention 5 days.
  - **release:** download, then `gh release create <tag> artifacts/*`, adding `--prerelease` for RCs. Notes are ESP's one-liners: `Release candidate <v>.` and `Stable release <v>.`
  - No commits back, no PAT.

## Task

1. **Tests first:** `scripts/test_next_tag.py` (unittest):
   - `next_rc_tag("1.0.0", []) == "v1.0.0-RC.1"`
   - `next_rc_tag("1.0.0", ["v1.0.0-RC.9", "v1.0.0-RC.10"]) == "v1.0.0-RC.11"`
   - `next_rc_tag("1.0.0", ["v0.9.0-RC.4", "v1.0.0"]) == "v1.0.0-RC.1"`
   - `next_release_tag("release/rel_1.0", ["v1.0.0-RC.3"]) == "v1.0.0"`
   - `next_release_tag("release/rel_1.0", ["v1.0.0", "v1.0.1", "v1.0.0-RC.3"]) == "v1.0.2"`
   - `next_release_tag("release/rel_1.0", ["v1.0.9", "v1.0.10"]) == "v1.0.11"`
   - `next_release_tag("release/rel_1.1", ["v1.10.0", "v1.0.4"]) == "v1.1.0"`
   - `ValueError` for branches `release/rel_1.0.1`, `release/rel_x` and `main` (review focus 5)
   - `ValueError` for base versions `1.0`, `1.0.0-RC.1` and `""`
   - CLI against a temp repo: `next_tag.py rc` prints `v1.0.0-RC.1`; `next_tag.py release release/rel_x` exits 2.
2. **Implement `scripts/next_tag.py`** until those tests pass.
3. **`scripts/package.sh`** and `artifacts/` in `.gitignore`.
4. **`rc-build.yml`** and **`release-build.yml`.**
5. **Docs:**
   - `CLAUDE.md` § Release workflow: remove the "being built" status, describe the jobs, and add the failed-build behavior (delete an orphan tag by hand if wanted).
   - QA plan `.docs/qa/release-flashing.md`: flash a downloaded `-flash.bin` with `./idf.sh exec esptool.py --chip esp32s3 -p <port> write_flash 0x0 <file>`, check the `App version:` boot line, and confirm settings in NVS survive a flash of the app-only binary.

## Acceptance criteria

- [x] `python3 -m unittest discover -s scripts -p 'test_*.py'` passes on the host.
- [x] In this repo, `python3 scripts/next_tag.py rc` prints `v1.0.0-RC.1`.
- [x] **Local packaging:** after `./idf.sh build`, `./idf.sh exec scripts/package.sh "$(python3 scripts/version_gen.py)" wz8048c050` writes the three named files.
- [x] `./idf.sh exec esptool.py --chip esp32s3 image_info --version 2 artifacts/<…>-app.bin` reports the same version.
- [x] `./idf.sh exec scripts/package.sh 9.9.9 wz8048c050` exits non-zero, names both versions, and writes nothing (review focus 1).
- [x] **Bench (Jeff):** the locally packaged `-flash.bin`, written at `0x0` with `./idf.sh exec esptool.py … write_flash 0x0 …`, boots to the main screen with the `App version:` line matching the filename.
- [ ] **GitHub (Jeff, at the first `develop` → `main` merge, timing his call):**
  - A `v1.0.0-RC.1` pre-release appears with the three assets.
  - Its `-flash.bin` boots the Screen with `App version: 1.0.0-RC.1`.
- [ ] **When Jeff chooses:** cutting `release/rel_1.0` produces `v1.0.0`, whose binary says `1.0.0`, not the RC (review focus 1, end to end).
- [x] `CLAUDE.md` and `.docs/qa/release-flashing.md` updated.

## Out of scope

- The browser flasher and OTA (project D).
- AstrOs.Server fetching Screen releases.
- Release notes beyond the one-liners.
- CI caching.
- Deleting orphan tags automatically.

## Verification

- The unit tests, then local packaging and the mismatch check. The GitHub checks run at Jeff's first RC cut.

## Implementation checklist

- [x] Task file: this checklist
- [x] Tests first: `scripts/test_next_tag.py`, seen failing
- [x] `scripts/next_tag.py` until the tests pass
- [x] `scripts/package.sh` and `artifacts/` in `.gitignore`
- [x] `rc-build.yml` and `release-build.yml`
- [x] Acceptance: `next_tag.py rc` here, local packaging, `image_info` version, mismatch check
- [x] Docs: `CLAUDE.md` § Release workflow, `.docs/qa/release-flashing.md`
- [x] Bench (Jeff): the packaged `-flash.bin` boots with the matching `App version:`
- [ ] GitHub (Jeff): `v1.0.0-RC.1` at the first `develop` → `main` merge; later, `release/rel_1.0` → `v1.0.0`

## Results (2026-12-05)

All acceptance criteria except bench and GitHub pass, scripted and run from scratch on the final commit:

- 43 unittests pass.
- `next_tag.py rc` prints `v1.0.0-RC.1` here.
- `package.sh` writes the three files for `1.0.0-dev.43`, and `image_info --version 2` on the app shows the same version.
- The merged image holds the bootloader, partition table and app byte-for-byte at the `flash_args` offsets.
- `package.sh 9.9.9` exits non-zero, names both versions, and leaves `artifacts/` unchanged.
- actionlint passes on both workflows.

### Bench (2026-12-05)

- **Image:** `astros-screen-1.0.0-dev.59-wz8048c050-flash.bin`, packaged from `develop` after the GT911 fix merged; the `dev.50` files, built with the bad GT911, were deleted unflashed.
- **Settings kept:** `read_flash 0x9000 0x7000` (NVS and phy_init) first, after esptool reported the Screen's MAC. The backup was checked (not all `0xFF`; namespace `config` and keys `ssid`, `apikey` present) before anything was written.
- **Write:** `write_flash 0x0`, in the same download-mode session (`--before no_reset`), 1,839,120 bytes, hash verified.
- **Blank boot:** `App version:      1.0.0-dev.59`, matching the filename; `Service Config Not Loaded`; the UI came up; no `ESP_ERROR_CHECK` and no reboot.
- **Restore:** `write_flash 0x9000` of the backup, hash verified. Next boot: `Service Config Loaded`, WiFi connected (`sta ip`) about 1 s after the UI. The backup was then deleted.
- **Review focus 1, rehearsed end to end** in a throwaway clone: with `v1.0.0-RC.1` and `v1.0.0` on HEAD, the version resolves to `1.0.0`, the build packages as `1.0.0` (its app image says `1.0.0`), packaging as `1.0.0-RC.1` is refused, and the next release tag is `v1.0.1`.

Findings:
- **`-flash.bin` resets settings:** `merge_bin` fills the gap between the partition table and the app with `0xFF`, which covers NVS (`0x9000`–`0xF000`).
  - Writing the merged image at `0x0` wipes WiFi, the API key and the server settings; `scripts.json` on the SD card is unaffected.
  - Updates that should keep settings use `-app.bin` at `0x10000`. Documented in `CLAUDE.md` and the QA plan.
- **ESP's release-tag shell** (`git tag -l "v${MAJOR_MINOR}.*"`) would count `v1.10.x` for `rel_1.1`. `next_tag.py` compares parsed numbers (`test_other_minor_versions_ignored`).
- **Rulings:**
  - A manual `RC Build` run off `main` fails instead of tagging.
  - `package.sh` takes the app file names from `project_description.json`.
- **As pinned, `next_rc_tag` keeps issuing RCs after `v<VERSION>` is released** (if `VERSION` wasn't bumped after the cut): `test_other_versions_and_releases_ignored`. A guard would be a contract change; noted for Jeff.
- **Final review fixes (2026-12-05):**
  - `package.sh` now also reads `esp_app_desc_t.version` from the app binary. A reconfigure without a build had packaged `1.0.0-dev.46`'s `main.bin` as `-dev.47` (RED→GREEN in a throwaway clone).
  - The failed-build runbook: "Re-run failed jobs" keeps compute-tag's tag, which corrects Context's "a re-run takes the next RC number".
