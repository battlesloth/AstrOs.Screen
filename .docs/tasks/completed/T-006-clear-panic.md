# T-006: Clear panic from the Screen, like the web remote

<!-- File: .docs/tasks/T-006-clear-panic.md. Branch: feature/T-006-clear-panic. PR title: "T-006: Clear panic from the Screen, like the web remote".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

> Amended 2026-12-06, before implementation, with Jeff's rulings: the last tap wins (Task step 5), and the modal covering the Panic button stays in project B (Out of scope).

AstrOs.Server latches panic. While `inPanicStop` is set, it silently drops every new script or playlist, still answering 200, until `POST /panicClear`. The web mobile remote turns its Panic button into Clear Panic for this. Jeff, 2026-12-05: the Screen does the same.
- Design: `.docs/specs/20261205-1908-panic-stop-and-clear-design.md`.
- Project: `PLAN.md` § Panic Stop and Clear Panic.
- **After T-005:** this task reuses its `panicFailureMessage` and the panic request.
- **Needs a Server running AstrOs.Server T-031** for the bench.

## Contract (pinned — do not change)

- **Clear:** `POST /api/panicClear`, header `x-token`, no body.
  - 200 `{"message":"success"}`;
  - 401 wrong API key, or a Server without T-031;
  - 423 a firmware flash is running;
  - 503 the Server's database is incompatible.
- **State:** `GET /api/panicState`, unauthenticated (the Screen sends `x-token` anyway). 200 `{"inPanicStop": <bool>}`.
- **From T-005:**
  - `std::string panicFailureMessage(const char *action, int status)`;
  - `SendPanicStop()`;
  - panic messages go to the front of `wifiQueue`.
- **Also pinned:**
  - NVS layouts and the partition table.
  - The LVGL lock rule: every LVGL call outside `lvglTask` holds `xGuiSemaphore`.
  - `main/ui/` is generated: the label and color change at runtime from `main.cpp`, not in the generated code.

## Task

1. **Messages** (`main/messaging/astros_messaging.hpp`):
   - `AstrOsWifiMessageType::PANIC_STOP` becomes `PANIC_BUTTON`, a wake-up that carries no intent (step 5). New: `PANIC_STATE_CHECK`;
   - `AstrOsUiMessageType::PANIC_STATE`, whose `message` is `"1"` while the Server is panicked and `"0"` otherwise.
2. **HTTP** (`main/httpclient/`):
   - **`void SendPanicClear()`:** the clear request above. Modal on 2xx: `Panic cleared`. Otherwise: `panicFailureMessage("Clear panic", status)`, or `Failed to send clear panic command` when there's no status.
   - **`void CheckPanicState()`:** `GET /api/panicState` with `timeout_ms = 2000`. It reads the body (at most 64 bytes), parses it with cJSON and posts `PANIC_STATE`. **Any failure is logged only, never shown in a modal.**
   - **After the requests:** `wifiTask` calls `CheckPanicState()` right after every `SendPanicStop()` and `SendPanicClear()`, whatever the outcome.
3. **Polling** (`main/main.cpp`):
   - A periodic `esp_timer` every 5 s. Its callback posts `PANIC_STATE_CHECK` to `wifiQueue`, with a 0-tick timeout and never from inside LVGL. It posts only while `isWifiConnected` is true and no check is already queued.
   - The "already queued" flag is a `volatile bool panicCheckPending`. It's set when posted and cleared when `wifiTask` takes the message.
   - `WIFI_CONNECTED` also posts one check at once.
4. **UI** (`uiUpdateTask`, `PANIC_STATE`):
   - It sets `bool isPanicked`. Under `xGuiSemaphore`, it switches `ui_mainscreen_lblpanicstop` between `clear panic` and `panic stop` (the generated text, restored exactly), and `ui_mainscreen_btnpanicstop`'s background between a Clear Panic color and `0xB81C1C`.
   - Clear Panic is blue, matching the web remote's (AstrOs.Server `.docs/qa/panic-state.md`); the builder picks the shade, readable under the white label.
