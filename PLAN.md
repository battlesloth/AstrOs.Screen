# AstrOs Screen — Plan

Workflow rules: `CLAUDE.md` (Workflow section). Rationale and templates: `.docs/agentic-workflow.md`. Task IDs here are independent of AstrOs.ESP's and AstrOs.Server's.

## Status

Active:  Release pipeline (C): T-001–T-004 implemented, reviewed (fresh reviewer, 0 critical) and merged into `develop` locally. Each stays open until Jeff's checks
Now:     Jeff's checks:
         - bench: flash + monitor, the `App version:` line, a packaged `-flash.bin` (T-001, T-002, T-004)
         - GitHub: push `develop`, PR validation green with `1.0.0-dev.N` (not `-dev.0`) in the build log (T-003); the first `develop` → `main` merge publishes `v1.0.0-RC.1` (T-004)
Next:    Jeff rules on the two release guards in Backlog (contract changes). Then the next project from A, B, D, E, F, in Jeff's order
Blocked: bootstrap for Jeff: push `develop`, then set the GitHub default branch to `develop` (design §2). Bench checks need the Screen on USB
Last:    2026-12-05: release pipeline (C) built end to end and merged locally; final-review fixes merged

## Release pipeline (C)

Spec: `.docs/specs/20261205-1114-workflow-and-release-pipeline-design.md` (approved by Jeff, 2026-12-05)

**Constraints on every task:**
- ESP-IDF **v5.2.2**, image `espressif/idf:v5.2.2`, with the tag pinned once (`IDF_IMAGE` in `idf.sh`). Local builds use podman, CI uses docker, and both go through the same `./idf.sh`.
- CI writes only tags (with `GITHUB_TOKEN`), never commits. Checkouts that resolve a version use `fetch-depth: 0` and `git fetch --tags`.
- No firmware behavior change. The only source change is T-003's formatting baseline.
- Artifact names are pinned: `astros-screen-<version>-wz8048c050-flash.bin` / `-app.bin` / `.elf`.
- Version strings: `1.0.0`, `1.0.0-RC.3`, `1.0.0-dev.N` (N = `git rev-list --count HEAD`). `VERSION` starts at `1.0.0`.
- Build scripts under `scripts/` are stdlib-only Python that runs on Python ≥ 3.8 (it executes inside the container).

**Review focus:** inputs that no happy-path check exercises, each pinned by a test in the task named:
1. A release branch cut at an RC-tagged commit (two tags on HEAD): the binary must say `X.Y.0`, not the RC (T-002 resolver test; T-004 package check).
2. `./idf.sh` run from a subdirectory such as `main/`: builds the repo, from the script's own location (T-001).
3. `flash` / `monitor` with the Screen unplugged or on another port: a clear message naming the port and `ESPPORT`, before any container starts (T-001).
4. CI's detached-HEAD checkout, and packed refs: the right version, with no reconfigure loop on every build (T-002).
5. A malformed release branch (`release/rel_1.0.1`, `release/rel_x`) or a `VERSION` saved with CRLF: fail fast with a clear error, never a garbage tag (T-002, T-004).

- [ ] **T-001**: Build the firmware locally in a pinned ESP-IDF container (`.docs/tasks/T-001-container-build.md`, branch `feature/T-001-container-build`): merged locally 2026-12-05; open until Jeff's bench (flash + monitor)
- [ ] **T-002**: Version builds from `VERSION` and git (`.docs/tasks/T-002-versioning.md`, branch `feature/T-002-versioning`): merged locally 2026-12-05; open until Jeff's bench (`App version:` boot line)
- [ ] **T-003**: Validate PRs and set the formatting baseline (`.docs/tasks/T-003-pr-validation.md`, branch `ci/T-003-pr-validation`): merged locally 2026-12-05; open until PR validation runs green on GitHub
- [ ] **T-004**: Publish RC and release builds to GitHub Releases (`.docs/tasks/T-004-release-publishing.md`, branch `ci/T-004-release-publishing`): merged locally 2026-12-05; open until the bench and the first RC on GitHub

## Planned projects (not yet decomposed; rolling wave)

Jeff's list (2026-12-05), not necessarily in this order. Each gets a seam-discovery session when it starts.

