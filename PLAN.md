# AstrOs Screen — Plan

Workflow rules: `CLAUDE.md` (Workflow section). Rationale and templates: `.docs/agentic-workflow.md`. Task IDs here are independent of AstrOs.ESP's and AstrOs.Server's.

## Status

Active:  Release pipeline (C): T-001–T-003 done; T-004 held on purpose (Next). Panic Stop and Clear Panic is complete (§ Completed projects)
Now:     Start project A with a seam-discovery session; its main suspect is confirmed on the bench (§ Planned projects, A). Jeff: rule on the slot-drain suggestion (Backlog, "A dropped panic has no modal"), and delete `ci/T-003-github-check` on GitHub (the local copy is gone)
Next:    Project A's WiFi fixes (seam discovery first; findings in § Planned projects), maybe B (UI speed). The first `develop` → `main` merge, which publishes `v1.0.0-RC.1` and closes T-004, waits until those land (Jeff, 2026-12-05). Jeff also rules on the release guards (Backlog)
Blocked: none (`develop` is pushed and protected like AstrOs.ESP's)
Last:    2026-12-06: T-006 done (PR #4): Clear Panic from the Screen, the button follows the Server's state (5 s poll), scripts refused while panicked, the last tap wins; bench cases 12–17 pass. That completes Panic Stop and Clear Panic. Earlier: T-005 done (PR #3)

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

- [x] **T-001**: Build the firmware locally in a pinned ESP-IDF container (`.docs/tasks/completed/T-001-container-build.md`, branch `feature/T-001-container-build`): done 2026-12-05. The bench found a GT911 boot loop, fixed on `fix/T-001-gt911-pin`
- [x] **T-002**: Version builds from `VERSION` and git (`.docs/tasks/completed/T-002-versioning.md`, branch `feature/T-002-versioning`): done 2026-12-05
- [x] **T-003**: Validate PRs and set the formatting baseline (`.docs/tasks/completed/T-003-pr-validation.md`, branch `ci/T-003-pr-validation`): done 2026-12-05. On GitHub (throwaway PR #2), PR validation ran green, then red on a bad commit
- [ ] **T-004**: Publish RC and release builds to GitHub Releases (`.docs/tasks/T-004-release-publishing.md`, branch `ci/T-004-release-publishing`): merged locally 2026-12-05; benched 2026-12-05; open until the first RC on GitHub, which waits for the WiFi fixes (Jeff, 2026-12-05; Panic Stop landed 2026-12-06)

## Planned projects (not yet decomposed; rolling wave)

Jeff's list (2026-12-05), not necessarily in this order. Each gets a seam-discovery session when it starts.

- **A: Intermittent server connection.** The Screen sometimes can't connect to the Server. Investigated 2026-12-05 by reading the code; the main suspect was confirmed on the bench 2026-12-06 (below); no code change yet. Bench setup today: the Screen points at the laptop's Server through socat (§ Completed projects, Panic Stop and Clear Panic).
  - **Main suspect: WiFi reconnect gives up for good.**
    - `wifi_controller.cpp:49-60` retries `esp_wifi_connect()` at most 5 times, back to back from the disconnect event. Then it shows red and never tries again; only Connect in settings or a reboot recovers.
    - `retryCount` resets only in `Connect()` (`:168`), not on `IP_EVENT_STA_GOT_IP`, so the 5 retries cover the whole power-on session, not each drop.
    - The bench never drops, which would explain why it doesn't reproduce there. In gateway mode the Pi is the access point and probably comes up well after the Screen, so powering both on together may use up the budget.
    - **Confirmed on the bench, 2026-12-06** (`1.0.0-dev.82`, phone hotspot, timestamped serial monitor):
      - **A drop:** the hotspot went off at 01:51:14 UTC (`Reason:200`). Retries 2–5 failed about 2.4 s apart (`Reason:201`). At 01:51:26, 12 s after the drop, came `Failed to connect to wifi network` and red.
      - **No retry afterwards:** the laptop saw the hotspot back by 01:51:52, and the Screen logged nothing more for over a minute. There was no scan and no connect attempt, and the polls had stopped too.
      - **So any outage longer than about 12 s is permanent** until someone presses Connect or reboots: a hotspot toggle, a router reboot, a walk out of range.
      - **Boot with the access point down:** the first attempt came 1.9 s after power-on and the give-up at 16.4 s. After that, nothing, even with the hotspot back on.
      - In gateway mode the Pi's access point must therefore be up within about 16 s of the Screen powering on. The Pi's time to bring up its access point hasn't been measured.
      - **Not shown on the bench:** that successful reconnects spend the budget too (the code says so: `retryCount` resets only in `Connect()`). That needs outages under 12 s, so the signal must be blocked rather than the hotspot toggled, and no shielding was at hand.
  - **Why WiFi trouble reads as API trouble:**
    - `isWifiConnected` stays true while reconnecting (amber); only the final give-up clears it (the `WIFI_DISCONNECTED` case in `uiUpdateTask`). Presses during a reconnect are sent and fail, and since T-006 the panic-state polls fail quietly too. Bench, 2026-12-06: polls ran and failed through the 12 s of retries.
    - Every failure (WiFi down, wrong IP, Server off, timeout) shows the same "Failed to send script command".
  - **Ruled out: Server latency.** nginx serves `/api/` on port 80, and `runScript` queues and answers 200 at once (AstrOs.Server `api_server.ts:1467`). The Screen's default timeout is 5 s.
  - **Ranked lower:**
    - The freed `host` pointer (fixed by T-005, 2026-12-06): undefined behavior, but an IPv4 host is at most 15 characters, so its text sits in the dead temporary's small-string buffer, which nothing overwrites before `esp_http_client_init` `strdup`s it.
    - `httpClient`'s strings are written by `uiUpdateTask` and the LVGL handlers and read by `wifiTask` without a lock. The window is tiny, and losing the race is more likely a crash than a failed request. Since T-006 the panic-state poll reads `apiKey` every 5 s, not only on a press: a key over 15 characters is heap-allocated, so `SetApiKey` from `lvglTask` can free what `set_header` is reading.
    - The default `WIFI_PS_MIN_MODEM` power save (unproven).
    - Router mode: fast scan joins the first matching access point, not the strongest, and never roams.
  - **Bench repro** (phone hotspot on 2.4 GHz, `./idf.sh -p <port> monitor --timestamps`). Joining the hotspot replaces the Screen's saved WiFi, so re-enter it afterwards.
    1. Hotspot off, reboot, wait for red, hotspot on. The bug keeps it red, after six `Reason:201` lines and `Failed to connect to wifi network`. Reproduced 2026-12-06.
    2. Connected: hotspot off until red (about 12 s), then on. It stays red. Reproduced 2026-12-06.
    3. Not run: connected, block the signal for under 12 s (a switched-off microwave, or a metal tin carried away) until amber, then restore it; repeat. Within a few rounds an amber should turn straight to red.
    - The laptop's `nmcli` scans list a network for about 30 s after it vanishes, so they time only its return.
  - **Likely tasks (seam discovery first):**
    - A reconnect policy. Jeff decides; recommended: retry indefinitely with backoff, reset on success, treat reconnecting as not connected.
    - Failure messages that name the failure (WiFi down / can't reach the server at X / server error N).
    - Maybe the `httpClient` lock, and a power-save A/B on the bench.
    - The HTTP contract spec (Backlog) still matters but isn't on this bug's path.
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

- **GT911 pin:** `esp_lcd_touch_gt911 ~1.1.3` and `esp_lcd_touch ~1.1.2` stay until `components/WZ8048C050` moves from the legacy I2C driver to `driver/i2c_master.h` (the boot log already warns). Fits B or E; needs a bench check.
- **StorageManager logs wrong things (E):** the SD card's capacity logs as 59 MB for a 30 GB card, and "No write access to /sdcard: errno 22" is logged although the write test that follows passes.
- **A sync over 2 KB is cut off (A or E):** `MAX_HTTP_OUTPUT_BUFFER` is 2048 in `astros_http_client.cpp`. A longer response is truncated and saved to the SD card, and the Screen still says "Sync Complete". It may account for some "sync doesn't work" reports.
- **API key logged in full:** three INFO lines in `main/httpclient/astros_http_client.cpp`, two in `SetApiKey` and one at the start of `SendSyncRequest`. Fits A or E.
- **A dropped panic has no modal** (T-005 review; T-006 added the log): if `xQueueSendToFront` times out after 500 ms, `onPanicStop` empties `PanicSlot` and logs `Panic button dropped`, with no modal. Rare (10 items queued behind a slow request; a panic-state check can now hold one place), but it's the safety control. Fits A or E.
  - T-006's reviewer suggests `wifiTask` drain the slot at the top of each loop (every 500 ms at most), so an undeliverable wake-up leaves its action for `wifiTask` instead of being cancelled. That changes the slot's protocol (CLAUDE.md's Panic button rule): Jeff to rule.
- **Every response's modal covers Panic Stop** (T-005 review): `Script sent` and the others fill the screen (800×480), so stopping right after a script press takes two taps. Project B, designed with the hold or cooldown (Jeff, 2026-12-06): the full-screen modal also catches a stray tap after Panic Stop turns into Clear Panic.
- **Double modals:** `httpSyncHandler` and `httpScriptHandler` post on `HTTP_EVENT_DISCONNECTED`, which can fire twice for one request, and the senders post again on a transport error. Fits A or E (the panic requests decide their modal once, in `sendPanicPost`).
- **A tap can send Clear on a button that still reads `panic stop`** (T-006 review): `CLICKED` reads `isPanicked` on release, so a poll that flips the state while the finger is down sends Clear. Most likely when two operators panic at once; the `Panic cleared` modal tells the operator. Project B, with the hold or cooldown: record the intent on `LV_EVENT_PRESSED`, or read a tap within about 300 ms of a flip as Stop.
- **`CheckPanicState` reads the body whatever the status** (T-006 review): a non-200 with no Content-Length would wait out the 2 s read timeout, delaying a panic queued behind it. No Server route answers that way today. Read only on 200. Fits E.
- **`sendNotConnectedMessage` over-reads** (seen on T-006's bench): it `memcpy`s 24 bytes from the 22-byte literal `"Not connected to wifi"`. `sendModalMessage` would fix it. Fits E.
- **`sendToUiQueue` takes `char *`,** so every string literal passed to it warns (`-Wwrite-strings`). `const char *` would clear them. Fits E.
- **For AstrOs.Server, not here** (T-005 review): `/panicStop` answers 200 after the serial link drops (only a skipped serial setup gives 503), so the Screen shows `Panic stop sent` though nothing reached the droid. Jeff to carry it to AstrOs.Server's backlog.
- **Write down the Screen↔Server HTTP contract as a spec:** `GET /api/remotecontrolsync`, `GET /api/remotecontrol?id=…`, the `x-token` header (the panic route had already drifted: § Panic Stop and Clear Panic). A design-and-pin task, coordinated with AstrOs.Server's `PLAN.md`; likely A's first task.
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
  - `idf.sh`'s port detection: skip `exec` arguments (`./idf.sh exec grep -rn flash main/` asks for the board), handle `-p/dev/…`, and stop saying "set ESPPORT" after an explicit `-p`. It also passes `-p` through, so `./idf.sh exec -p PORT cmd` fails (`exec: -p: invalid option`).
  - Killing `./idf.sh` with SIGKILL leaves its container running, still holding the serial port, because podman can't forward that signal. Ctrl-C is fine. A backgrounded `./idf.sh monitor` (no terminal) also ignored SIGINT and SIGTERM sent to `podman run` (2026-12-06); `podman stop` ended it. Likely cause, unverified: `exec "$@"` makes `idf.py` PID 1 in the container, which ignores signals it has no handler for. `podman run --init` is the candidate fix.
  - The README offers docker locally; rootful docker leaves root-owned `build/` and `managed_components/`. Add a caveat or drop it.
  - Pin `IDF_IMAGE` by digest, so a re-pushed `v5.2.2` tag can't make a cached local image differ from CI's fresh pull.
  - T-001's task file still describes `GIT_CONFIG_COUNT` and the image entrypoint. Add an amendment note pointing at `7af11b6` and the entrypoint override.

## Completed projects

### Panic Stop and Clear Panic (catch-up with AstrOs.Server): done 2026-12-06

Spec: `.docs/specs/20261205-1908-panic-stop-and-clear-design.md` (approved 2026-12-05). The Screen catches up with AstrOs.Server's panic routes (since `b59cac87`, 2026-04-08): Jeff's ruling, the Server is correct. Order: AstrOs.Server T-031 → T-005 → T-006. Each Screen bench needs a Server running T-031. On Jeff's bench that's the laptop's (`192.168.40.92`), and the Screen stays pointed at it until the Pi's Server (`.76`) gets a version with T-031. The Screen only uses port 80, so the laptop needs its port-80 bridge to the Server's 3000 (socat) running.

- [x] **AstrOs.Server T-031**: accept the API key (`x-token`) on `/panicStop` and `/panicClear` (in that repo: `.docs/tasks/T-031-panic-routes-accept-api-key.md`): merged into its `develop` (PR #151). No Server tag includes it yet
- [x] **T-005**: Send Panic Stop to the Server's `POST /api/panicStop` (`.docs/tasks/completed/T-005-panic-stop-route.md`). Also fixes the freed `host` pointer in every request, which may bear on project A. Done 2026-12-06: PR #3, merged as `9b8135a`
  - Contract and spec corrected 2026-12-06 on Jeff's ruling to match reality. The 404 cutoff is commit `b59cac87`, not "v0.2.0": no Server release tag contains it. The 503 has two causes, an incompatible database or serial setup skipped at startup; a serial device that fails after startup still gets 200 (merged with PR #3)
- [x] **T-006**: Clear panic from the Screen, like the web remote (`.docs/tasks/completed/T-006-clear-panic.md`). Done 2026-12-06: PR #4, merged as `7781de5`
  - From T-005's review: two front-sends run in reverse order, so a leftover Clear could run after a later Panic and end cleared. Jeff, 2026-12-06: the last tap wins (`PanicSlot` and a single wake-up; CLAUDE.md's Panic button rule)

## Log

- 2026-12-06: Project A's bench repro run: the main suspect is confirmed, no code change (§ Planned projects, A)
  - A drop longer than about 12 s is permanent: five retries back to back, then red, and no further attempt with the access point back. Booting with the access point down gives up at 16.4 s
  - Reconnecting (amber) still counts as connected: polls failed through the retries
  - Not shown: successful reconnects spending the budget (needs RF shielding); the code says so
- 2026-12-06: T-006 done (PR #4, merged as `7781de5`); Panic Stop and Clear Panic complete
  - While the Server is panicked, the Panic button reads `clear panic` (the web remote's blue) and sends `POST /api/panicClear`. The button follows `GET /api/panicState`: polled every 5 s while WiFi is up, and checked on connect and after each panic or clear. Scripts are refused while panicked
  - The last tap wins (Jeff's ruling): `PanicSlot` and one front-of-queue wake-up, so repeated taps send one request
  - Bench (`1.0.0-dev.82`, laptop Server with T-031): `.docs/qa/panic-stop.md` cases 12–17 pass. The web UI's changes showed on the Screen in 1.3–1.6 s; the reconnect picked up a clear in 0.22 s. Case 17's reboot step is recorded on Jeff's word, with no reboot in the serial log
  - The bench also found an SD boot loop: a card that fails to mount made ESP-IDF's cleanup assert (`mountSdCard` dropped `SDMMC_HOST_FLAG_DEINIT_ARG`). Quick-fixed on the branch on Jeff's call; `.docs/qa/local-build.md` case 15
  - Fresh review: no code defects; QA timings and case 17 fixed. PR review (Copilot): `isWifiConnected` made atomic, since the poll reads it outside the lock. Minors and the slot-drain suggestion to Backlog
- 2026-12-06: T-005 done (PR #3, merged as `9b8135a`)
  - Panic Stop sends `POST /api/panicStop` with `x-token`, goes to the front of `wifiQueue`, and decides its modal once. `panicFailureMessage` names 401, 404, 423, 500 and 503. The freed `host` pointer is fixed in all three requests
  - Contract amended on Jeff's ruling: cutoffs by commit (`b59cac87`), and the 503's two causes
  - Bench (`1.0.0-dev.67`, laptop Server with T-031): `.docs/qa/panic-stop.md` cases 1–5 pass. Case 2 needs a dead server IP so the queue builds; panic jumped every queued script in three rounds. Cases 6–11 not run
  - Fresh review: no code findings. QA plan fixed (cases 2, 7 and 10, the v0.2.0 label); minors and declined items to Backlog
  - The Screen now points at the laptop's Server until the Pi's gets T-031 (§ Panic Stop and Clear Panic)
- 2026-12-05: T-003 done on GitHub
  - Throwaway PR #2 into `develop`, not merged. An empty commit ran green: `1.0.0-dev.63`, so no `-dev.0` under CI's rootful docker. One bad line in `main/main.cpp` turned `format` and `build` red; `script-tests` stayed green
  - QA plan `pr-validation.md` cases 4–6: the throwaway-PR method, with no force push
- 2026-12-05: Project A investigated by reading the code, no code change (§ Planned projects, A)
  - Main suspect: WiFi's reconnect budget (5 retries per session, back to back, never refilled) runs out, and nothing retries after. Bench repro written down, not yet run
  - Jeff: T-003 next; T-004's first RC waits for Panic Stop and the WiFi fixes, maybe B
- 2026-12-05: T-001 and T-002 benched on the Screen; both done
  - First flash boot-looped: T-001's lock had resolved GT911 to 1.2.2, whose config sets `scl_speed_hz`, which the legacy I2C driver rejects. Pinned `esp_lcd_touch_gt911 ~1.1.3` and `esp_lcd_touch ~1.1.2` (`fix/T-001-gt911-pin`)
  - Fixed build: one clean boot, ESP-IDF v5.2.2, `App version: 1.0.0-dev.52`, WiFi, touch, Sync 200, `monitor` and Ctrl-]
  - Found: Panic Stop 404. The firmware predates AstrOs.Server v0.2.0's `POST /panicStop`; Jeff: the Server is correct, the Screen is out of date. Designed and split into AstrOs.Server T-031 and T-005/T-006 (§ Panic Stop and Clear Panic)
  - GitHub: branch protection on `main`, `develop` and `release/*` (same settings as AstrOs.ESP), and merged branches auto-delete
  - Merged locally into `develop`: `fix/T-001-gt911-pin`, then `docs/panic-stop-and-clear`. AstrOs.Server's T-031 task file fast-forwarded onto its local `develop`
  - T-004 bench: `1.0.0-dev.59` `-flash.bin` at `0x0` boots blank with the matching `App version:`; NVS backed up first and restored after (`Service Config Loaded`, WiFi up). Backup-and-restore steps added to `.docs/qa/release-flashing.md` case 3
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
