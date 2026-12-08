# QA: PR validation, formatting and native tests

Covers `.github/workflows/pr-validation.yml`, `scripts/check-format.sh` and `.githooks/pre-commit` (T-003), and the native unit tests (T-007): `scripts/native-tests.sh`, `scripts/check-native-purity.sh` and `test/CMakeLists.txt`. Run it after any change to those, `.clang-format`, the pinned clang-format version or the pinned googletest.

## Preconditions

- clang-format 18.1.8: `~/.platformio/penv/bin/clang-format --version`, or `pip install 'clang-format==18.1.8'`.
- The hook active in your clone: `git config core.hooksPath .githooks`.
- For cases 4–6, 13 and 14: push access to GitHub and a PR targeting `develop`. A throwaway branch works, closed without merging at the end, so nothing needs a force push.
- For cases 11–17: the host's g++ and cmake 3.24 or later (`$CMAKE`, else on `PATH`, else `~/.platformio/packages/tool-cmake/bin/cmake`), and network for the first run, which downloads googletest.

## Test cases

### 1. The whole tree is formatted
1. `scripts/check-format.sh 4b825dc642cb6eb9a060e54bf8d69288fbee4904 HEAD`

**Expected:** every listed file is `ok`, exit status 0. (The empty-tree SHA makes every C/C++ file count as changed.)

### 2. The hook formats a staged file
1. Add `int f(int a,int b){return a+b;}` to the end of a `main/` file, stage it, commit.

**Expected:** the commit succeeds, the hook prints `pre-commit: clang-format reformatted 1 file(s):` naming the file, and the committed line reads `int f(int a, int b)` with braces on their own lines. `git status` is clean. Drop the commit afterwards (`git reset --hard HEAD~1`).

### 3. The hook leaves SquareLine output alone
1. Make the same edit in `main/ui/ui.c`, stage it, commit.

**Expected:** no hook message; the line is committed exactly as typed. Drop the commit afterwards.

### 4. PR checks pass
1. Push a branch and open a PR to `develop`. For a throwaway, one empty commit is enough (`git commit --allow-empty`).

**Expected:** `Build (ESP-IDF v5.2.2 container)`, `clang-format (changed files)`, `Build-script unit tests` and `Native unit tests` are green. The native job's log ends with `100% tests passed, 0 tests failed`, out of the count in case 11. The build log has `-- App "main" version: 1.0.0-dev.N` (not `-dev.0`: that would mean git failed inside the container). N is one more than the branch tip's `git rev-list --count`, because GitHub builds the PR's merge commit.

### 5. A misformatted file fails `format`
1. On the PR branch, commit a misformatted line in a `main/` file with `git commit --no-verify` (with the hook active, a plain commit would fix the line), and push.

**Expected:** `clang-format (changed files)` goes red and its log names the file with `FAIL`. Drop the commit and force-push; it goes green.

### 6. A compile error fails `build`
1. Commit a line that doesn't compile (e.g. `int x = ;`) in a `main/` file and push. One line covers cases 5 and 6 at once: `int  x =;` (a double space, and no initializer).

**Expected:** `Build` goes red with the compiler error (`expected primary-expression before ';' token` for the line above), and `Build-script unit tests` stays green. Drop the commit and force-push, or close a throwaway PR without merging and delete its branch.

## Edge cases / negative tests