5. **Presses: the last tap wins** (Jeff, 2026-12-06). Both are taps.
   - One shared slot holds the pending panic action: none, stop or clear.
     - `onPanicStop` swaps its intent into the slot: clear when `isPanicked`, stop otherwise.
     - It posts a `PANIC_BUTTON` wake-up to the front of the queue only when the slot was empty, so at most one wake-up is ever queued.
   - `wifiTask`, on `PANIC_BUTTON`, swaps the slot back to empty and sends what it held: `SendPanicStop()` or `SendPanicClear()`, then `CheckPanicState()`.
   - Why: front-sends run newest-first. With one message per tap, a slow Server could run a leftover Clear after a later Panic and end cleared. With the slot, duplicate taps collapse into one request, and the Server ends where the last tap said.
   - If the wake-up can't be posted (the queue stayed full for 500 ms), the slot is emptied and the drop is logged. The missing modal stays in the Backlog.
   - The slot's logic has no ESP-IDF dependency, so a scratch host check covers it, as T-005's did.
   - `sendScriptToQueue` shows the modal `Panic stop is active, clear it first` instead of sending while `isPanicked`.
6. **QA:** extend `.docs/qa/panic-stop.md` with the cases below.

## Acceptance criteria

- [x] `./idf.sh build` passes, and `git status --porcelain` is clean afterwards.
- [x] **Bench (Jeff, Server running T-031), panic from the Screen:**
  - Panic Stop: within about 1 s the button reads `clear panic`, in the Clear Panic color, with the label fitting the button.
  - Tapping it shows `Panic cleared`, and the button returns to `panic stop`, red.