- **A: Intermittent server connection.** The Screen sometimes can't connect to the Server. Likely first task: write down the Screen↔Server HTTP contract (Backlog).
- **B: UI speed.** Speed up the UI, possibly abandoning SquareLine. If SquareLine goes, the `main/ui/` rules in `CLAUDE.md` and T-003's formatter exclusions change.
- **D: OTA updates over WiFi,** from AstrOs.Server or straight from GitHub Releases.
  - Consumes C's pinned artifact names (`-app.bin` is the OTA payload).
  - Needs a new partition table: two OTA slots plus `otadata` in 4 MB leaves at most about 1.9 MB per slot, against today's 2 MB factory slot. The app was 1.69 MB on 2026-12-05 (T-001), so it fits with little headroom. Check whether the board has more flash than `sdkconfig` assumes.
  - Screens flashed before D can only move to the new table over USB.
  - GitHub may mark a patch on an older release line as "Latest" (`gh release create`'s default). Don't rely on `/releases/latest` without checking the version.
- **E: Tech-debt and bug hunt** across the firmware.
- **F: Future features.**

## Standalone tasks

(none yet)

## Backlog (unscheduled candidates)

- **API key logged in full:** three INFO lines in `main/httpclient/astros_http_client.cpp` (38, 41, 65). Fits A or E.
- **Write down the Screen↔Server HTTP contract as a spec:** `GET /api/remotecontrolsync`, `GET /api/remotecontrol?id=…`, the `x-token` header. A design-and-pin task, coordinated with AstrOs.Server's `PLAN.md`; likely A's first task.
- **A host test target for pure firmware logic,** once B or E carves some out (script JSON parsing is a candidate).
- **A VS Code dev container** on the same `espressif/idf:v5.2.2` image (design: deferred, not rejected).
- **A browser flasher** (ESP Web Tools on GitHub Pages, as in AstrOs.ESP's CI design, Phase 4).
- **CMake project name `main`:** it names `build/main.bin` and the app descriptor's `project_name`. D may want a real name.
- **A WZ8048C070 (7") build:** `main.cpp` hardcodes the C050 driver. A second variant would be `wz8048c070` in the artifact names.
- **Show the firmware version on the settings screen** (needs a UI change; today it's only in the boot log).
- **`sdkconfig.old` is tracked** (as in AstrOs.ESP); it probably shouldn't be.
- **Release-pipeline guards that change a pinned contract (Jeff to decide; final review 2026-12-05):**
  - `next_tag.py rc` refuses when `v<VERSION>` is already released, i.e. `VERSION` wasn't bumped after a cut.
  - `next_tag.py release` checks that the branch's X.Y equals `VERSION`'s.
  - `version_gen.py` validates `VERSION` (`X.Y.Z`, read as `utf-8-sig`), so a bad bump fails in PR validation, not at the next RC.
- **Release-pipeline hardening (final review minors, 2026-12-05):**
  - Per-job `permissions` in the RC and release workflows (write only for compute-tag and release), plus `persist-credentials: false` on build.
  - `gh release create --verify-tag`.
  - PR validation fails on a `-dev.0` version and on a modified `sdkconfig` or `dependencies.lock` after the build.
  - The hook reads `git diff -z`; the hook and `check-format.sh` warn when clang-format isn't 18.x.
  - `idf.sh`'s port detection: skip `exec` arguments (`./idf.sh exec grep -rn flash main/` asks for the board), handle `-p/dev/…`, and stop saying "set ESPPORT" after an explicit `-p`.
  - The README offers docker locally; rootful docker leaves root-owned `build/` and `managed_components/`. Add a caveat or drop it.
  - Pin `IDF_IMAGE` by digest, so a re-pushed `v5.2.2` tag can't make a cached local image differ from CI's fresh pull.
  - T-001's task file still describes `GIT_CONFIG_COUNT` and the image entrypoint. Add an amendment note pointing at `7af11b6` and the entrypoint override.

## Completed projects

(none yet)

## Log

- 2026-12-05: Release pipeline (C) implemented and merged into `develop` locally. All four tasks stay open on Jeff's bench and GitHub checks
  - T-001: `./idf.sh` (ESP-IDF 5.2.2 under podman or docker). Fixed the component manager's random order rewriting `sdkconfig` (`PYTHONHASHSEED=0`) and the image banner polluting `exec`'s stdout
  - T-002: `VERSION` + `scripts/version_gen.py` → `PROJECT_VER`. `--deps` contract amended for packed refs
  - T-003: clang-format baseline (11 files, formatting-only), pre-commit hook, `check-format.sh`, PR validation. Fixed `idf.sh`'s git ownership override, which CI's rootful docker would have hit (`-dev.0` builds)
  - T-004: `next_tag.py`, `package.sh`, RC and release workflows. Review focus 1 rehearsed end to end locally
  - Final review: `package.sh` now checks the version inside the app binary; failed-build runbook corrected; contract-level guards and minors to Backlog
- 2026-12-05: Agentic workflow adopted, ported from AstrOs.ESP
  - `CLAUDE.md`, `.docs/agentic-workflow.md`, task template, `.docs/qa/README.md`, `PLAN.md`
  - Release pipeline (C) designed with Jeff (local builds via podman + `./idf.sh`; approved) and decomposed into T-001–T-004
  - Local `develop` branch created from `main`; Jeff pushes it