### 7. Partly staged file
1. Make two separate misformatted edits to one `main/` file. Stage only the first (`git add -p`, or VS Code's "Stage Selected Ranges"). Commit.

**Expected:** the hook prints `pre-commit: not formatted (unstaged changes too; …)` naming the file. The commit contains only the first edit, unformatted, and the second edit is still unstaged in the working tree.

### 8. No clang-format installed
1. `PATH=/usr/bin:/bin CLANG_FORMAT= HOME=/nonexistent git commit …` with a staged C/C++ file.

**Expected:** the hook prints `pre-commit: clang-format not found. Skipping format check.` and the commit goes through. `scripts/check-format.sh` in the same environment exits 2 with an install hint.

### 9. Only non-C/C++ or excluded files changed
1. `scripts/check-format.sh HEAD~1 HEAD` on a commit that only touches `.md` files or `main/ui/`.

**Expected:** `No C/C++ files to check.`, exit status 0.

### 10. Bad ref
1. `scripts/check-format.sh no-such-ref HEAD`

**Expected:** `check-format: not a commit or tree: no-such-ref` on stderr, exit status 2.

## Native unit tests (T-007)

### 11. The native tests pass, from any directory
1. `scripts/native-tests.sh` from the repo root.
2. `cd main && ../scripts/native-tests.sh`

**Expected:** each run ends with `100% tests passed, 0 tests failed out of 65`, exit status 0. The count is 65 as of T-010 (suites `PanicSlot`, `NativeBuild`, `WifiReconnect` and `WifiCredentials`), and each new test adds one; cases 4 and 13 refer to it here. Configure output stays hidden unless configure fails. The build goes to `build-native/` (gitignored).

### 12. The purity guard passes
1. `scripts/check-native-purity.sh`

**Expected:** `lib_native purity OK`, exit status 0.

### 13. A failing test fails `Native unit tests`
1. On the PR branch, in `test/test_native/panic_slot_tests.cpp`'s `FirstTapAsksForWakeUp`, change `EXPECT_TRUE` to `EXPECT_FALSE`. Commit and push.

**Expected:**
- `Native unit tests` goes red. Its log shows `PanicSlot.FirstTapAsksForWakeUp ...***Failed`, `1 tests failed out of` the count in case 11, and `The following tests FAILED:`.
- The other three checks stay green.
- Locally, `scripts/native-tests.sh` prints the same and exits 8.

Drop the commit and force-push; it goes green.

### 14. An ESP-IDF include fails `Native unit tests`
1. On the PR branch, add `#include <esp_log.h>` below `#include <atomic>` in `lib_native/AstrOsPanicSlot/include/panic_slot.hpp`. Commit and push.

**Expected:**
- `Native unit tests` goes red at its `Check lib_native purity` step, which prints:
  - `…/lib_native/AstrOsPanicSlot/include/panic_slot.hpp:5:#include <esp_log.h>`
  - then `check-native-purity: lib_native/ must stay PURE (standard C++ only); move ESP-IDF code out (lines above)`

  The test step is skipped.
- `Build` stays green: the firmware has the header (`main.cpp` already includes it). That's exactly why the guard exists.
- Locally, `scripts/check-native-purity.sh` prints the same and exits 1.

Drop the commit and force-push, or close a throwaway PR without merging and delete its branch.

### 15. A `try`/`catch` fails the native build, as it fails the firmware's
1. Create `test/test_native/zz_probe_tests.cpp` containing:
   ```cpp
   #include <string>
   int parse(const char *s) { try { return std::stoi(s); } catch (...) { return -1; } }
   ```
2. `scripts/native-tests.sh`, then delete the file.

**Expected:** the build stops at `zz_probe_tests.cpp:2:64: error: exception handling disabled, use ‘-fexceptions’ to enable`, exit status 2. (Before T-007's final review, this compiled on the host.)

### 16. No cmake, or one older than 3.24
1. On a host with no cmake in `/usr/bin`: `PATH=/usr/bin:/bin HOME=/nonexistent bash scripts/native-tests.sh`
2. With an old cmake (`python3 -m venv /tmp/c322 && /tmp/c322/bin/pip install 'cmake==3.22.6'`): `CMAKE=/tmp/c322/bin/cmake scripts/native-tests.sh`

**Expected:**
1. `native-tests: cmake 3.24+ not found; pip install cmake (or apt on Ubuntu 24.04+), or set CMAKE`, exit status 2.
2. The configure log is printed, with `CMake 3.24 or higher is required.  You are running version 3.22.6`, exit status 1.

A following run with a good cmake passes in the same `build-native/`.

### 17. Offline
1. With `build-native/` from an earlier run, go offline (or run `unshare -rn scripts/native-tests.sh`).
2. Still offline: `rm -rf build-native`, then run it again.

**Expected:**
1. It passes as in case 11; googletest is cached in `build-native/_deps`.
2. It exits 1 and prints the configure log, which includes `error: downloading 'https://github.com/google/googletest/releases/download/v1.17.0/googletest-1.17.0.tar.gz' failed`.

Back online, it passes.