- [x] **Bench, panic from the web UI:** the Screen's button turns into `clear panic` within about 5 s (the poll interval plus one check's round trip), and back within about 5 s of clearing from the web UI.
- [x] **Bench, repeated taps collapse:** with an unreachable server IP (QA case 2's method), tap a script button, then Panic Stop three times quickly. The log shows one `Sending panic stop`, after the request in flight: the script's, or a panic-state check's if one was running (QA case 15; final review).
- [x] **Bench, a script button while panicked** shows `Panic stop is active, clear it first`, and the log shows no `Sending script command`.
- [x] **Bench, Server process stopped for one minute** (its host stays up; QA case 16):
  - No modal appears.
  - The log shows at most one failed panic-state check per 5 s, and no queue-send failures.
  - Panic Stop still shows its failure modal within about 2 s of the press.
- [x] **Bench, WiFi dropped and reconnected while panicked,** with panic cleared on the Server during the drop: the button shows the Server's state within about 1 s of reconnecting (QA case 17).
- [x] `wifiTask` never logs `Wifi Task Stack HWM` during the bench.
- [x] `.docs/qa/panic-stop.md` is extended.

## Out of scope

- A hold gesture or cooldown (the web remote uses a 600 ms hold): project B may revisit it.
- A WebSocket client.
- Showing panic state anywhere but the Panic button.
- Re-exporting SquareLine.
- The full-screen response modal covering the Panic button: project B, designed together with the hold or cooldown (Jeff, 2026-12-06).

## Verification

- `./idf.sh build` and `git status --porcelain`.
- The bench cases above, with `./idf.sh -p <port> monitor` running (BOOT+RESET to flash, RESET to boot). For the web-UI cases, use the Server's mobile remote; check with `curl http://<server>/api/panicState`.

**Review focus** (failure modes most likely to bite, and the case that pins each):
- **Modal spam:** a failing poll raising a modal every 5 s. Pinned by the Server-stopped case.
- **Polls piling up** behind a slow Server. Pinned by `panicCheckPending` and the Server-stopped case.
- **Panic stuck behind a poll:** the worst case is one in-flight check's 2 s timeout. Pinned by the Server-stopped case's timing.
- **A stale button** after someone else panics or clears, or after WiFi drops. Pinned by the web-UI and reconnect cases.
- **The last tap wins:** a tap posts a wake-up only when the slot was empty, and `wifiTask` empties the slot when it takes one. No interleaving may leave an intent in the slot with no wake-up queued. Pinned by the scratch host check and the repeated-taps case.
- **LVGL touched outside the lock,** or from the `esp_timer` callback. The callback only posts to the queue; every UI change happens in `uiUpdateTask` under `xGuiSemaphore`.

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [x] Task file: rulings (develop `a8098f8`) and this checklist (branch `feature/T-006-clear-panic` off `develop` at `a8098f8`)
- [x] Scratch host check first (not committed, as in T-005): `PanicSlot` and `parsePanicState`, seen failing, then each written
- [x] `PanicSlot` (`main/utility/panic_slot.hpp`, header-only, no ESP-IDF dependency)
- [x] Messages: `PANIC_STOP` → `PANIC_BUTTON`, `PANIC_STATE_CHECK`, `PANIC_STATE`
- [x] HTTP: `SendPanicClear`, sharing one POST helper with `SendPanicStop`; `CheckPanicState` and `parsePanicState`
- [x] `wifiTask`: `PANIC_BUTTON` through the slot, then `CheckPanicState`; `PANIC_STATE_CHECK`
- [x] Polling: the 5 s `esp_timer`, `panicCheckPending`, a check on `WIFI_CONNECTED`
- [x] UI: `PANIC_STATE` switches the label and color under `xGuiSemaphore`; `onPanicStop` through the slot; scripts refused while panicked
- [x] Build, `git status --porcelain`, clang-format
- [x] Docs: `.docs/qa/panic-stop.md` (cases 12–17; cases 1–4, 8 and 11 updated), `CLAUDE.md`, README
- [x] Final review (fresh reviewer) and its fixes
- [x] Bench (Jeff): the acceptance cases, with a Server running T-031

**Rulings:**
- Clear Panic's color is `0x2A5A97`, the web remote's (`AstrosMobileRemote.vue`, `.astros-mobile-remote__panic--clear`). White on it is about 7:1, against 6.5:1 on the red. Cost if wrong: a color change.
- "clear panic" measures about 200 px in `ui_font_StarJedi_28` (full ASCII range, so `l`, `e` and `r` exist), against 179 px for "panic stop", inside the 220 px button. The bench confirms the fit. Cost if wrong: a shorter label.
- `panicCheckPending` is a `std::atomic<bool>`, not the Task's `volatile bool`. Two posters exist (the timer task and `uiUpdateTask` on `WIFI_CONNECTED`), and an atomic exchange keeps them from both queuing a check. Cost if wrong: none.
- `PANIC_STOP_COLOR`/`CLEAR_PANIC_COLOR` are set with the selector `LV_PART_MAIN` (0, the same as the generated `LV_PART_MAIN | LV_STATE_DEFAULT`); OR-ing the two enums is deprecated in C++ and warned. Cost if wrong: none.
- Logging: the poll is quiet when it succeeds. `wifiTask` and `uiUpdateTask` skip their `Received … message` line for `PANIC_STATE_CHECK` and `PANIC_STATE`, and `uiUpdateTask` logs `Server panic state: panicked|clear` only on a change. A failed check logs one `Panic state check failed: <reason>` (ESP-IDF adds its own transport lines). Without this the log would grow by two lines every 5 s. Cost if wrong: a noisier or quieter log.
- The button's label and color change only when the state changes, so a steady poll doesn't redraw it every 5 s. `isPanicked` keeps its last value across a failed check and a WiFi drop; the check on reconnect corrects it within about 1 s. Cost if wrong: a stale button until the next good check.
- A failed `PANIC_BUTTON` post (the queue full for 500 ms) empties the slot and logs `Panic button dropped`. The modal for it stays in the Backlog (T-005's deferred minor). Cost if wrong: none; it was silent before.
- `SendPanicStop` and `SendPanicClear` share one private POST helper, `sendPanicPost` (path, action name, two modal texts). `SendPanicStop()`'s pinned signature is unchanged. Cost if wrong: none.

**Results (code):**
- Scratch host check (`PanicSlot` from its header; `parsePanicState` cut out of the source with `sed` and built with ESP-IDF's own cJSON, copied out of the container). 39 checks: six slot sequences, a two-thread stress test of the slot (200,000 taps: never two wake-ups, no empty take, nothing left over, last sent = last tapped) and 13 parse cases. RED first (the header, then the function, missing), then GREEN, 0 failures. Two deliberately broken slots fail it (one wake-up per tap: 6 failures; a take that doesn't empty: 4).
- `./idf.sh build` passes (`1.0.0-dev.75`, app `0x1b2090` bytes, 15% of the partition free). The only new warning kind (`-Wdeprecated-enum-enum-conversion`) was fixed; the rest are the file's existing kinds (`-Wmissing-field-initializers` on the designated-init configs, `-Wwrite-strings`). `git status --porcelain` lists only the changed sources.
- clang-format 18.1.8: clean on the five files.

**Final review** (fresh reviewer, Opus; verdict "with fixes"):
- **No code defects found.** It agreed with every ruling above, and checked them against the source:
  - the slot invariant and `Cancel`'s safety, by reasoning and by rerunning the host check, mutants included;
  - the LVGL lock;
  - `CheckPanicState`'s timeouts, its `fetch_headers < 0` test and its close/cleanup, against ESP-IDF 5.2.2's `esp_http_client.c` and `esp_tls.c`;
  - the Server's routes and its in-memory latch;
  - TIME_WAIT reuse in lwIP under the 5 s poll;
  - the label's width and the color's contrast.
- Every finding below was re-checked before acting.
- Final: fixed QA cases 2, 10 and 15, and the repeated-taps acceptance line.
  - Against the dead address, the 5 s poll hangs for 2 s each time, so a check is in flight about 40% of the time. A tap then lands behind it, and the panic goes out ahead of the first script too. The old text ("after the script's request fails") would have failed a correct run.
  - All three now pass "after the request in flight, whichever it is". Verified by reading: the order follows from the queue (front-sends) and the poll. The bench confirms it.
- Final: fixed (re-graded from Minor to Important by effect: the bench runs next, from this plan) the QA plan's timings and case 17.
  - Case 8's "5 s at most" is up to about 7 s now: a check in flight plus the 5 s connect timeout.
  - Case 13 and its acceptance line say "about 5 s": the poll interval plus a round trip.
  - Case 16 stops the Server process, not its host.
  - Case 17's "left set" branch passed without testing anything. It now requires clearing on the Server during the drop (with `curl` on the Server's host if need be), plus a reboot step.
- Final: Ruling: fixed Minor #1, the new `portMAX_DELAY` in the `PANIC_STATE` handler. CLAUDE.md asks new code to use timeouts with a log. Now it's 500 ms: on a timeout the button keeps its state and the next check retries; it logs `Panic state change deferred`. The count is back to CLAUDE.md's 15. Fixed Minor #7 with it (same lines): the `isPanicked` comment said every read is under the lock, but `uiUpdateTask`, the only writer, reads it outside. No host test can cover a FreeRTOS take; the build and the bench do. Cost if wrong: none.
- Final: Ruling: the reviewer's "the WiFi indicator is on the Settings screen" (case 17) is rejected. `uiUpdateTask` also colors `ui_mainscreen_btnwifi` (`main.cpp`, the `WIFI_*` cases), and the README describes it next to the Panic button. Cost if wrong: none.
- Final: minor (deferred): a tap on a button that still shows `panic stop` can send Clear.
  - How: a poll flips the state while the finger is down, or less than a frame before it lifts, because `CLICKED` reads `isPanicked` on release.
  - Most likely when two operators panic at once. The droid is already stopped by then, and the `Panic cleared` modal tells the operator.
  - Fix options for project B, next to the hold or cooldown: record the intent on `LV_EVENT_PRESSED`, or read a tap within about 300 ms of a flip as Stop. Backlog.
- Final: minor (deferred): `CheckPanicState` reads the body whatever the status. A non-200 with no Content-Length would wait the full 2 s read timeout, delaying a panic. No Server route answers that way. Read only on 200. Backlog (E).
- Final: minor (deferred): `httpClient`'s strings race with `wifiTask`'s reads, as before, but the poll now reads `apiKey` every 5 s. A key longer than 15 characters is heap-allocated, so `SetApiKey` from `lvglTask` can free what `set_header` is reading. Project A's entry is updated.
- Final: minor (deferred): `PLAN.md`'s Backlog says a dropped panic has "no log"; T-006 logs it. That, and the `Now:` line, are fixed at session close.
- Final: Ruling (the reviewer's declined-to-judge list), each standing for T-006:
  - Mashing the button can end in Clear: Out of scope (project B, Jeff 2026-12-06), and a clear starts nothing.
  - After a failed panic, the inline state check delays a retry by up to 2 s: Task step 2 checks "whatever the outcome".
  - A dropped panic (queue full for 500 ms) has no modal: Backlog. A check can now hold one of the 10 places.
    - The reviewer suggests `wifiTask` drain the slot at the top of each loop (every 500 ms at most). A wake-up that couldn't be posted would then leave its action for `wifiTask` instead of being cancelled.
    - That changes the slot's protocol, so it's for Jeff to rule on. Backlog.
  - The response modal covers the button: project B, by ruling.
  - The API key goes over plain HTTP to `/panicState` every 5 s: the Contract has the Screen send `x-token` anyway, and every request already sends it in clear.
  - The button and script refusal can be about 5 s stale: the spec chose polling over a WebSocket.
  - `isWifiConnected` stays true through the WiFi controller's retries, so checks fail quietly and a tap gives a send error: project A.
  - A future `/panicState` body over 64 bytes fails every check, logged as `unreadable response`: the Task pins 64.
  - The API key in INFO logs: Backlog.
  - A Server trickling its response could stretch a check to about 6 s: not realistic for Express's one-segment JSON.
  - Double modals from the sync and script handlers: Backlog.

  Cost if wrong: each item is recorded where its owner will see it.

**Quick fix during the bench** (Jeff, 2026-12-06: "let's just fix it in this branch"). Outside T-006's scope, carried on its branch by Jeff's call:
- The first flash boot-looped six times. The SD card had popped out, `sdmmc_card_init` timed out, and ESP-IDF's mount cleanup asserted.
- **Cause:**
  - `mountSdCard` overwrote `SDSPI_HOST_DEFAULT()`'s flags, dropping `SDMMC_HOST_FLAG_DEINIT_ARG`.
  - `deinit` and `deinit_p` share a union (`sdmmc_types.h:195-196`), and `call_host_deinit` (`vfs_fat_sdmmc.c`) picks one by that flag. So the cleanup called `sdspi_host_remove_device` with no handle.
  - `Init` also returned the mount error to `app_main`'s `ESP_ERROR_CHECK`.
  - Both have been there since `1fc60d4` (2025-11-05).
- **Fix (`5669480`):** keep the default flags, and log a failed mount and carry on. `uiUpdateTask` already shows `SD Card error` for it.
- **Regression case:** `.docs/qa/local-build.md` case 15.

**Bench results** (Jeff, 2026-12-06): firmware `1.0.0-dev.82` (`811dcfd`), with the laptop's AstrOs.Server (T-031) behind socat on port 80. Times are the Screen's uptime unless marked.
- **Build:** `./idf.sh build` passed, and `git status --porcelain` was clean afterwards.
- **SD quick fix:** `local-build.md` case 15 passed.
  - Card out: one boot, `SD card not mounted; continuing without it`, the `SD Card error` modal, default buttons, WiFi up.
  - Card back: `SD Card mounted successfully`, and the synced buttons returned.
- **Case 12, panic from the Screen:** passed.
  - Panic: the wake-up came at 11.205 s and `Server panic state: panicked` at 11.635 s, 0.43 s later. The modal read `Panic stop sent`.
  - The label `clear panic` fits the button.
  - Clear: wake-up at 27.295 s, `clear` at 28.175 s (0.88 s; the clear POST itself took 0.58 s). The modal read `Panic cleared`, and the button went back to red.
- **Case 13, from the web UI:** passed, and the Screen showed no modal either way. A watcher polled the Server every 0.2 s and timed each change against the Screen's log line, in wall-clock time:
  - Panic at 17:10:04.98 on the Server, seen on the Screen at 17:10:06.54 (1.6 s).
  - Clear at 17:10:25.10, seen at 17:10:26.44 (1.3 s).
- **Case 14, a script while panicked:** passed. At 122.585 s the log has `Script p1780249ghI refused: panic stop is active` and the modal. There is no `Sending script command` while panicked.
- **Case 15, repeated taps collapse:** passed. The Server IP was the dead `192.168.40.249`, and `Host set to` confirms it.
  - Script `s1780245rYD` was sent at 260.105 s and failed at 265.115 s.
  - At 265.155 s came **one** `PANIC_BUTTON` wake-up and **one** `Sending panic stop`. That request failed at 270.185 s with **one** modal.
  - An earlier round at 244.0 s was a script only, with no panic taps (Jeff).
- **Case 16, the Server process stopped:** passed. The API was down from about 427 s to 492 s.
  - There were 15 poll failures, one every 5 s (`ESP_ERR_HTTP_FETCH_HEADER`: socat accepts the connection, then resets it), plus ESP-IDF's own `transport_base` lines.
  - The panic's own state check failed once more at 448.6 s.
  - The only modal was the panic's: wake-up at 448.585 s, modal at 448.605 s (`STATUS -1`, `Failed to send panic stop command`).
  - No `Failed to send message to UI update queue` and no dropped panic.
  - After the restart there were no more failures, and one of the Screen's poll connections showed up on port 80 (17:18:31). The button stayed red, since a restarted Server isn't panicked.
- **Ruling:** read case 16's "at most one failed check per 5 s" as counting the poll.
  - The extra failure at 448.6 s is the check after the panic, which Task step 2 runs whatever the outcome. `panic-stop.md` case 16 now says so.
  - Cost if wrong: one more W line per tap during an outage.
- **Case 17, WiFi dropped while panicked:** passed. Only the Screen dropped, by the wrong-password method.
  - Panic: wake-up at 735.435 s, `panicked` at 735.975 s.
  - Wrong password at 757.1 s: the intentional disconnect sent `WIFI_DISCONNECTED` at once, then five reconnect tries failed. No state check ran or failed while WiFi was down.
  - A tap while down at 773.8 s showed `Not connected to wifi`. The tap handler checks for WiFi before using the slot, so nothing was queued.
  - Panic cleared from the web UI during the drop.
  - Right password: `WIFI_CONNECTED` at 822.525 s, then `Server panic state: clear` at 822.745 s (0.22 s).
  - Step 5, panic then clear: 854.005 → 854.045 s and 856.095 → 856.405 s. **The serial log has no reboot between them**, and the whole bench log has only the two SD-test boots. Asked to rerun the reboot step, Jeff said "pass it"; the log shows nothing after 865 s. **So the reboot-while-panicked step is recorded as passed on Jeff's word, with no log evidence.**
  - The code path it exercises, the check on `WIFI_CONNECTED`, is the one that step 4 timed at 0.22 s.
- **Across the bench:** no `Wifi Task Stack HWM`, no `assert failed`, no `Failed to send message to UI update queue`. The Server ended unlatched (`{"inPanicStop":false}`).
- **Seen in passing (Backlog):** `sendNotConnectedMessage` (`main.cpp`) `memcpy`s 24 bytes from the 22-byte literal `"Not connected to wifi"`. It's an out-of-bounds read that predates T-006; `sendModalMessage` would fix it.

**PR review** (PR #4, Copilot, 2026-12-06): one finding, fixed.
- **The finding:** `postPanicStateCheck` read `isWifiConnected` from the `esp_timer` task without `xGuiSemaphore`, while `uiUpdateTask` writes it under the lock. That's a data race, and T-006 introduced it: every reader before this PR was an LVGL handler, which runs under the lock.
- **The fix:** the flag is now `std::atomic<bool>`, like `panicCheckPending`. Build and clang-format are clean, with no new warnings.
- **Copilot's other option,** a zero-timeout take of `xGuiSemaphore` in the timer, isn't used: `lvglTask` holds the lock every 10 ms, so polls would be skipped at random.