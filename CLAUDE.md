# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this is

AstrOs.Screen is ESP-IDF firmware for a portable touch-screen remote for AstrOs, the astromech animation and operating system. It runs on an Elecrow WZ8048C050 (5", ESP32-S3) and shows pages of nine buttons, each triggering an animation script on [AstrOs.Server](https://github.com/battlesloth/AstrOs.Server) over WiFi, plus a panic stop. The buttons come from the Server's Remote Control page via a sync. Companion repos: AstrOs.Server (the web app and API this talks to) and AstrOs.ESP (the droid-side firmware; Screen never talks to it directly).

## Branching and merge workflow

- **`develop` is the integration branch.** Feature work branches off `develop` and merges back via pull request. Branch names carry the task ID: `feature/T-NNN-<slug>` (`ci/...` and `fix/...` prefixes keep working for their kinds of work). One task per branch. PR title: `T-NNN: <task title>`, with verification evidence in the body.
- **Doc-only carve-out:** changes limited to `CLAUDE.md`, `README.md`, `PLAN.md`, `.docs/`, or other prose files may be committed directly to `develop`. Anything build-affecting always rides a branch + PR.
- **`main` is reserved for release-candidate cuts.** Direct commits to `main` are forbidden: they bypass the RC build pipeline that fires on `push: branches: [main]` and would pollute the RC stream. Always integrate through PR.
- **`release/rel_X.Y` branches** are cut from `main` when a version is ready to ship. Bug fixes for a released line target the relevant `release/rel_*` branch; forward-port vs backport is decided case by case.
- **Branch protection (GitHub, same settings as AstrOs.ESP):** `main`, `develop` and `release/*` each need a PR with:
  - the four PR validation checks passing from GitHub Actions, on a branch up to date with its target;
  - one approval, which a later push cancels;
  - every review conversation resolved.

  Force pushes and branch deletion are blocked. Admins are exempt, which is how Jeff merges his own PRs and pushes doc-only commits straight to `develop`. Merged PR branches are deleted automatically; protected branches never are. Tags aren't covered, so the RC and release workflows push their tags unhindered.
- **The required checks are matched by job `name:`**: `Build (ESP-IDF v5.2.2 container)`, `clang-format (changed files)`, `Build-script unit tests`, `Native unit tests` (T-007). Renaming, adding or removing a job in `pr-validation.yml` means updating all four rules (Settings → Branches) in step. Otherwise PRs wait forever for a check that never reports.
- **When using Claude Code to commit on this repo:** always confirm `git branch --show-current` is not `main` before committing. If it is, stop and switch to `develop` (or a feature branch) first.
- The agent never pushes and never merges. Jeff pushes (VS Code) and merges.

### Release workflow

Design: `.docs/specs/20261205-1114-workflow-and-release-pipeline-design.md` (`PLAN.md` § Release pipeline, T-001–T-004). Same model as AstrOs.ESP's.

**Versioning:** `VERSION` (repo root, e.g. `1.0.0`) holds the version being worked toward. At configure time `scripts/version_gen.py` turns it into the firmware version:

- **HEAD carries version tags** (`vX.Y.Z` or `vX.Y.Z-RC.N`): the highest release tag, else the highest RC, without the `v`. A commit tagged both `v1.0.0-RC.3` and `v1.0.0` builds as `1.0.0`.
- **Otherwise:** `<VERSION>-dev.<N>`, with N = `git rev-list --count HEAD` (all commits, not since the last tag, so `develop`'s number keeps climbing even though RC tags sit on `main`).
- **git unusable** (not a repo, dubious ownership): `<VERSION>-dev.0`, with a CMake warning.
- **`VERSION` not `X.Y.Z`** (whitespace and a UTF-8 byte-order mark are ignored): `version_gen.py` exits 2 and configure fails, so a bad bump fails its PR's build (T-013).

The version shows in the boot log (`App version:      1.0.0-dev.N`), in `esp_app_desc_t.version` (what OTA will compare), and in `build/project_description.json` (`project_version`).

**Tagging and publishing:**

1. **RC builds:** every push to `main` triggers `.github/workflows/rc-build.yml`, which auto-tags `v<VERSION>-RC.<N+1>` and publishes a GitHub Pre-release. A manual run (`workflow_dispatch`) works from `main` only.
2. **Cutting a release:** create a `release/rel_X.Y` branch from `main` and push. `.github/workflows/release-build.yml` auto-tags `vX.Y.0` and publishes a full GitHub Release. Cut at an RC-tagged commit, the binary still says `X.Y.0` (the release tag wins).
3. **Patch releases:** push a bug-fix commit to `release/rel_X.Y`. The workflow auto-tags `vX.Y.<N+1>`.
4. **After cutting a release branch:** open a PR on `develop` that bumps the `VERSION` file to the next planned minor (e.g., `1.0.0` → `1.1.0`). This is a manual step, not automated.
5. **Release artifacts (pinned names; OTA will build download URLs from them), written by `scripts/package.sh`:** `astros-screen-<version>-<variant>-flash.bin` (merged, flash at `0x0`; it fills NVS with `0xFF`, so it **resets the Screen's settings**), `astros-screen-<version>-<variant>-app.bin` (app only, flash at `0x10000`; settings survive), `astros-screen-<version>-<variant>.elf` (symbols). `<variant>` is `wz8048c050`. Download URL: `https://github.com/battlesloth/AstrOs.Screen/releases/download/v<version>/<artifact>`.

**How the two workflows run.** Each has three jobs:

- **compute-tag:** `scripts/next_tag.py rc` or `release <branch>` picks the tag. It exits 2, never producing a wrong tag (T-013 added the last two):
  - for a malformed `VERSION` or branch;
  - for an RC once `v<VERSION>` is released (bump `VERSION` first, step 4);
  - for a release branch whose X.Y isn't `VERSION`'s.

  Otherwise the job pushes an annotated tag as `github-actions[bot]`, using `GITHUB_TOKEN`; there are no commits back and no PAT.
- **build:** `./idf.sh build` with docker, then `./idf.sh exec scripts/package.sh <version> wz8048c050`. `package.sh` refuses unless the binary embeds that exact version. It merges the image with `esptool.py merge_bin @flash_args`, so offsets follow the partition table.
- **release:** `gh release create` with the three files. RCs are marked pre-release.

Both workflows queue rather than cancel (`cancel-in-progress: false`), so two runs never compute the same number. GitHub keeps only one *pending* run per group, though: if three merges land while one runs, the middle one gets no RC.

**When a build fails after compute-tag:** the tag is already pushed.
- **Re-run failed jobs** (use this for a transient failure): GitHub keeps compute-tag's result, so build and release run again for the same tag.
- **Re-run all jobs**, or a new push, computes a fresh tag on the same commit. The first tag stays orphaned with no release; delete it by hand if you want (`git push origin :refs/tags/<tag>`, then `git tag -d <tag>`).
- **Never delete the tag and then use Re-run failed jobs:** the build would find no tag on HEAD, build `-dev.N`, and `package.sh` would refuse.

**Packaging locally** (e.g. to bench a build): `./idf.sh build && ./idf.sh exec scripts/package.sh "$(python3 scripts/version_gen.py)" wz8048c050` writes `artifacts/` (gitignored). Flashing a `-flash.bin`: `.docs/qa/release-flashing.md`.

**Merge method:** integrate `develop` → `main` with a merge commit, never squash or rebase. RC tags land on `main`'s merge commits, and `.git-blame-ignore-revs` names a commit SHA that has to survive.

## Build / flash

`./idf.sh` runs ESP-IDF's `idf.py` inside the pinned `docker.io/espressif/idf:v5.2.2` image (ESP-IDF **v5.2.2**, the version `sdkconfig` was generated with). It is the one build path: podman locally, docker in CI. Requirements: podman (rootless is fine) and, for flashing, membership in `dialout`.

```bash
./idf.sh build                          # → build/main.bin, build/main.elf, build/flash_args
./idf.sh -p /dev/ttyUSB0 flash monitor  # flash + serial monitor (Ctrl-] exits)
./idf.sh menuconfig                     # edit sdkconfig, then commit it
./idf.sh fullclean                      # wipe build/
./idf.sh exec esptool.py version        # any command in the same container; stdout is clean for $(…)
```

- It works from any directory and from a git worktree.
- **Serial port:** `-p` / `--port`, else `ESPPORT`, else `/dev/ttyUSB0`. Only flashing commands, `monitor` and an explicit `-p` need it, and they fail fast with a clear message when it's missing.
- **The Screen can't be reset over USB.** Its CH340 doesn't drive EN or IO0, so esptool reports "No serial data received" unless the board is already in download mode. Hold BOOT, tap RESET, release BOOT, then flash; tap RESET afterwards, since esptool's "Hard resetting via RTS pin" does nothing. With other boards plugged in, `/dev/ttyUSB0` may not be the Screen: `ls -l /dev/serial/by-id/` lists it as `usb-1a86_USB_Serial-…`. `monitor` needs a terminal (an agent can run it under `script -qfec`).
- **Engine:** `IDF_CONTAINER_ENGINE=docker` switches to docker (CI). Flashing is podman-only.
- **The first build needs network:** the component manager downloads LVGL and GT911 into `managed_components/` (gitignored) at the versions pinned in `dependencies.lock`. To change a component, edit `main/idf_component.yml`, build, and commit both files; don't hand-edit the lock. Then bench it (`.docs/qa/local-build.md` cases 3–4): a clean build doesn't prove the drivers work. The GT911 touch components are held below 1.2 for exactly that reason (see the comment in the manifest).
- **Version and configure:** a commit, a checkout or an edit to `VERSION` re-runs configure on the next build, so the version follows. A new tag alone doesn't: run `./idf.sh reconfigure` after tagging locally. CI always builds clean.
- **`idf.sh` sets `PYTHONHASHSEED=0`** in the container. ESP-IDF 5.2.2's component manager writes its component list from a Python set, so otherwise every configure can reorder components and rewrite `sdkconfig`'s menu order. The seed fixes that order for one checkout path only: the set's members carry absolute paths, so a clone or worktree somewhere else can move the `ESP LCD TOUCH` menu below LVGL's. That is a reorder only; no value changes. If `sdkconfig` shows up modified after a plain build in your usual checkout, something bypassed `idf.sh`. Anywhere else, `git checkout -- sdkconfig` and never commit the reorder (Jeff, 2026-12-07: live with it).
- A native ESP-IDF v5.2.2 (e.g. the VS Code extension) still builds the project, but it isn't what CI runs. Export `PYTHONHASHSEED=0` there too.

Configuration:
- `sdkconfig` is committed. Change settings with `menuconfig`, not by hand, and commit the resulting `sdkconfig`.
- Target `esp32s3`, 4 MB flash, PSRAM (octal) enabled.
- `astros_partitions.csv`: `nvs`, `phy_init`, one 2 MB `factory` app. There are no OTA slots yet; OTA (project D) will change the table.
- The CMake project name is `main`, so the outputs are `build/main.bin` and `build/main.elf`.
- Components come from `main/idf_component.yml` (LVGL 8.x, GT911 touch) into `managed_components/` (gitignored).

**Formatting and PR checks (T-003):**

- `.clang-format` (clang-format **18.1.8**) covers everything except `main/ui/`, `.squareline/` (SquareLine output) and `components/` (vendor drivers).
- **The hook:** activate it once per clone with `git config core.hooksPath .githooks`. It formats staged C/C++ files and re-stages them. A file that is only partly staged is left alone and named, so unstaged hunks never slip into the commit.
- **Checking by hand:** `scripts/check-format.sh origin/develop HEAD` checks what you changed. clang-format is `$CLANG_FORMAT`, else on `PATH`, else `~/.platformio/penv/bin/clang-format`; `pip install 'clang-format==18.1.8'` gets it.
- **`.github/workflows/pr-validation.yml`** runs on PRs to `develop`, `main` and `release/rel_*`, with four jobs. Branch protection requires each one by name (§ Branching and merge workflow).
  - `build`: `./idf.sh build` with docker.
  - `format`: `check-format.sh` from the PR's merge base.
  - `script-tests`: the `scripts/` unittests on Python 3.10.
  - `native-tests`: `check-native-purity.sh`, then `native-tests.sh` (§ Native unit tests).
- **`git blame`:** the one-time formatting baseline is listed in `.git-blame-ignore-revs`. GitHub skips it automatically; locally, run `git config blame.ignoreRevsFile .git-blame-ignore-revs`.

There is no linter beyond clang-format; rely on compiler warnings.

**Native unit tests (T-007):** pure logic lives in `lib_native/` and is unit-tested on the host with googletest, like AstrOs.ESP's (Jeff, 2026-12-07: "native tests in this project where possible").

- `scripts/native-tests.sh` builds `test/` (a plain CMake project) into `build-native/` (gitignored) and runs it with ctest. It works from any directory. The first run downloads googletest, pinned by URL and SHA-256 in `test/CMakeLists.txt`.
- **Toolchain:** the host's g++ and cmake 3.24 or later. cmake is `$CMAKE`, else on `PATH`, else `~/.platformio/packages/tool-cmake/bin/cmake`. The native build compiles like the firmware (`gnu++2b`, `-fno-exceptions -fno-rtti`, unsigned `char`) plus `-Wall -Wextra -Werror`; `test/test_native/native_build_tests.cpp` pins the flags. Host types are still 64-bit where the target's `long`, `size_t` and pointers are 4 bytes: use fixed-width types.
- **PURE** means standard C++ only. `scripts/check-native-purity.sh` fails on any include of `freertos/`, `esp_`, `driver/`, `nvs_`, `sdmmc_`, `lvgl`, `cJSON`, `sdkconfig`, `soc/`, `hal/`, `lwip/` or `mbedtls/` under `lib_native/` (`# include` too), and on a grep error. `scripts/test_check_native_purity.py` pins it.
- **Adding a PURE lib:** `lib_native/<Lib>/` with `include/`, optional `src/`, and a `CMakeLists.txt` calling `idf_component_register(...)` (the root `CMakeLists.txt` adds `lib_native/` to `EXTRA_COMPONENT_DIRS`). Its tests go in `test/test_native/<lib>_tests.cpp`. Details: `lib_native/README.md`.

## Architecture

### `main/main.cpp` is the wiring and the app logic

`app_main`:
1. Initializes the display (`WZ8048C050_Init()`) and the SquareLine UI (`ui_init()`).
2. Creates `xGuiSemaphore` (the LVGL lock), `wifiQueue` and `uiQueue`.
3. Calls `storageManager.Init()`.
4. Loads settings from NVS (WiFi credentials, API key, router mode, server IP) into the settings screen.
5. Loads `scripts.json` from the SD card into `script` (or `DefaultScript()`).
6. Calls `wifiController.Init(uiQueue, onWifiProven)` and starts four tasks (stack, priority). Then, if a network is saved, it hands it to the controller with its `wifiProven` value (`Connect(ssid, password, loadWifiProven())`); boot saves nothing.
   - `wifiControllerTask` (4096, 9) owns the WiFi state (§ Modules, `wifi_controller/`).
   - `wifiTask` (8192, 9) consumes `wifiQueue`: scan, and a Connect press (saves the credentials, then connects as unproven), sync, script command, the Panic button (stop or clear), panic-state check. A sync, script or Panic wake-up dequeued while WiFi isn't connected is refused with a modal, so nothing queued fires late after a rejoin.
   - `uiUpdateTask` (4096, 8) consumes `uiQueue`: WiFi status, scan results, modal messages, button names, received scripts, the Server's panic state (the Panic button's label and color).
   - `lvglTask` (4096, 10) runs `lv_timer_handler()` every 10 ms under `xGuiSemaphore`.
7. Starts the one-shot timers `uiInitTimer` (5 ms) and `clearLoadingScreenTimer` (3 s), which leave the loading screen, and the periodic `panicStateTimer` (5 s). While WiFi is connected (green), it queues a panic-state check, at most one at a time (`panicCheckPending`).

UI event handlers (`onScript1`…`onScript9`, `onPanicStop`, `onBack` / `onForward`, `onWifiScan`, `onWifiConnect`, `onSyncScripts`, …) are declared by SquareLine in `main/ui/ui_events.h` and implemented in `main.cpp`. They post to `wifiQueue`; results come back on `uiQueue`.

### Modules (`main/`)

| Dir | What it owns |
|---|---|
| `httpclient/` | `AstrOsHttpClient httpClient`: `SendSyncRequest`, `SendScriptCommand`, `SendPanicStop`, `SendPanicClear`, `CheckPanicState`; posts results to `uiQueue`. Each request posts one modal after it ends (T-011, § Rules), and a sync's body reaches `scripts.json` only on a complete 2xx that `AstrosScript::IsReadable` accepts (a body cut short of its `Content-Length` counts as no reply). A sync may be up to 32 KB, about 65 pages of exactly nine buttons (`SYNC_MAX_BODY`, T-015). Target host is the configured server IP in router mode, else `wifiController.Gateway()` (the Server as access point). |
| `wifi_controller/` | `WifiController wifiController` and its task, `wifiControllerTask`. ESP-IDF's WiFi and IP events, one FreeRTOS timer, `Scan()` and `Connect()` reach it in order through its own 16-item queue. It carries out what T-008's rules (`WifiReconnect`) decide: retry forever (1, 2, 4, 8, then 10 s), abandon an attempt after 30 s, guard its own disconnects (5 s) and scans (15 s), scan without dropping the connection. It posts `WIFI_CONNECTING` / `WIFI_CONNECTED` / `WIFI_DISCONNECTED` to `uiQueue` only on a state change, and `LinkState()` is the status anyone may read: only `Connected` (green) counts as connected, so amber (reconnecting) takes the not-connected path. Carry-out rules: `lib_native/AstrOsWifiReconnect/README.md`. |
| `storage/` | `AstrOsStorageManager storageManager`: NVS (`nvs_manager.c`: `svc_config_t` SSID/password, `wifiProven`, API key, host, use-gateway) and the SD card at `/sdcard` over SPI (`scripts.json`). `wifiProven` (T-010, `u8`) says whether the saved password has ever joined: saving the credentials writes `0`, their first got IP writes `1`, and a missing key counts as `1`. |
| `scripts/` | `AstrosScript script`: pages of nine `{name, command}` buttons parsed from the sync JSON; page navigation. |
| `messaging/` | Queue message types: `astros_ui_message_t`, `astros_wifi_message_t`. |
| `utility/` | `logError`, string helpers. |
| `ui/` | **Generated by SquareLine Studio.** Don't hand-edit (see below). |

`lib_native/` holds the PURE libraries that the native tests cover (`AstrOsPanicSlot`: `PanicSlot`, the Panic button's pending action; `AstrOsWifiReconnect`: `WifiReconnect`, the WiFi reconnect rules the controller task carries out; `AstrOsWifiCredentials`: the `CONNECT` message's payload, SSID and password each NUL-terminated; `AstrOsRequestMessages`: the modal for each HTTP request, from what happened, and whether a sync is saved; `AstrOsResponseBody`: `ResponseBody`, a response body collected up to a limit, and nothing past it). `components/WZ8048C050` is the 5" display + GT911 touch driver in use. `components/WZ8048C070` (7") exists but isn't built, because `main.cpp` includes the C050 driver directly. The root `CMakeLists.txt` force-includes `main/lvgl_macros.h` into every file (LVGL custom macros for ESP-IDF).

### Rules that keep it working

- **The LVGL lock:** every LVGL call outside `lvglTask` must hold `xGuiSemaphore`. LVGL is not thread-safe; an unlocked call from `uiUpdateTask` or a timer corrupts state intermittently.
- **Queue message ownership:** both queue message types carry a `malloc`'d `char *message`. The producer `malloc`s and sends (and frees if the send fails); the consumer `free()`s after handling. Keep that handoff explicit in any new producer or consumer.
- **The Panic button:** a tap stores its action (stop, or clear while panicked) in `PanicSlot` and posts one `PANIC_BUTTON` wake-up to the front of `wifiQueue`, only when the slot was empty; `wifiTask` takes the slot. Don't post a panic message per tap: front-sends run newest-first, so a leftover Clear could run after a later Panic. The last tap wins (T-006, Jeff 2026-12-06).
- **WiFi belongs to `wifiControllerTask`:** after `Init`, only the controller task calls `esp_wifi_*`. Everything else calls `wifiController.Scan()` or `Connect()`, which post to its queue and return at once, and reads `LinkState()`. Its event handler and timer callback only copy and post: nothing new runs on ESP-IDF's event task (2,304-byte stack) beyond a queue send.
- **One modal per request, decided after it ends:** `SendScriptCommand`, `SendSyncRequest` and `sendPanicPost` post `resultMessage(...)` once, after `esp_http_client_perform()` returns, reading `LinkState()` then, so a failure that came with a drop names WiFi. The HTTP event handlers only log and copy data: `HTTP_EVENT_DISCONNECTED` can fire twice for one request. A press, and the same request again when `wifiTask` dequeues it, is refused with `refusedMessage` while WiFi isn't `Connected` (`refuseUnlessConnected` in `main.cpp`).
- **Boot never re-saves the WiFi credentials:** `saveServiceConfig` writes `wifiProven` `0`, so a save on every power-on would turn every password back into an unproven one. Only a Connect press saves; boot hands the saved network straight to the controller.
- **Stack sizes** live in the `xTaskCreate` calls in `app_main`. `wifiTask`, `uiUpdateTask` and `wifiControllerTask` log their stack high-water mark; if it gets low, bump the stack rather than chasing the symptom.
- **What keeps the display fast** (T-014, `.docs/qa/display.md`):
  - LVGL's draw buffer stays in internal RAM. The panel refills from its framebuffer in PSRAM, so drawing into PSRAM as well starves the refill, and the image drifts sideways.
  - `CONFIG_LCD_AVOID_TEAR_EFFECT_WITH_SEM` stays off. It made every strip of a redraw wait for the panel's next vsync, which was most of a screen change's time.
  - Screen changes are instant. A slide redraws both screens for every frame, and at about 70 ms a frame it stutters.

### The AstrOs.Server contract

- **Sync:** `GET /api/remotecontrolsync` returns `{ "pages": [ [ {name, command} ×9 ], … ] }`. The Screen stores a complete, readable 2xx body of up to 32 KB as `scripts.json` on the SD card; any other answer leaves the file and the buttons as they were (T-011, T-015).
- **Trigger:** `GET /api/remotecontrol?id=<command>` runs the button's script or playlist. Commands are opaque ids from the sync: the Server runs `s…` as a script and `p…` as a playlist.
- **Panic stop:** `POST /api/panicStop`, no body (T-005). It needs an AstrOs.Server with T-031, which accepts `x-token` there. A Server from `b59cac87` (2026-04-08, when the route arrived) up to T-031 answers 401, and an older one 404. (The Server's release tags, `v0.1.0`–`v.0.3.0`, are from 2023 and predate both.) The Server latches panic: until `POST /api/panicClear`, it answers scripts with 200 and drops them. The modal names any failure's status (`panicFailureMessage`; QA: `.docs/qa/panic-stop.md`).
- **Panic clear:** `POST /api/panicClear`, no body (T-006), with the same Server requirement and failure modal as panic stop.
- **Panic state:** `GET /api/panicState`, unauthenticated, returns `{"inPanicStop": <bool>}`. The Screen checks it every 5 s while WiFi is up (2 s timeout), right after each panic or clear, and on WiFi connect. A failed check is logged, never shown. While the Server is panicked, the Panic button reads `clear panic` and scripts are refused on the Screen.
- **Auth:** every request sends the API key from the Server's Utility page in an `x-token` header.

**AstrOs.Server's API is the reference: when the Screen and the Server disagree, the Screen is out of date** (Jeff, 2026-12-05). Server side: `astros_api/src/api_server.ts` (`/remotecontrol`, `/panicStop`) and `astros_api/src/controllers/remote_config_controller.ts` (the sync). It isn't written down as a spec yet (`PLAN.md` Backlog). Changing the Screen's side is designed with AstrOs.Server's plan, not inside an implementation task.

### SquareLine Studio (as it works today)

The UI is designed in SquareLine Studio: open `.squareline/AstrOsScreen.spj` and export to `main/ui/`. Export overwrites `main/ui/`, so change screens in SquareLine and re-export rather than editing the generated C; event handler bodies live in `main.cpp`. A small change can be made by hand if it goes into both `main/ui/` and the matching field of the `.spj`, which is JSON, so the next export writes the same code (T-014's instant screen changes: the `CHANGE SCREEN/Fade_mode` and `Speed` fields). Project B (UI speed) may replace SquareLine. If it does, this section and the formatter exclusions change with it.

## Conventions worth knowing

- **Style:** 4-space indent, Allman braces, 120 columns, `char *p` pointer alignment, include order untouched (`SortIncludes: Never`). `.clang-format` is the authority; the hook and CI enforce it (§ Build / flash).
- **C++ exceptions and RTTI are disabled** (`sdkconfig`). No `try`/`catch`; prefer `strtol` + `errno` over `std::stoi`.
- **Blocking on `portMAX_DELAY`** is used throughout `main.cpp` (15 sites). For new code, prefer `pdMS_TO_TICKS(...)` timeouts with a log-on-failure path.
- **Logging:** `ESP_LOGI/W/E(TAG, ...)` with a per-file `TAG`; `main.cpp` uses `"AstrOs Screen"`. Default and maximum log level are INFO, so `ESP_LOGD` is compiled out. Never log secrets. The WiFi password is logged only as a length, but the API key is printed in full by three INFO lines in `astros_http_client.cpp` today (`PLAN.md` Backlog).

## Things that are *not* in the repo (yet)

- The only tests are the native unit tests (`scripts/native-tests.sh`, § Native unit tests) and the build scripts' unittests (`python3 -m unittest discover -s scripts -p 'test_*.py'`; host Python, no container). PR validation runs both.
- No Cursor / Copilot rules. No submodules.

## Workflow (MANDATORY)

**NEVER write implementation code without a committed task file.** Quick-tier fixes are the only exception. Rationale and templates: [`.docs/agentic-workflow.md`](./.docs/agentic-workflow.md). Task IDs are per-repo (independent of AstrOs.ESP's and AstrOs.Server's sequences).

> **Note on plan mode:** Claude Code's in-session plan mode writes ephemeral working drafts to `~/.claude/plans/<session>.md`. Those are scratch. The committed task file in `.docs/tasks/` is the source of truth.

### Session ritual

- **Open:** read `PLAN.md` (repo root) and state current status (active project, in-progress task, what's next) before touching code.
- **Close:** update the `PLAN.md` Status block; append a Log entry (dated header + short sub-bullets) for any completed task. Quick fixes stay out of the Log. A session that ends without this is not finished.
- `PLAN.md` is authoritative over agent memory: when they disagree, `PLAN.md` wins.

### Three tiers

- **Quick:** small, minimally invasive fixes during bench testing or feature review (logging tweaks, wording/copy changes, typo corrections, stack-size bumps driven by an observed high-water mark). No artifact; fix directly on the active branch. If it grows, stop and promote to a task.
- **Task:** anything else that passes the five sizing rules as one unit. One file: `.docs/tasks/T-NNN-<slug>.md` from [`.docs/templates/task.md`](./.docs/templates/task.md).
- **Project:** work that fails the sizing rules. Run a seam-discovery session (`superpowers:brainstorming`) to split it into task files + a `PLAN.md` section before implementing anything. Split at the natural seams (Server contract / data → task and queue wiring → UI → hardware QA) so each task compiles and ships on its own.

### Task rules

- The task file's Context / Contract / Task / Acceptance criteria / Out of scope / Verification sections are written and **committed before implementation code**. The Implementation checklist is added when work starts; check off + commit as work proceeds.
- **Sizing rules** (all must hold, else split): one session with headroom; zero unmade architectural decisions; independently verifiable; pinned interfaces; a diff small enough that it will actually be read.
- Treat the **Contract** section as immutable: the Server HTTP contract, NVS layouts on Screens already in the field, the partition table, release artifact names, the LVGL lock rule. If it seems wrong, stop and raise it; do not adapt it silently. If a needed contract doesn't exist, designing it is its own task.
- Respect **Out of scope**. Adjacent improvements go in a note or the `PLAN.md` Backlog, not the diff.
- Never make an architectural decision mid-task. If one surfaces, stop, state the options, and wait.
- A task is done only when its **Verification** section runs green; never claim completion without running it. Done also includes updating the owning feature's QA plan in `.docs/qa/`, moving the task file to `.docs/tasks/completed/`, and flipping the `PLAN.md` checkbox.
- If the diff is ballooning past what the task implies, stop and propose a split.

## QA Test Plans

For each feature, create a manual QA test plan in `.docs/qa/` with a descriptive filename (e.g., `server-connection.md`, `config-sync.md`). Each plan should include:

- **Preconditions:** required state/setup before testing
- **Step-by-step test cases:** numbered steps with specific user actions
- **Expected results:** what should happen after each step or group of steps
- **Edge cases / negative tests:** invalid inputs, error states, boundary conditions

QA plans are committed alongside the feature work they cover. Completing a task includes updating the owning feature's QA plan (or creating it if the feature is new): the feature plans are the living regression suite, and there is no per-task QA intermediate. See `.docs/qa/README.md`.

## Skills & Subagents

Use the following skills and subagents as part of the development workflow:

- **Brainstorming** (`superpowers:brainstorming`): Always brainstorm before building new features. It's also the vehicle for seam-discovery sessions that decompose project-tier work into tasks.
- **Write Plan** (`superpowers:writing-plans`): Use when authoring project-tier task sets. The output lands as task files in `.docs/tasks/` (template: `.docs/templates/task.md`) plus a `PLAN.md` section, not standalone plan documents.
- **Execute Plan** (`superpowers:executing-plans`): Use to execute written implementation plans with review checkpoints.
- **TDD** (`superpowers:test-driven-development`): Applies to code that can be tested off-device: the PURE libs in `lib_native/` (native tests, `test/test_native/`) and the build scripts under `scripts/`. When new logic *could* be pure (no ESP-IDF, FreeRTOS, LVGL or cJSON), write it in `lib_native/` with native tests first (Jeff, 2026-12-07). For code that touches FreeRTOS, drivers, LVGL, or hardware, use QA plans.
- **Feature Dev** (`feature-dev:feature-dev`): Use for guided feature development with codebase understanding and architecture focus.
- **Debugging** (`superpowers:systematic-debugging`): Use systematic debugging for any bug, test failure, or unexpected behavior before proposing fixes.
- **Verification** (`superpowers:verification-before-completion`): Always verify before claiming work is done or creating a PR. Run the checks and confirm output: evidence before assertions.
- **Code Review** (`superpowers:requesting-code-review`): Request a code review after completing significant features or before merging.
- **Parallel Agents** (`superpowers:dispatching-parallel-agents`): Use parallel agents for independent tasks that can be worked on without shared state or sequential dependencies.
