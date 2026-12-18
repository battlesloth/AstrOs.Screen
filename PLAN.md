# AstrOs Screen — Plan

Workflow rules: `CLAUDE.md` (Workflow section). Rationale and templates: `.docs/agentic-workflow.md`. Task IDs here are independent of AstrOs.ESP's and AstrOs.Server's.

## Status

Active:  none. T-015 (a sync over 2 KB) done 2026-12-18 on `fix/T-015-large-sync`, waiting for its PR. `v1.0.0` was published 2026-12-10 (RC.1, then the release)
Now:     Jeff pushes `fix/T-015-large-sync` and merges its PR into `release/rel_1.0`, which publishes `v1.0.1`
Next:    Carry T-015 to `develop` (a PR from `release/rel_1.0`), then the PR that bumps `VERSION` to `1.1.0`, and close T-004. Then T-012, and maybe B (UI speed)
Blocked: none (`develop` is pushed and protected like AstrOs.ESP's)
Last:    2026-12-18: T-015 done: a sync loads whole up to 32 KB, and one the Screen can't read never replaces the buttons. 2026-12-10: T-013 done (PR #11, merged as `db63e86`): the release pipeline refuses an RC after its release, a release from a mistyped branch, and a malformed `VERSION`. 2026-12-09: T-014 done (PR #10, merged as `05c25cf`). A full-screen redraw went from 234 to 69 ms and a press highlight from 17 to 2 ms; screen changes are instant. Before it, 2026-12-08: T-011 done (PR #9), completing A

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

- **B: UI speed.** Speed up the UI, possibly abandoning SquareLine. If SquareLine goes, the `main/ui/` rules in `CLAUDE.md` and T-003's formatter exclusions change.
- **D: OTA updates over WiFi,** from AstrOs.Server or straight from GitHub Releases.
  - Consumes C's pinned artifact names (`-app.bin` is the OTA payload).
  - Needs a new partition table: two OTA slots plus `otadata` in 4 MB leaves at most about 1.9 MB per slot, against today's 2 MB factory slot. The app was 1.69 MB on 2026-12-05 (T-001), so it fits with little headroom. Check whether the board has more flash than `sdkconfig` assumes.
  - Screens flashed before D can only move to the new table over USB.
  - GitHub may mark a patch on an older release line as "Latest" (`gh release create`'s default). Don't rely on `/releases/latest` without checking the version.
- **E: Tech-debt and bug hunt** across the firmware.
- **F: Future features.**

## Standalone tasks

Decided by Jeff, 2026-12-07; task files still to write.

- [ ] **T-012**: A Panic Stop the WiFi queue can't take is sent anyway, never dropped. After T-009 (they touch different code, so the order can change).
  - Today, if `xQueueSendToFront` times out after 500 ms (10 items queued behind a slow request), `onPanicStop` empties `PanicSlot` and logs `Panic button dropped`, with no modal: the operator thinks the droid stopped.
  - Jeff's ruling (T-006 reviewer's suggestion): `wifiTask` takes the slot at the top of each loop (at least every 500 ms), and a wake-up that can't be queued leaves its action in the slot instead of cancelling it. It goes out as soon as the current request finishes, ahead of the queued scripts; the last tap still wins.
  - It changes CLAUDE.md's Panic button rule.
- [x] **T-013**: Release-pipeline guards. Before the first `develop` → `main` merge. Task file: `.docs/tasks/completed/T-013-release-guards.md`. Jeff chose all three:
  - `next_tag.py rc` refuses when `v<VERSION>` is already released, i.e. `VERSION` wasn't bumped after a cut.
  - `next_tag.py release` checks that the branch's X.Y equals `VERSION`'s, so a typo in the branch name can't publish a release.
  - `version_gen.py` validates `VERSION` (`X.Y.Z`, read as `utf-8-sig`), so a bad bump fails in PR validation, not at the next RC.
- [x] **T-014**: A faster screen (Jeff, 2026-12-09, after a bench investigation): no vsync wait per strip, `-O2`, one LVGL draw buffer in internal RAM, instant screen switches. Task file: `.docs/tasks/completed/T-014-faster-screen.md`. It takes B's quick wins. The tearing that remains (two framebuffers would fix it) stays with B.
- [x] **T-015**: Load a sync of any realistic size, and never save one the Screen can't read. Task file: `.docs/tasks/completed/T-015-large-sync.md`. From the Backlog, after it broke Jeff's sync on `v1.0.0` (2026-12-18).

## Backlog (unscheduled candidates)

- **GT911 pin:** `esp_lcd_touch_gt911 ~1.1.3` and `esp_lcd_touch ~1.1.2` stay until `components/WZ8048C050` moves from the legacy I2C driver to `driver/i2c_master.h` (the boot log already warns). Fits B or E; needs a bench check.
- **StorageManager logs wrong things (E):** the SD card's capacity logs as 59 MB for a 30 GB card, and "No write access to /sdcard: errno 22" is logged although the write test that follows passes.
- **`httpClient`'s strings race (E; left out of A by design):** `apiKey` and `host` are written by the LVGL handlers and read by `wifiTask` without a lock (the gateway left the race in T-011: an atomic in `WifiController`). The panic-state poll reads `apiKey` every 5 s; a key over 15 characters is heap-allocated, so `SetApiKey` from `lvglTask` can free what `set_header` is reading.
- **WiFi power save (left out of A by design):** the default `WIFI_PS_MIN_MODEM` is an unproven suspect for dropped requests. A/B it on the bench if failures persist after A.
- **Router mode joins the first matching access point** (fast scan), not the strongest, and never roams (left out of A by design).
- **A disconnect during a join attempt costs 5 s** (T-009's bench): ESP-IDF posts no `STA_DISCONNECTED` when `esp_wifi_disconnect()` cancels an attempt before association (nor on an idle station), so a scan pressed during an attempt waits out the 5 s guard, and the spinner runs about 7.5 s instead of 2.5 s. That's about one amber scan in five, and nearly every scan pressed right after another. While joined, the disconnect posts `reason 8` at once. The fix belongs in T-008's rules, a Contract change: for example, treat a successful disconnect call during `Connecting` as done unless the station has associated. Native tests first.
- **The controller's carry-out bookkeeping as a PURE lib** (a T-009 ruling): the scan guard (`scanInFlight`, a late scan done), the config applied once per Connect command, and the chaining of actions are checked only by the bench and the review. A port interface (calls out, results in) would let native tests pin them.
- **A Connect press can save a stale `wifiProven` 1** (T-010 review): `wifiTask` saves B's credentials with `0` on its own task while the controller task may be writing `1` for an earlier unproven network A's first join. If A's got IP lands during that save, NVS ends up with B and `1`: a wrong B is then treated as proven after a reboot (amber until fixed, the stale-1 case § Compatibility accepts). Needs two Connect presses for different networks seconds apart, and a window of about one NVS save. The fix is to run the save on the controller task, in queue order, which changes T-010's pinned `Init`/`Connect`.
- **A Connect press with no network picked shows nothing** (a T-010 ruling): it's logged and ignored, with no modal, as before T-009. A modal needs wording in T-011's style.
- **Non-ASCII WiFi credentials don't survive a reboot** (pre-existing, seen in T-010's review): `nvsLoadServiceConfig`'s `cleanString` drops every non-printable byte, UTF-8 included, so a network whose name or password has one joins from a Connect press but not after a reboot. Separately, `nvsLoadServiceConfig` writes `"error"` into `ssid` when the *password* read fails (`nvs_manager.c`). Fits E.
- **A late scan done can complete the next scan** (Copilot on T-009's PR #7, declined there): nothing correlates a `SCAN_DONE` with its scan. If a scan's done goes missing for 15 s and the guard's `esp_wifi_scan_stop()` doesn't produce one before a new scan starts, the old done completes the new scan: one stale or empty list, then the new scan's own done is dropped. ESP-IDF gives no id for a non-blocking scan. A drain flag (drop the next done after a guard stop) needs a time bound, or a done that never comes would starve every later scan. The race needs a probe build to produce. Fits E, or with the carry-out lib above.
- **API key logged in full:** three INFO lines in `main/httpclient/astros_http_client.cpp`, two in `SetApiKey` and one at the start of `SendSyncRequest`. Fits E (left out of A by design).
- **Every response's modal covers Panic Stop** (T-005 review): `Script sent` and the others fill the screen (800×480), so stopping right after a script press takes two taps. Project B, designed with the hold or cooldown (Jeff, 2026-12-06): the full-screen modal also catches a stray tap after Panic Stop turns into Clear Panic.
- **A tap can send Clear on a button that still reads `panic stop`** (T-006 review): `CLICKED` reads `isPanicked` on release, so a poll that flips the state while the finger is down sends Clear. Most likely when two operators panic at once; the `Panic cleared` modal tells the operator. Project B, with the hold or cooldown: record the intent on `LV_EVENT_PRESSED`, or read a tap within about 300 ms of a flip as Stop.
- **`CheckPanicState` reads the body whatever the status** (T-006 review): a non-200 with no Content-Length would wait out the 2 s read timeout, delaying a panic queued behind it. No Server route answers that way today. Read only on 200. Fits E.
- **A sync the SD card can't save shows `Sync Complete`** (pre-existing; T-011 review): `uiUpdateTask` shows `Failed to save scripts` for `SCRIPTS_RECEIVED`, then the result modal that follows it overwrites the text with `Sync Complete`. Let the result modal say the save failed, or have `uiUpdateTask` drop it. Fits E.
- **For AstrOs.ESP, not here** (found in T-007's review): ESP's `native-purity` job uses the same include pattern as the Screen's check, so it has the same gaps (no `sdkconfig.h`, `soc/`, `hal/`, `lwip/`, `mbedtls/`; `# include` with a space). The Screen closed them in a quick fix on T-011's branch (Jeff, 2026-12-07), also counting a grep error as a failure; carry it to ESP if wanted.
- **For AstrOs.Server, not here** (T-005 review): `/panicStop` answers 200 after the serial link drops (only a skipped serial setup gives 503), so the Screen shows `Panic stop sent` though nothing reached the droid. Jeff to carry it to AstrOs.Server's backlog.
- **Write down the Screen↔Server HTTP contract as a spec:** `GET /api/remotecontrolsync`, `GET /api/remotecontrol?id=…`, the `x-token` header (the panic route had already drifted: § Panic Stop and Clear Panic). A design-and-pin task, coordinated with AstrOs.Server's `PLAN.md` (not on A's path: A changes no request).
- **Script JSON parsing as a PURE lib:** a later `lib_native/` candidate. It needs cJSON on the host (the native tests themselves arrived with T-007). It would also fix `AstrosScript::LoadScript` dereferencing `cJSON_GetObjectItem(button, "name")->valuestring` (and `command`) unchecked (T-011 review): a `scripts.json` with valid JSON missing a field would crash at every boot. Since T-015 a sync like that is refused (`IsReadable`), so only a file saved before it could. Truncated JSON fails to parse and is handled.
- **A VS Code dev container** on the same `espressif/idf:v5.2.2` image (design: deferred, not rejected).
- **A browser flasher** (ESP Web Tools on GitHub Pages, as in AstrOs.ESP's CI design, Phase 4).
- **CMake project name `main`:** it names `build/main.bin` and the app descriptor's `project_name`. D may want a real name.
- **A WZ8048C070 (7") build:** `main.cpp` hardcodes the C050 driver. A second variant would be `wz8048c070` in the artifact names.
- **Show the firmware version on the settings screen** (needs a UI change; today it's only in the boot log).
- **`sdkconfig.old` is tracked** (as in AstrOs.ESP); it probably shouldn't be.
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

### WiFi that recovers by itself (A): done 2026-12-08

Spec: `.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md` (approved by Jeff, 2026-12-07). The Screen sometimes can't reach the Server; the main cause, confirmed on the bench, is WiFi giving up for good (findings below). What the project delivers:
- The Screen rejoins WiFi by itself, however long the outage.
- Amber counts as not connected.
- A wrong password stops with a message.
- Failures name their cause.
- A failed sync keeps the buttons.
- Native unit tests come first, like AstrOs.ESP's (Jeff, 2026-12-07).

**Constraints on every task:**
- **Contracts unchanged:** the Server HTTP contract, the partition table, the existing NVS keys, the artifact names, the LVGL lock, queue message ownership and the Panic button's slot rule. The one NVS change is T-010's additive `config/wifiProven` (Jeff approved, 2026-12-06).
- **`sdkconfig` unchanged.** Nothing new runs on ESP-IDF's event task beyond a queue send.
- **Testing:** pure logic goes in `lib_native/` with native tests (T-007). Bench QA covers the wiring (`.docs/qa/server-connection.md`, from T-009).
- **Bench setup:** a phone hotspot on 2.4 GHz, `./idf.sh -p <port> monitor --timestamps`. The Screen points at the laptop's Server through socat. Joining the hotspot replaces the saved WiFi, so re-enter it afterwards.

**Review focus:** failure modes no happy path exercises, each pinned in the task named.
1. **A network that has worked reaching `Off` by itself,** after many failures or repeated short drops (the old bug): T-008 `ShortDropsRejoinForever`, `ProvenNeverStops`.
2. **A stale timer firing** after its wait was replaced by a scan, a Connect press or a join: T-008 `StaleTimerIsIgnored`, `ScanWhileWaitingPausesThenConnects`.
3. **A disconnect the Screen asked for** (Scan or Connect mid-attempt, the 30 s abandon) counted as a refusal, or followed by the wrong step: T-008 `ConnectPressDuringAttempt`, `ScanDuringAttemptDisconnectsFirst`, `AttemptLimitAbandons`.
4. **Boot re-saving the credentials,** which would reset `wifiProven` on every power-on: T-010 case 9 (a single `wifiProven stored`) and its code-read criterion.
5. **A failed sync** (401, 500, timeout) **overwriting `scripts.json`:** T-011 `SyncSavesOnlyOn2xx` and case 16.

- [x] **T-007**: Run native unit tests for pure firmware logic, like AstrOs.ESP (`.docs/tasks/completed/T-007-native-tests.md`). Done 2026-12-07: PR #5, merged as `313d281`. `Native unit tests` is a required check on `main`, `develop` and `release/*`
- [x] **T-008**: Decide WiFi reconnects in pure code, pinned by native tests (`.docs/tasks/completed/T-008-reconnect-rules.md`). Done 2026-12-07: PR #6, merged as `c8e4ab5`. Contract amended by Jeff: guard timers on `Disconnect` and `Scan`
- [x] **T-009**: Retry WiFi forever from a controller task that owns the WiFi state (`.docs/tasks/completed/T-009-wifi-controller-task.md`). Done 2026-12-07: PR #7, merged as `4c0d5fb`. Benched on the Screen, every case passing
- [x] **T-010**: Stop on a wrong WiFi password, remembering which passwords have worked (`.docs/tasks/completed/T-010-wifi-proven-key.md`). Done 2026-12-08: PR #8, merged as `46270f6`. Benched on the Screen, every case passing, including the field upgrade
- [x] **T-011**: Name the cause when a press fails, and keep the buttons when a sync fails (`.docs/tasks/completed/T-011-failure-messages.md`). Done 2026-12-08: PR #9, merged as `c1d2e9c`. Bench accepted by Jeff with cases 4, 5, 15, 16, 18 and 19 not run

**Findings** (code read 2026-12-05; bench 2026-12-06, `1.0.0-dev.82`, phone hotspot, timestamped serial monitor):
- **The give-up:**
  - `wifi_controller.cpp:49-60` retries `esp_wifi_connect()` at most 5 times, back to back from the disconnect event, then shows red and never tries again.
  - `retryCount` resets only in `Connect()`, so the 5 retries cover the whole power-on, not each drop.
- **A drop:**
  - The hotspot went off at 01:51:14 UTC (`Reason:200`). Retries 2–5 failed about 2.4 s apart (`Reason:201`), and at 01:51:26, 12 s after the drop, came `Failed to connect to wifi network` and red.
  - The hotspot was back by 01:51:52, and the Screen logged nothing more for over a minute.
  - Any outage longer than about 12 s was permanent.
- **Boot with the access point down:** the first attempt came 1.9 s after power-on and the give-up at 16.4 s. After that, nothing.
- **Not shown on the bench:** successful reconnects spending the budget. That needs outages under 12 s, so the signal blocked rather than the hotspot toggled; T-008's tests cover it.
- **Why WiFi trouble read as Server trouble:**
  - `isWifiConnected` stayed true while reconnecting (amber), so presses were sent and failed, and the panic-state polls failed quietly through the retries.
  - Every failure showed "Failed to send script command".
- **Ruled out: Server latency.** nginx serves `/api/` on port 80, and `runScript` queues and answers 200 at once (AstrOs.Server `api_server.ts:1467`).
- **Ranked lower and left out of A:** the `httpClient` string race, power save and router-mode roaming (Backlog). The freed `host` pointer was fixed by T-005.
- **Bench repro, as it was before A:**
  1. Hotspot off, reboot, wait for red, hotspot on: it stays red.
  2. Connected: hotspot off until red (about 12 s), then on: it stays red.
  - The laptop's `nmcli` scans list a network for about 30 s after it vanishes, so they time only its return.

### Panic Stop and Clear Panic (catch-up with AstrOs.Server): done 2026-12-06

Spec: `.docs/specs/20261205-1908-panic-stop-and-clear-design.md` (approved 2026-12-05). The Screen catches up with AstrOs.Server's panic routes (since `b59cac87`, 2026-04-08): Jeff's ruling, the Server is correct. Order: AstrOs.Server T-031 → T-005 → T-006. Each Screen bench needs a Server running T-031. On Jeff's bench that's the laptop's (`192.168.40.92`), and the Screen stays pointed at it until the Pi's Server (`.76`) gets a version with T-031. The Screen only uses port 80, so the laptop needs its port-80 bridge to the Server's 3000 (socat) running.

- [x] **AstrOs.Server T-031**: accept the API key (`x-token`) on `/panicStop` and `/panicClear` (in that repo: `.docs/tasks/T-031-panic-routes-accept-api-key.md`): merged into its `develop` (PR #151). No Server tag includes it yet
- [x] **T-005**: Send Panic Stop to the Server's `POST /api/panicStop` (`.docs/tasks/completed/T-005-panic-stop-route.md`). Also fixes the freed `host` pointer in every request, which may bear on project A. Done 2026-12-06: PR #3, merged as `9b8135a`
  - Contract and spec corrected 2026-12-06 on Jeff's ruling to match reality. The 404 cutoff is commit `b59cac87`, not "v0.2.0": no Server release tag contains it. The 503 has two causes, an incompatible database or serial setup skipped at startup; a serial device that fails after startup still gets 200 (merged with PR #3)
- [x] **T-006**: Clear panic from the Screen, like the web remote (`.docs/tasks/completed/T-006-clear-panic.md`). Done 2026-12-06: PR #4, merged as `7781de5`
  - From T-005's review: two front-sends run in reverse order, so a leftover Clear could run after a later Panic and end cleared. Jeff, 2026-12-06: the last tap wins (`PanicSlot` and a single wake-up; CLAUDE.md's Panic button rule)

## Log

- 2026-12-18: T-015 done (`fix/T-015-large-sync`, from `release/rel_1.0`): a sync over 2 KB no longer turns every button into `None`
  - Found on Jeff's bench: `v1.0.0` kept 2,048 bytes of a 4,232-byte sync, saved the cut-off JSON over `scripts.json`, and said `Sync Complete`
  - `lib_native/AstrOsResponseBody` collects the body up to 32 KB, in PSRAM, and keeps nothing past that. `syncOutcome` and two new texts name an unusable body. 10 native tests (87 in all)
  - `AstrosScript::IsReadable` checks the JSON before it's saved: pages of exactly nine buttons, each with a name and a command
  - From the commit's security review: button names no longer copied onto `uiUpdateTask`'s stack, and `CJSON_NESTING_LIMIT` is 16
  - The sync log prints sizes, not the JSON. A chunked reply is accepted
  - Bench (`1.0.0-dev.159`): `server-connection.md` case 20 passed, ten pages, kept after a power cycle. Case 21 (the new error modals) skipped by Jeff
- 2026-12-10: T-013 done (PR #11, merged as `db63e86`): release-pipeline guards, before the first RC
  - `next_tag.py rc` exits 2 once `v<VERSION>` is released, so a forgotten `VERSION` bump fails the RC run instead of publishing another RC
  - `next_tag.py release` exits 2 when the branch's X.Y isn't `VERSION`'s, naming the branch it expected. Only X.Y is compared, so patches on a release line still work
  - `version_gen.py` requires `X.Y.Z` (read as `utf-8-sig`) and exits 2, which fails configure, so a bad bump fails its own PR's build. It amends T-002: an `-RC.N` suffix in `VERSION` is refused now
  - 18 new script tests (65 in all); new QA case `local-build.md` 16
- 2026-12-09: T-014 done (PR #10, merged as `05c25cf`): a faster screen, from a bench investigation with a temporary timing probe (not committed)
  - The vsync wait per strip off (`CONFIG_LCD_AVOID_TEAR_EFFECT_WITH_SEM`): a page change had spent 224 of its 243 ms waiting
  - `-O2`, and one 20-line LVGL draw buffer in internal RAM instead of two 100-line buffers in PSRAM, whose traffic starved the panel's refill (the image drifted sideways)
  - Instant screen changes instead of the 500 ms slide, edited by hand in `ui.c` and the `.spj` at Jeff's request
  - Bench (`1.0.0-dev.146`): full-screen redraw 234 → 69 ms, press highlight 17 → 2 ms, internal RAM low point 51,511 bytes. New QA plan `display.md`, cases 1–6 passed
  - Accepted (Jeff): some tearing (two framebuffers, with B), and the ~170 ms pop-up and boot fade
- 2026-12-08: T-011 done (PR #9, merged as `c1d2e9c`), completing A; a failed press names its cause, and a failed sync keeps the buttons
  - `lib_native/AstrOsRequestMessages`: `refusedMessage`, `resultMessage`, `shouldSaveSync` and `panicFailureMessage`. 12 tests in suite `RequestMessages` (77 in all)
  - One modal per request, posted after `esp_http_client_perform()` returns and reading `LinkState()` then, so a failure that came with a drop names WiFi. The HTTP event handlers only log and copy, which ended the double modals
  - A press, and the same request again at dequeue, is refused while WiFi isn't green (`refuseUnlessConnected`), so nothing queued fires after a rejoin
  - A sync saves only a complete 2xx body: a 401's "Unauthorized" no longer turns every button into "None", and a body cut short of its `Content-Length` counts as no reply (from the final review)
  - `WifiController::Gateway()`, an atomic stored before the link state, replaced `SetGateway` (Jeff: folded in from T-009's review)
  - Quick fix in its own commit (Jeff): the purity check catches `sdkconfig`, `soc/`, `hal/`, `lwip/`, `mbedtls/` and `# include`, and fails on a grep error. 6 script tests (49 in all)
  - Fresh review ("with fixes", one Important: the cut-off sync), fixed before the bench
  - Bench (Jeff, `1.0.0-dev.142`), accepted as passing:
    - `panic-stop.md` case 1;
    - case 14: a wrong server IP failed after 5.02 s naming the IP, a stopped Server at once;
    - a 401 on Panic Stop;
    - 16 presses, 16 modals.
    - Cases 4, 5, 15, 16, 18 and 19 not run.
  - QA: `server-connection.md` cases 4, 5 and 14–19; `panic-stop.md`'s failure texts, and cases 9 and 17 brought up to T-009
  - Backlog:
    - an SD save failure's modal overwritten by `Sync Complete` (pre-existing);
    - `LoadScript`'s unchecked `valuestring` (pre-existing).
  - Rulings and deferred minors in the task file

- 2026-12-08: T-010 done (PR #8, merged as `46270f6`); a wrong password stops at red, and the Screen remembers which passwords have worked
  - NVS `config/wifiProven` (`u8`): saving the credentials writes `0`, after the SSID and password; the first got IP writes `1` (the controller's `onProven`); a missing or unreadable key counts as proven, so a Screen upgraded in the field keeps retrying; `clearServiceConfig` erases it
  - Boot hands the saved network to the controller with `loadWifiProven()` and saves nothing; only a Connect press saves, and connects as unproven. Two refusals stop an unproven password with `Couldn't join <ssid>: check the password`
  - `lib_native/AstrOsWifiCredentials`: the `CONNECT` payload is SSID, NUL, password, NUL, so a `:` survives. Five tests in suite `WifiCredentials` (65 in all)
  - Fresh review ("with fixes", nothing Critical or Important): case 9 gained a second reboot to catch a re-save before the key is read; QA text, a stale comment and the lib's README fixed before the bench
  - Bench (Jeff, `1.0.0-dev.129`, `app-flash` over T-009's firmware), every case passing:
    - the field upgrade read `proven: yes` for the missing key and kept retrying;
    - a wrong password stopped at red after refusals `15`, `205`, `15` (`205` neither counts nor resets), and again after a reboot (`15`, `205`, `204`);
    - one `wifiProven stored` across four boots, with no stack warning after the controller's first flash write;
    - a 15-character password with a `:` joins, and rejoins after a reboot;
    - in passing, a proven password refused `15`, `205`, `15` kept retrying in amber.
  - The phone's refusal codes, 15 and 204, are already in T-008's set: no rule change
  - QA: `server-connection.md` cases 9–13 and two edge cases, updated from the bench; `pr-validation.md`'s test count (65)
  - Backlog:
    - a Connect press's save racing an earlier network's first join (a stale `1`);
    - non-ASCII credentials dropped at boot (pre-existing);
    - an empty Connect press shows nothing.
  - Rulings and deferred minors in the task file

- 2026-12-07: T-009 done (PR #7, merged as `4c0d5fb`); WiFi retries forever from a controller task that owns the WiFi state
  - `wifiControllerTask` (4096, 9) and its 16-item queue carry out T-008's rules. The event handler and the timer callback only copy and post. `isWifiConnected` is gone: everything reads `LinkState()`, and amber counts as not connected, so a press while reconnecting is refused at once
  - The timer's token is set on the timer service, between the stop and the restart, so an old expiry can't carry a new token
  - Fresh review ("with fixes", no Critical, no code defect): the panic-poll criterion amended before the bench
  - Bench (Jeff, `1.0.0-dev.116`), every case passing:
    - never red with the access point down, and green within 15 s of its return (case 2's hotspot refused joins for about 13 s first);
    - the panic polls pause while amber;
    - a ten-minute outage settles at 10 s waits with no stack warning.
  - A probe build answered T-008's three questions:
    - a disconnect on an idle station, or during an attempt, posts no event (the 5 s guard covers it);
    - a connect while joined does nothing;
    - a scan start during an attempt fails with `ESP_ERR_WIFI_STATE`.
  - QA: new `.docs/qa/server-connection.md`, updated from the bench
  - Backlog:
    - the 5 s guard on a scan during an attempt;
    - the carry-out bookkeeping as a PURE lib;
    - a late scan done completing the next scan (Copilot on PR #7, declined).
  - Rulings and deferred minors in the task file

- 2026-12-07: Jeff ruled on four open decisions, no code change
  - A Panic Stop the WiFi queue can't take is sent anyway: `wifiTask` drains `PanicSlot` (T-012)
  - All three release-pipeline guards, before the first RC (T-013)
  - Close the purity check's gaps (missing ESP-IDF prefixes, `# include`, a grep error passing): a quick fix
  - `sdkconfig`'s checkout-path menu order: live with it. Discard the reorder anywhere but the usual checkout (CLAUDE.md)

- 2026-12-07: T-008 done (PR #6, merged as `c8e4ab5`); every WiFi reconnect decision is pure code, pinned by native tests
  - `lib_native/AstrOsWifiReconnect`: `WifiReconnect`, events in, actions out. Compiled in, unused until T-009 (`main.bin` unchanged)
  - 51 tests in suite `WifiReconnect` (60 with T-007's), built in five test-first slices. Each test that passed on arrival caught a mutant
  - Fresh review ("with fixes", no Critical):
    - five tests now pin rules the task named but no test covered, including T-010's Connect press from a proven network;
    - a failed scan start, or a lost disconnect or scan-done event, could strand the rules until a reboot.
  - Jeff's ruling: guard timers now. 5 s on the Screen's own disconnects, 15 s on scans; a failed scan start feeds `OnScanDone()`. T-008's Contract, T-009's and the spec are amended. `ConnectingAlwaysHasATimerThatMovesItOn` pins it over 2,000 random event sequences
  - T-009's task file gains the review's bench items (a disconnect on an idle station, a connect while joined, scan-start failures) and wiring notes
  - QA: `pr-validation.md` case 11 holds the one test count (60). No device walk: the lib is unused until T-009
  - Rulings and deferred minors in the task file

- 2026-12-07: T-007 done (PR #5, merged as `313d281`); native unit tests run on the host and in CI
  - `lib_native/` holds the PURE libs. They are built as ESP-IDF components, and for the host by `test/` (googletest v1.17.0)
  - New scripts: `scripts/native-tests.sh` and `scripts/check-native-purity.sh`. PR validation's fourth job is `Native unit tests`
  - `PanicSlot` moved unchanged into `lib_native/AstrOsPanicSlot`, with six tests; four mutants were caught
  - No bench walk: `develop` and the branch load identical code (14 of 15 ELF sections; the app descriptor differs only in the version and build time)
  - Fresh review, two fixes:
    - the host build allowed exceptions, RTTI and signed `char`; suite `NativeBuild` now pins the firmware's flags;
    - the cmake minimum is now 3.24.

    Minors in the task file
  - QA: `.docs/qa/pr-validation.md` cases 11–17. The review had set the plan aside; corrected after the PR opened
  - Found: `sdkconfig`'s menu order depends on the checkout path (Backlog; CLAUDE.md corrected)
  - Branch protection: `Native unit tests` is required on `main`, `develop` and `release/*`, four checks each (added at Jeff's request)

- 2026-12-07: Project A designed with Jeff and split into T-007–T-011, no code change (§ WiFi that recovers by itself (A))
  - Jeff's rulings:
    - retry forever (1, 2, 4, 8, then 10 s; reset on each join);
    - a wrong password stops only if it has never worked, remembered by a new NVS key `config/wifiProven` (missing counts as proven);
    - a failed sync no longer overwrites `scripts.json`;
    - native unit tests like AstrOs.ESP's, as A's first task.
  - My calls, approved with the spec: a dedicated WiFi controller task; native tests through a host CMake project and googletest; the 30 s abandon; two refusals before stopping; the message wording
  - A fresh builder check found the WiFi-dropped-mid-request gap and the sync wipe; both are in T-011
  - Planning amendment, confirmed by Jeff: the controller task owns the WiFi status (`LinkState()`), not `uiUpdateTask`. Execution: native, one task per session
- 2026-12-06: Project A's bench repro run: the main suspect is confirmed, no code change (§ WiFi that recovers by itself (A), Findings)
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
