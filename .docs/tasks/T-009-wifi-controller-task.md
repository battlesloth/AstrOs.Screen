# T-009: Retry WiFi forever from a controller task that owns the WiFi state

<!-- File: .docs/tasks/T-009-wifi-controller-task.md. Branch: feature/T-009-wifi-controller-task. PR title: "T-009: Retry WiFi forever from a controller task that owns the WiFi state".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

Bench, 2026-12-06 (`1.0.0-dev.82`): a WiFi outage longer than about 12 s is permanent until Connect or a reboot, and booting with the access point down gives up at 16.4 s. `retryCount` resets only in `Connect()`, and the retries run back to back inside the event handler (`wifi_controller.cpp:49-60`). While retrying, the Screen still counts as connected (`isWifiConnected`), so presses wait out their timeout and fail.

This task gives `WifiController` its own task and queue (the design's approach C), driven by T-008's rules: retry forever, honest status. Every saved network counts as proven here; T-010 adds the password rule.
- Design: `.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md` § T-009.
- Project: `PLAN.md` § WiFi that recovers by itself (A); bench repro in § A's history (`PLAN.md` Log, 2026-12-06).
- **After T-008:** consumes `wifi_reconnect.hpp`.

## Contract (pinned — do not change)

- **From T-008:** `wifi_reconnect.hpp` exactly as T-008's Contract states, and its carry-out rules (stop the timer before any step but `None`; `Connect`, `Disconnect` and `Scan` make their call, then start the timer, as `Wait` does; a failed call feeds `OnConnectCallFailed()` / `OnDisconnectCallFailed()`, and a scan that fails to start feeds `OnScanDone()`; chained actions carried out the same way). T-008's Contract was amended on 2026-12-07 (Jeff) to give `Disconnect` and `Scan` their timers.
- **`uiQueue` messages, unchanged in type and payload:** `WIFI_CONNECTING` (no payload), `WIFI_CONNECTED` (the gateway's IPv4 as a `malloc`'d string), `WIFI_DISCONNECTED` (no payload), `SSID_DETECTED` (a `malloc`'d SSID), `WIFI_SCAN_COMPLETED` (no payload). Their meaning sharpens: `WIFI_CONNECTING` is sent on entering `Connecting`, not per attempt.
- **`wifiQueue` messages `SCAN_START` and `CONNECT`** (payload `"ssid:password"`) are unchanged here; T-010 changes `CONNECT`.
- **Queue message ownership:** the producer `malloc`s and frees on a failed send; the consumer frees.
- **The LVGL lock:** every LVGL call outside `lvglTask` holds `xGuiSemaphore`. The controller task makes none.
- **`sdkconfig`** is unchanged (the event task keeps its 2,304-byte stack).
- **Produces** (T-010 and T-011 rely on these):
  - `void WifiController::Init(QueueHandle_t uiQueue)`: creates the controller's queue and timer, registers the event handlers, starts WiFi. Same signature as today.
  - `static void WifiController::TaskEntry(void *arg)`: the controller task's body; `app_main` creates the task.
  - `void WifiController::Scan()` and `void WifiController::Connect(const std::string &ssid, const std::string &password, bool proven)`: post to the controller's queue and return at once.
  - `WifiLinkState WifiController::LinkState() const`: an atomic read, safe from any task. The controller task stores the new state before it posts the state message.
  - `isWifiConnected` is gone: every reader uses `wifiController.LinkState() == WifiLinkState::Connected`.

## Notes from T-008's review (2026-12-07)

- **Bench these, and record each result:**
  - What `esp_wifi_disconnect()` returns on an idle station, and whether it posts `WIFI_EVENT_STA_DISCONNECTED`.
  - What `esp_wifi_connect()` does while joined.
  - The ways `esp_wifi_scan_start()` fails.

  Since T-008's guard timers, a missing event costs 5 s (a disconnect) or 15 s (a scan), not a reboot. These results say how often a guard would fire.
- **Capture the timer token when the timer starts.** If the timer's ID is updated later (`vTimerSetTimerID`), the lower-priority timer service can post the new token for an old expiry, which would abandon a fresh attempt at once.
- **The scan's guard.** When the timer fires with the `Scan` action's token while that scan is still in flight (no `SCAN_DONE` yet), the rules have moved on. Call `esp_wifi_scan_stop()` and post `WIFI_SCAN_COMPLETED`, so the spinner stops. A `SCAN_DONE` that comes after that frees its records (`esp_wifi_clear_ap_list()`) without posting them.
- **Apply the network config right before each `esp_wifi_connect()`.** A press's `Connect` can come after a `Disconnect` or a scan.
- **Take the gateway from every got IP.** A DHCP renewal while `Connected` returns `None` with no `stateChanged`.

## Task

1. **The controller** (`main/wifi_controller/`):
   - **Queue:** created in `Init`, 16 items. An item is a plain struct with no heap fields: a type, `reason`, the gateway (`uint32_t`, `esp_ip4_addr_t.addr`), a timer token, `char ssid[33]`, `char password[65]`, `bool proven`.
   - **Event handler:** copies `WIFI_EVENT_STA_CONNECTED`, `WIFI_EVENT_STA_DISCONNECTED` (`reason`), `WIFI_EVENT_SCAN_DONE`, `IP_EVENT_STA_GOT_IP` (`ip_info.gw.addr`) and `IP_EVENT_STA_LOST_IP` into an item and sends it with a 0-tick timeout. A failed send is logged with `ESP_LOGE`. The handler does nothing else.
   - **Timer:** one FreeRTOS one-shot timer. Starting it sets the token as the timer ID (`vTimerSetTimerID`) and the period with `xTimerChangePeriod`. The callback posts a timer item carrying `pvTimerGetTimerID`'s token, with a 0-tick timeout. Timer commands use a `pdMS_TO_TICKS(100)` timeout and log a failure.
   - **Task loop** (`TaskEntry`): receives an item, feeds the matching `WifiReconnect` call, and carries out the returned action by T-008's rules. It logs `Wifi Controller Task Stack HWM: %d` when the high-water mark is under 500, like `wifiTask`.
     - `stateChanged`: store the state in the atomic, then post `WIFI_CONNECTING`, `WIFI_CONNECTED` (with the last got-IP's gateway formatted by `esp_ip4addr_ntoa`) or `WIFI_DISCONNECTED`.
     - `STA_CONNECTED` items are logged only; `OnGotIp` decides `Connected`.
   - **Connect command:** stashes the credentials and feeds `Start(proven)`. The next `Connect` step calls `esp_wifi_set_config` with them before `esp_wifi_connect()`, once per command; retries reuse the config, since `esp_wifi_set_config` writes flash. The config keeps today's `threshold.authmode = WIFI_AUTH_WPA_PSK`.
   - **Scan:** `esp_wifi_scan_start(NULL, false)`. On `SCAN_DONE`:
     - Read `esp_wifi_scan_get_ap_num` and cap it at 20. Fetch that many records into a heap buffer and loop over the number actually fetched.
     - Skip records whose `authmode` is below `WIFI_AUTH_WPA_PSK` (today's `< 2`).
     - Post `SSID_DETECTED` for each kept record, then `WIFI_SCAN_COMPLETED`, free the buffer, and feed `OnScanDone()`.
     - If the buffer can't be allocated, call `esp_wifi_clear_ap_list()` and post only `WIFI_SCAN_COMPLETED`.
     - If `esp_wifi_scan_start` fails, post `WIFI_SCAN_COMPLETED` and feed `OnScanDone()`, so the spinner stops.
   - **Reason codes:** `static_assert` that each `WifiReason` constant equals its `wifi_err_reason_t` value (`WIFI_REASON_4WAY_HANDSHAKE_TIMEOUT`, `_BEACON_TIMEOUT`, `_NO_AP_FOUND`, `_AUTH_FAIL`, `_HANDSHAKE_TIMEOUT`, `_NO_AP_FOUND_W_COMPATIBLE_SECURITY`, `_NO_AP_FOUND_IN_AUTHMODE_THRESHOLD`, `_NO_AP_FOUND_IN_RSSI_THRESHOLD`).
   - **Removed:** `Disconnect()`, `GetRetries()`, `IncrementRetries()`, the public `OnConnected/OnConnecting/OnDisconnected`, `retryCount`, and the `connected` / `intentionalDisconnect` statics.
   - **Logs:** each attempt, failure (with reason) and wait. Never the password (its length, as today, is fine).
   - Ignore `passwordRefused` and `markProven` here: with every network proven they never occur. T-010 handles them.
2. **`main.cpp`:**
   - `app_main` creates the task right after `wifiController.Init(uiQueue)`: `xTaskCreate(&WifiController::TaskEntry, "wifiControllerTask", 4096, NULL, 9, NULL)`.
   - `isWifiConnected` is removed. `postPanicStateCheck`, `sendScriptToQueue`, `onPanicStop` and `onSyncScripts` test `wifiController.LinkState() == WifiLinkState::Connected`.
   - `uiUpdateTask`'s `WIFI_*` cases keep their colors and stop writing a flag. `WIFI_CONNECTED` still calls `httpClient.SetGateway` and posts a panic-state check.
   - `wifiTask`: `SCAN_START` calls `wifiController.Scan()`. `CONNECT` saves the credentials as today, then calls `wifiController.Connect(ssid, pass, true)`.
   - Messages are unchanged ("Not connected to wifi"); T-011 rewrites them.
3. **Docs:**
   - CLAUDE.md § Architecture:
     - the `app_main` task list gains `wifiControllerTask` (4096, 9);
     - the `wifi_controller/` row describes the task, the queue and T-008's rules;
     - a rule under § Rules that keep it working: only `wifiControllerTask` calls `esp_wifi_*` after `Init`, and everything else calls `Scan()` or `Connect()`, which post;
     - amber means not connected.
   - Create `.docs/qa/server-connection.md` (preconditions: phone hotspot on 2.4 GHz, `./idf.sh -p <port> monitor --timestamps`, re-enter the saved WiFi afterwards), with the design's § QA cases 1–4 and 6–9 and their expected results. Case 3 is marked native-tested (T-008), bench optional; case 4 expects "Not connected to wifi" until T-011.

## Acceptance criteria

- [ ] `./idf.sh build` passes, and `git status --porcelain` is clean afterwards.
- [ ] `scripts/native-tests.sh` and `scripts/check-native-purity.sh` pass.
- [ ] The event handler only copies and sends (no `esp_wifi_*` call, no `uiQueue` send, no blocking).
- [ ] No new `portMAX_DELAY` (CLAUDE.md's count of 15 holds).
- [ ] **Bench (Jeff), design § QA case 1, boot before the access point:** green within about 15 s of the hotspot returning, with no press.
- [ ] **Bench, case 2, long drop:** amber within a few seconds of the drop, green within about 15 s of the return.
- [ ] **Bench, case 4, a press while amber:** "Not connected to wifi" at once, and the log shows no `Sending script command`.
- [ ] **Bench, case 6, scan while connected:** the list fills and the button stays green; a script press right after works.
- [ ] **Bench, case 7, scan while amber:** the list fills; it rejoins when the hotspot returns.
- [ ] **Bench, case 8, ten-minute outage:** rejoins within about 15 s of the return, with no `Wifi Controller Task Stack HWM` warning, and the waits in the log settle at 10 s.
- [ ] **Bench, case 9, proven across a reboot:** Connect, reboot with the hotspot off, amber and retrying, green when it returns.
- [ ] The panic-state polls pause while amber and resume on rejoin. During case 2's outage, at most one `Panic state check failed` appears (a check already in flight at the drop).
- [ ] CLAUDE.md and `.docs/qa/server-connection.md` updated.

## Out of scope

- The password rule, the `wifiProven` key, the boot and Connect paths, the credentials format (T-010).
- Message wording, refusals at dequeue, the sync save (T-011).
- Power save, roaming, the strongest access point.
- `sdkconfig` changes.

## Verification

- `./idf.sh build`, `git status --porcelain`, `scripts/native-tests.sh`, `scripts/check-native-purity.sh`, `scripts/check-format.sh origin/develop HEAD`.
- `grep -c portMAX_DELAY main/main.cpp` and the controller's sources.
- The bench cases above with `./idf.sh -p <port> monitor --timestamps` (BOOT+RESET to flash, RESET to boot), recording the drop, return and green times.

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [ ] Branch `feature/T-009-wifi-controller-task` off `develop` at `083b11c`
- [ ] The controller (`main/wifi_controller/`): queue, event handler, timer, task loop carrying out T-008's actions, scan, Connect command, reason `static_assert`s; the old API removed
- [ ] `main.cpp`: `wifiControllerTask` created after `Init`; `LinkState()` replaces `isWifiConnected`; `Scan()` and `Connect(ssid, pass, true)`
- [ ] `./idf.sh build` and `git status --porcelain`; native tests; purity; clang-format; the `portMAX_DELAY` count
- [ ] CLAUDE.md § Architecture; `.docs/qa/server-connection.md` (design § QA cases 1–4 and 6–9)
- [ ] Bench (Jeff): cases 1, 2, 4, 6, 7, 8 and 9, and the panic-poll criterion, with drop, return and green times
- [ ] Bench: the three ESP-IDF behaviors from T-008's review, recorded
- [ ] Final review (fresh reviewer, Opus) and its fixes
- [ ] On GitHub: the PR's four checks green; merged
- [ ] Done (on `develop` after the merge, as for T-007 and T-008): task file to `completed/`, `PLAN.md` checkbox, Status and Log
