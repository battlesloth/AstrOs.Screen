# T-006: Clear panic from the Screen, like the web remote

<!-- File: .docs/tasks/T-006-clear-panic.md. Branch: feature/T-006-clear-panic. PR title: "T-006: Clear panic from the Screen, like the web remote".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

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
   - `AstrOsWifiMessageType::PANIC_CLEAR` and `PANIC_STATE_CHECK`;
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
5. **Presses:**
   - `onPanicStop` posts `PANIC_CLEAR` when `isPanicked` and `PANIC_STOP` otherwise, both to the front of the queue. Both are taps.
   - `sendScriptToQueue` shows the modal `Panic stop is active, clear it first` instead of sending while `isPanicked`.
6. **QA:** extend `.docs/qa/panic-stop.md` with the cases below.

## Acceptance criteria

- [ ] `./idf.sh build` passes, and `git status --porcelain` is clean afterwards.
- [ ] **Bench (Jeff, Server running T-031), panic from the Screen:**
  - Panic Stop: within about 1 s the button reads `clear panic`, in the Clear Panic color, with the label fitting the button.
  - Tapping it shows `Panic cleared`, and the button returns to `panic stop`, red.
- [ ] **Bench, panic from the web UI:** the Screen's button turns into `clear panic` within 5 s, and back within 5 s of clearing from the web UI.
- [ ] **Bench, a script button while panicked** shows `Panic stop is active, clear it first`, and the log shows no `Sending script command`.
- [ ] **Bench, Server stopped for one minute:**
  - No modal appears.
  - The log shows at most one failed panic-state check per 5 s, and no queue-send failures.
  - Panic Stop still shows its failure modal within about 2 s of the press.
- [ ] **Bench, WiFi dropped and reconnected while panicked:** the button shows the Server's state within about 1 s of reconnecting.
- [ ] `wifiTask` never logs `Wifi Task Stack HWM` during the bench.
- [ ] `.docs/qa/panic-stop.md` is extended.

## Out of scope

- A hold gesture or cooldown (the web remote uses a 600 ms hold): project B may revisit it.
- A WebSocket client.
- Showing panic state anywhere but the Panic button.
- Re-exporting SquareLine.

## Verification

- `./idf.sh build` and `git status --porcelain`.
- The bench cases above, with `./idf.sh -p <port> monitor` running (BOOT+RESET to flash, RESET to boot). For the web-UI cases, use the Server's mobile remote; check with `curl http://<server>/api/panicState`.

**Review focus** (failure modes most likely to bite, and the case that pins each):
- **Modal spam:** a failing poll raising a modal every 5 s. Pinned by the Server-stopped case.
- **Polls piling up** behind a slow Server. Pinned by `panicCheckPending` and the Server-stopped case.
- **Panic stuck behind a poll:** the worst case is one in-flight check's 2 s timeout. Pinned by the Server-stopped case's timing.
- **A stale button** after someone else panics or clears, or after WiFi drops. Pinned by the web-UI and reconnect cases.
- **LVGL touched outside the lock,** or from the `esp_timer` callback. The callback only posts to the queue; every UI change happens in `uiUpdateTask` under `xGuiSemaphore`.

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [ ]
