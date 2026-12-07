# T-007: Run native unit tests for pure firmware logic, like AstrOs.ESP

<!-- File: .docs/tasks/T-007-native-tests.md. Branch: feature/T-007-native-tests. PR title: "T-007: Run native unit tests for pure firmware logic, like AstrOs.ESP".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

Jeff, 2026-12-07: "we should have native tests in this project where possible", as AstrOs.ESP has them. Project A's reconnect rules (T-008) and message choice (T-011) are the first real users; this task builds the target and proves it on `PanicSlot`, which is already pure.
- Design: `.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md` § T-007 (approved 2026-12-07).
- Project: `PLAN.md` § WiFi that recovers by itself (A).
- The model: AstrOs.ESP's `lib_native/` libs, `test/test_native/` googletest files and `native-purity` CI job (`../AstrOs.ESP/CLAUDE.md` § Adding a new extracted (PURE) lib). ESP runs them through PlatformIO's `[env:test]`; the Screen runs them through a host CMake project (the design's choice: no second build tool next to `./idf.sh`).

## Contract (pinned — do not change)

- **Firmware behavior:** none changes. `PanicSlot`'s code moves unchanged; only its include path changes.
- **`PanicSlot`'s interface** (CLAUDE.md § The Panic button): `enum class PanicAction { NONE, STOP, CLEAR }`; `bool Request(PanicAction)`, `void Cancel()`, `PanicAction Take()`.
- **`./idf.sh build`** stays the one firmware build path, with the same outputs (`build/main.bin`, `build/main.elf`, `build/flash_args`).
- **The three existing PR checks** keep their job `name:`s: `Build (ESP-IDF v5.2.2 container)`, `clang-format (changed files)`, `Build-script unit tests`.
- **The new check's name** is `Native unit tests`: Jeff's branch-protection rule matches it exactly.
- **The purity rule:** nothing under `lib_native/` includes a header matching `#include[[:space:]]*[<"](freertos/|esp_|driver/|nvs_|sdmmc_|lvgl|cJSON)`.

## Task

1. **Layout:**
   - `lib_native/README.md`: what PURE means (standard C++ only), the forbidden include prefixes, and how a lib serves both builds.
   - `lib_native/AstrOsPanicSlot/include/panic_slot.hpp`: moved from `main/utility/panic_slot.hpp` with `git mv`, unchanged.
   - `lib_native/AstrOsPanicSlot/CMakeLists.txt`: `idf_component_register(INCLUDE_DIRS include)`.
   - `main/main.cpp:15` includes `<panic_slot.hpp>`.
2. **Firmware build:**
   - The root `CMakeLists.txt` sets `EXTRA_COMPONENT_DIRS` to `${CMAKE_CURRENT_LIST_DIR}/lib_native` before `include($ENV{IDF_PATH}/tools/cmake/project.cmake)`, so each `lib_native/<Lib>` is a component.
   - `main` already requires every component (its `idf_component_register` names no `REQUIRES`), so `main/CMakeLists.txt` doesn't change.
3. **Native build:**
   - `test/CMakeLists.txt`: a plain CMake project (3.16 or later).
     - C++ standard 23 with GNU extensions, the firmware's `-std=gnu++2b` (`build/compile_commands.json`).
     - Warnings `-Wall -Wextra -Werror`.
     - googletest through `FetchContent`, pinned to a release tarball by URL and `URL_HASH SHA256=…`.
     - Every `lib_native/*/include` on the include path, every `lib_native/*/src/*.cpp` compiled.
     - One test executable from `test/test_native/*.cpp`, linked with `GTest::gtest_main` and `Threads::Threads`, registered with `gtest_discover_tests`.
   - `test/test_native/panic_slot_tests.cpp`: the tests below.
   - `scripts/native-tests.sh`: configures into `build-native/` (repo root), builds, runs `ctest --test-dir build-native --output-on-failure`, and exits non-zero on any failure. It works from any directory, like `idf.sh`. `build-native/` goes in `.gitignore`.
   - `scripts/check-native-purity.sh`: greps all of `lib_native/` with the Contract's pattern. It prints every hit and exits 1 on any hit, else prints `lib_native purity OK`.
     - Every lib under `lib_native/` is PURE by definition, so there's no list to keep (ESP keeps one).
4. **CI** (`.github/workflows/pr-validation.yml`): a job `native-tests` with `name: Native unit tests`, on `ubuntu-latest`, `timeout-minutes: 10`. Steps: checkout, `scripts/check-native-purity.sh`, `scripts/native-tests.sh`.
5. **Tests** (`test/test_native/panic_slot_tests.cpp`, suite `PanicSlot`):
   - `FirstTapAsksForWakeUp`: `EXPECT_TRUE(slot.Request(PanicAction::STOP))`.
   - `SecondTapDoesNotAskForWakeUp`: `Request(STOP)` returns true, then `Request(STOP)` and `Request(CLEAR)` return false.
   - `LastTapWins`: `Request(STOP)`, then `Request(CLEAR)`: `Take()` returns `CLEAR`.
   - `TakeEmptiesTheSlot`: after `Request(STOP)` and `Take()`, `Take()` returns `NONE` and `Request(STOP)` returns true.
   - `CancelEmptiesTheSlot`: after `Request(STOP)` and `Cancel()`, `Take()` returns `NONE` and `Request(CLEAR)` returns true.
   - `TwoThreadsNeverQueueTwoWakeUps`: a tapper thread and a consumer thread, 200,000 taps, as T-006's scratch check did.
     - The test keeps a count of queued wake-ups (incremented when `Request` returns true, decremented on each take). That count never exceeds 1.
     - A take never comes back `NONE` while a wake-up is counted.
     - After both threads finish and the last wake-up is taken, the slot is empty, and the last action taken equals the last action tapped.
6. **Docs:**
   - CLAUDE.md:
     - § Branching: four required checks, naming `Native unit tests`.
     - § Formatting and PR checks: the new job.
     - A short § Native unit tests: `scripts/native-tests.sh`, the purity rule and script, host g++ and cmake, and adding a PURE lib (a directory under `lib_native/` with `include/`, optional `src/`, a `CMakeLists.txt` calling `idf_component_register`, and tests under `test/test_native/`).
     - § Modules: the `utility/` row loses `PanicSlot`, and a `lib_native/` row is added.
     - § Skills (TDD): pure logic goes in `lib_native/` with native tests (Jeff, 2026-12-07).
     - § Things not in the repo: the tests line reads "native unit tests and the build scripts' unittests".
   - `README.md`: how to run the native tests, if it lists build commands.
   - `PLAN.md`: the Backlog's "A host test target for pure firmware logic" item is closed by this task.

## Acceptance criteria

- [x] `scripts/native-tests.sh` passes locally: 6 tests in suite `PanicSlot`, 0 failures. (Nine since the final review: plus suite `NativeBuild`.)
- [x] Each test seen failing first: with `Request` temporarily returning `true` always, `SecondTapDoesNotAskForWakeUp` and `TwoThreadsNeverQueueTwoWakeUps` fail. With `Take` temporarily not emptying the slot, `TakeEmptiesTheSlot` fails. Mutants reverted.
- [x] `scripts/check-native-purity.sh` prints `lib_native purity OK`. With a temporary `#include <esp_log.h>` in `panic_slot.hpp` it exits 1 and names the line; reverted.
- [x] `./idf.sh build` passes, and `git status --porcelain` is clean afterwards (no `sdkconfig` or `dependencies.lock` change).
- [x] The app binary is unchanged in behavior: `build/main.bin`'s size is within a few bytes of `develop`'s, or the difference is explained. (The same size; the loaded code is identical, see the Rulings.)
- [x] `scripts/native-tests.sh` works from `main/` as well as the repo root.
- [x] clang-format 18.1.8 is clean on every new and changed C/C++ file (`scripts/check-format.sh origin/develop HEAD`).
- [x] On the PR, `Native unit tests` runs green alongside the other three checks.
- [x] CLAUDE.md, README (if applicable) and `PLAN.md` updated as in Task step 6.
- [x] Post-merge (Jeff): the `Native unit tests` branch-protection rule exists on `main`, `develop` and `release/*`. (Added 2026-12-07 at Jeff's request, through the GraphQL API. Each rule now requires four checks, all from `github-actions`; a before-and-after read showed no other setting changed.)

## Out of scope

- Moving other logic into `lib_native/` (script JSON parsing needs cJSON; a later candidate). T-008 and T-011 add their own libs.
- A PlatformIO env or ESP-IDF's `linux` target (rejected in the design).
- Running the native tests inside the `./idf.sh` container.
- Code coverage reports.

## Verification

- `scripts/native-tests.sh` (root and `main/`), `scripts/check-native-purity.sh`, the mutant checks above.
- `./idf.sh build`, `git status --porcelain`, and `ls -l build/main.bin` against a `develop` build.
- `scripts/check-format.sh origin/develop HEAD`.
- `python3 -m unittest discover -s scripts -p 'test_*.py'` still passes.
- The PR's checks on GitHub: four green.

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [x] Branch `feature/T-007-native-tests` off `develop` at `4231e2a`
- [x] Tests and native build first (`test/test_native/panic_slot_tests.cpp`, `test/CMakeLists.txt`, `scripts/native-tests.sh`): the first run fails, `panic_slot.hpp: No such file or directory`
- [x] `PanicSlot` moved (`git mv`, unchanged) into `lib_native/AstrOsPanicSlot/`, with its component `CMakeLists.txt`; `main.cpp` includes `<panic_slot.hpp>`; the root `CMakeLists.txt` sets `EXTRA_COMPONENT_DIRS`: 6/6 pass
- [x] Mutants: each fails the tests named in the acceptance criteria, plus two more (see Results); the header is restored byte for byte
- [x] `scripts/check-native-purity.sh`, checked against two planted includes
- [x] CI job `native-tests` (`name: Native unit tests`)
- [x] `./idf.sh build`, `git status --porcelain`, app size; clang-format; the build-script unittests
- [x] Docs: `lib_native/README.md`, CLAUDE.md, README
- [x] Final review (fresh reviewer, Opus) and its fixes
- [x] QA: `.docs/qa/pr-validation.md` covers the native tests (new cases 11–17; case 4 now lists four checks). Each expected result was checked against real output. `.docs/qa/README.md` names the native tests
- [x] On GitHub: PR #5's four checks green on `f2e6f83`; merged as `313d281`
- [x] The `Native unit tests` branch-protection rule (`main`, `develop`, `release/*`), added at Jeff's request
- [x] Done (on `develop` after the merge, as for T-006): task file to `completed/`, `PLAN.md` checkbox, Backlog's "host test target" item closed, Status and Log

**Rulings:**
- cmake comes from `$CMAKE`, else `PATH`, else PlatformIO's `~/.platformio/packages/tool-cmake/bin/cmake` (ctest beside it). Jeff's host has g++ 13.3 but no cmake, and `check-format.sh` already falls back to PlatformIO's clang-format the same way. Cost if wrong: someone without either gets a clear `cmake not found` message.
- googletest is v1.17.0, from the release asset `googletest-1.17.0.tar.gz` (SHA-256 `65fab701…f10b27c`) rather than the tag archive, whose bytes GitHub doesn't promise to keep stable. Cost if wrong: a version bump.
- `PLAN.md` changes wait for the done commit on `develop` after the merge, as T-006's did, so the branch doesn't conflict with doc commits on `develop`. Cost if wrong: none.
- Task step 3's "CMake (3.16 or later)" was wrong: `DOWNLOAD_EXTRACT_TIMESTAMP` needs 3.24, and `ctest --test-dir` needs 3.20. Raised to 3.24 (final review, Important 2). Cost if wrong: none.
- Task step 6's `lib_native/` row in CLAUDE.md § Modules became a sentence under the table, because that table is headed "Modules (`main/`)". Cost if wrong: none.

**Results:**
- Native: `scripts/native-tests.sh`, 6/6 in suite `PanicSlot`, 0.06 s. The same result from `main/`.
- Mutants (each run, then the header restored; the rename stays byte for byte):
  - `Request` always returns true: `SecondTapDoesNotAskForWakeUp` and `TwoThreadsNeverQueueTwoWakeUps` fail.
  - `Take` doesn't empty (`load` instead of `exchange`): `TakeEmptiesTheSlot` and `TwoThreadsNeverQueueTwoWakeUps` fail.
  - `Cancel` does nothing: `CancelEmptiesTheSlot` fails.
  - The first tap sticks (`compare_exchange_strong`): `LastTapWins` fails.
- Purity: `lib_native purity OK`. A planted `#include <esp_log.h>` exits 1, naming `panic_slot.hpp:5`; so does `#include "freertos/FreeRTOS.h"`.
- `./idf.sh build` passes. ESP-IDF lists `AstrOsPanicSlot` as a component, and `build/main.bin` is 1,778,080 bytes, the same as the last `develop` build. `git status --porcelain` shows only this task's files (no `sdkconfig` or `dependencies.lock`).
- clang-format 18.1.8 clean. Build-script unittests: 43 OK.

**Final review** (fresh reviewer, Opus; verdict "with fixes"). It re-ran everything except `./idf.sh`:
- the scripts from `/tmp`, offline (`unshare -rn`), and across cmake 3.22, 4.5 and 3.30 on a stale `build-native/`;
- ThreadSanitizer on the stress test (clean), and 500 repeats (500 passes);
- a load-then-store `Request` race mutant, caught 10 of 10 on several cores.

It also confirmed firmware behavior is unchanged from `build/compile_commands.json`: `AstrOsPanicSlot` is a config-only component, and `main.cpp` gets its include path.
- Final: fixed (Important 1) the native build allowed exceptions and RTTI; the firmware compiles with `-fno-exceptions -fno-rtti`. A `try`/`catch` around `std::stoi` would have passed natively and aborted on the Screen.
  - The fix: `add_compile_options(-fno-exceptions -fno-rtti -funsigned-char)` in `test/CMakeLists.txt`, which googletest builds with too.
  - New suite `NativeBuild` (`ExceptionsAreOff`, `RttiIsOff`, `CharIsUnsigned`): RED, 3 of 9 failing, then GREEN, 9 of 9.
  - A probe with `try { std::stoi } catch` now fails to compile ("exception handling disabled").
- Final: Ruling: the reviewer's Minor 2 (signed `char` on the host) was re-graded to Important and fixed with Important 1. It has the same effect: the host approves code that behaves differently on the Screen. `xtensa-esp32s3-elf-g++` defines `__CHAR_UNSIGNED__` (checked in the container). The 4-byte `long`/`size_t`/pointer gap can't be emulated without multilib, so `lib_native/README.md` and CLAUDE.md say to use fixed-width types. Cost if wrong: none (one flag).
- Final: fixed (Important 2) the cmake minimum.
  - The fix: `cmake_minimum_required(VERSION 3.24)`.
  - RED: cmake 3.22.6 failed with the misleading `URL_HASH … must be ALGO=value`. GREEN: it fails with `CMake 3.24 or higher is required`. Suite 9 of 9.
  - The script's not-found message and CLAUDE.md say 3.24+.
- Final: minor (deferred): purity-guard gaps, worth Jeff's ruling, since the pattern is pinned in the Contract.
  - It misses `# include` (with a space), `sdkconfig.h`, `soc/`, `hal/`, `lwip/`, `mbedtls/`, and includes guarded by `ESP_PLATFORM`. The native compile catches most of these anyway.
  - A commented-out include, or one in a README example, is flagged.
  - A grep error (exit 2) falls through to "purity OK".
- Final: minor (deferred): test polish:
  - a per-test `TIMEOUT 60` in `gtest_discover_tests`;
  - a `PrintTo` for `PanicAction`, so failures read as names, not bytes;
  - on a single CPU, the stress test barely interleaves (informational: CI runners have several cores).
- Final: minor (deferred): `lib_native/README.md` should note that lib names are global ESP-IDF component names (`EXTRA_COMPONENT_DIRS` outranks IDF's own; keep the `AstrOs` prefix), and that `main` naming `REQUIRES` someday would have to list them.
- Final: minor (deferred): a moved checkout fails configure ("CMakeCache.txt directory is different"). The log is printed; a hint to `rm -rf build-native` would help.
- Final: Ruling, on the reviewer's declined-to-judge list, each standing for T-007:
  - `./idf.sh build`: run by the executor before the fixes, which touch only `test/`, scripts and docs (not part of the firmware build).
  - `PLAN.md` waits for the done commit.
  - The four GitHub checks: on the PR.
  - 32-bit type emulation: out of scope; documented instead.
  - `ubuntu-latest`: consistent with the other jobs.
  - QA plan: corrected after the PR opened (PR #5). `pr-validation.md` owns the PR checks, so it gains the native tests. No device walk is needed: see the next ruling.
  - `GTest::gtest_main` instead of the design's `test_main.cpp`: the task supersedes the design.
  - `Cancel` under threads: covered single-threaded.
  - Coverage, PlatformIO, the container: out of scope.

  Cost if wrong: each is recorded where its owner sees it.
- Ruling (after the PR opened): no on-device QA walk, although `panic-stop.md` says to run it after any change to `PanicSlot`. The move changed no byte the Screen runs.
  - The check: `develop` (`ecb65d8`) and this branch (`b45522b`) were built side by side in two worktrees.
  - The result: 14 of the 15 loaded ELF sections are identical. The 15th, `.flash.appdesc`, differs only in the version (`1.0.0-dev.92` vs `-dev.93`) and the build time.
  - Cost if wrong: none; the walk would exercise the same machine code.
- Found during that check: a fresh worktree's `./idf.sh build` reordered `sdkconfig` (the `ESP LCD TOUCH` menu moved below LVGL's). It is not caused by T-007, and it depends on the checkout path.
  - The cause: component manager 1.5.2 (`core.py`) writes the managed components by iterating a `set`. Their order follows the checkout's absolute path even with `PYTHONHASHSEED=0`.
  - The proof: with the trees swapped between the two worktree paths, `develop`'s tree reorders at one path and T-007's stays clean at the other.
  - The effect: Kconfig menu order only, with no value change, so the firmware is unaffected. The acceptance check (a clean `git status` after a build in the usual checkout) holds.
  - Where it went: the `PLAN.md` Backlog for Jeff's ruling, plus a correction to CLAUDE.md's `PYTHONHASHSEED` note (both on `develop`).
