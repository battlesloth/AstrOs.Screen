# T-011: Name the cause when a press fails, and keep the buttons when a sync fails

<!-- File: .docs/tasks/completed/T-011-failure-messages.md. Branch: feature/T-011-failure-messages. PR title: "T-011: Name the cause when a press fails, and keep the buttons when a sync fails".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

Every failure shows the same "Failed to send script command", whether WiFi is down, the IP is wrong, the Server is off or it timed out. That makes WiFi trouble read as Server trouble. The script and sync handlers can also post two modals for one request (Backlog, "Double modals"). And a sync that fails with any body (a wrong key's 401 sends "Unauthorized") is saved as `scripts.json`: every button reads "None", even after a reboot. Jeff, 2026-12-07: fix that in this project.
- Design: `.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md` § T-011 (the table and the rules under it).
- Project: `PLAN.md` § WiFi that recovers by itself (A).
- **After T-009:** reads `wifiController.LinkState()`. Independent of T-010.

## Contract (pinned — do not change)

- **The Server HTTP contract:** the same requests, headers and timeouts (`GET /api/remotecontrolsync`, `GET /api/remotecontrol?id=…`, `POST /api/panicStop`, `POST /api/panicClear`, `GET /api/panicState`, `x-token`).
- **From T-008:** `WifiLinkState` (`wifi_reconnect.hpp`).
- **From T-009:** `WifiLinkState WifiController::LinkState() const`.
- **Adds to T-009's `WifiController`** (Jeff, 2026-12-08: fold in T-009's review note below): `uint32_t WifiController::Gateway() const`, the last got IP's gateway as `esp_ip4_addr_t.addr`. It's safe from any task, and stored before `LinkState()`, so a reader that sees `Connected` sees that join's gateway. `WIFI_CONNECTED` keeps its payload (the gateway as text).
- **From T-007:** `PanicSlot`, and CLAUDE.md's Panic button rule: one wake-up, the last tap wins.
- **`std::string panicFailureMessage(const char *action, int status)`:** moves into the lib below with its signature and texts unchanged.
- **`SCRIPTS_RECEIVED`** keeps its payload (the body, `malloc`'d by `sendToUiQueue`).
- **Queue message ownership** and the LVGL lock, as in CLAUDE.md.
- **Produces:** `lib_native/AstrOsRequestMessages/include/request_messages.hpp`:

```cpp
enum class RequestKind { Script, Sync, PanicStop, ClearPanic };
enum class RequestOutcome { Sent, CouldNotConnect, NoReply, OtherError };

// The modal for a press or dequeue refused because WiFi isn't connected; "" when state is Connected.
std::string refusedMessage(RequestKind kind, WifiLinkState state);
// The modal after esp_http_client_perform() returned.
std::string resultMessage(RequestKind kind, RequestOutcome outcome, int status, WifiLinkState stateAfter,
                          const std::string &ip);
// True only for Sent with a 2xx status.
bool shouldSaveSync(RequestOutcome outcome, int status);
std::string panicFailureMessage(const char *action, int status);
```

## Notes from T-009's review (2026-12-07)

- **`LinkState()` can read `Connected` before `httpClient` has the gateway.** The controller stores the state, then posts `WIFI_CONNECTED`, and `uiUpdateTask` calls `SetGateway`. A press or poll in that window (milliseconds) goes to the old gateway, or to an empty one on the first join in Server-as-access-point mode. If the `WIFI_CONNECTED` post itself is dropped (`uiQueue` full for 500 ms), the gateway never arrives. Since this task has `httpClient` read `LinkState()`, a `WifiController::Gateway()` accessor (an atomic `uint32_t`, stored with the state) would close both.
- **Jeff, 2026-12-08: fold it into T-011** (Contract, and Task step 3's first bullet). It also keeps a press in that window from reading `Can't reach the Server at ` with no IP.

## Task

1. **The lib** `lib_native/AstrOsRequestMessages/` (`include/`, `src/`, `CMakeLists.txt` requiring `AstrOsWifiReconnect`, `README.md`). The exact texts, where `<ip>` is the `ip` argument:
   - **`refusedMessage`:**
     - Script and Sync: `Connecting` gives `WiFi is reconnecting. Try again in a moment`; `Off` gives `Not connected to WiFi`.
     - PanicStop: `Panic Stop NOT sent: WiFi is reconnecting` / `Panic Stop NOT sent: not connected to WiFi`.
     - ClearPanic: `Clear Panic NOT sent: WiFi is reconnecting` / `Clear Panic NOT sent: not connected to WiFi`.
     - `Connected` gives `""`.
   - **`resultMessage`, `Sent`:**
     - 2xx: `Script sent`, `Sync Complete`, `Panic stop sent`, `Panic cleared` (today's).
     - Script, 401: `The Server refused the API key (401). Check it on the Server's Utility page`.
     - Script, any other non-2xx status: `Server error <N>`.
     - Sync: the Script text with its first letter lowercased, after `Sync failed: `.
     - PanicStop and ClearPanic, non-2xx: `panicFailureMessage("Panic stop", status)` / `panicFailureMessage("Clear panic", status)`.
   - **`resultMessage`, `CouldNotConnect` with `stateAfter == Connected`:**
     - Script: `Can't reach the Server at <ip>`.
     - Sync: `Sync failed: can't reach the Server at <ip>`.
     - PanicStop: `Panic Stop NOT sent: can't reach the Server at <ip>`; ClearPanic likewise.
   - **`resultMessage`, `NoReply` with `stateAfter == Connected`:**
     - Script: `The Server at <ip> didn't answer`.
     - Sync: `Sync failed: the Server at <ip> didn't answer`.
     - PanicStop: `Panic Stop may not have arrived: the Server at <ip> didn't answer`; ClearPanic likewise.
   - **`resultMessage`, `CouldNotConnect` or `NoReply` with WiFi no longer `Connected`:**
     - Script: `Script NOT sent: WiFi dropped` / `WiFi dropped: the script may not have arrived`.
     - Sync: `Sync failed: WiFi dropped` for both outcomes. A sync carries no command, so "may not have arrived" says nothing.
     - PanicStop: `Panic Stop NOT sent: WiFi dropped` / `WiFi dropped: Panic Stop may not have arrived`; ClearPanic likewise.
   - **`resultMessage`, `OtherError`:** `Failed to send script command`, `Failed to send sync request`, `Failed to send panic stop command`, `Failed to send clear panic command`.
   - **`shouldSaveSync`:** `Sent` with 200–299 only.
   - **Non-2xx means anything outside 200–299,** including 3xx (redirects are disabled). *(A planning call: the design's table names "400 up" and is silent on 1xx and 3xx.)*
2. **Tests** (`test/test_native/request_messages_tests.cpp`, suite `RequestMessages`), each seen failing first. Use `ip` `192.168.4.1` throughout:
   - `RefusedWhileConnecting` and `RefusedWhileOff`: every kind's text above.
   - `NotRefusedWhileConnected`: `""` for every kind.
   - `SuccessTexts`: each kind with `Sent`, status 200.
   - `ApiKeyRefused`: Script 401 and Sync 401 give the exact texts. PanicStop 401 equals `panicFailureMessage("Panic stop", 401)`.
   - `ServerError`: Script 500 gives `Server error 500`, Sync 500 gives `Sync failed: server error 500`, and Script 302 gives `Server error 302`.
   - `CantReach` and `NoReply`: each kind, with `stateAfter == Connected`.
   - `WifiDropped`: each kind × both outcomes, with `stateAfter` `Connecting` and `Off`.
   - `OtherErrorFallbacks`: each kind.
   - `SyncSavesOnlyOn2xx`: `shouldSaveSync` is true for (`Sent`, 200) and (`Sent`, 299). It's false for (`Sent`, 199), (`Sent`, 300), (`Sent`, 401), (`Sent`, 500), and for `CouldNotConnect`, `NoReply` and `OtherError` with status 200.
   - `PanicFailureMessageUnchanged`: 401, 404, 423, 500, 503 and 418 give today's texts (copy the expected strings from `astros_http_client.cpp:255-274` before moving it).
3. **The wiring** (`main/wifi_controller/`, `main/httpclient/`):
   - **The gateway from the controller:**
     - `WifiController`'s `gateway` becomes a `std::atomic<uint32_t>`, written by the controller task alone at got IP (before `Carry` stores the state), and read through `Gateway()`.
     - `getDestination()` formats `wifiController.Gateway()` in gateway mode (router mode still uses the configured server IP).
     - `httpClient`'s gateway string and `SetGateway` go, and so does `uiUpdateTask`'s call to it. `uiUpdateTask` still frees `WIFI_CONNECTED`'s payload.
   - **`RequestOutcome classifyHttpError(esp_err_t err)`**, in `astros_http_client.cpp`:
     - `ESP_OK` gives `Sent`;
     - `ESP_ERR_HTTP_CONNECT` gives `CouldNotConnect`;
     - `ESP_ERR_HTTP_EAGAIN`, `ESP_ERR_HTTP_FETCH_HEADER`, `ESP_ERR_HTTP_CONNECTION_CLOSED` and `ESP_ERR_HTTP_WRITE_DATA` give `NoReply`;
     - anything else gives `OtherError`, logged with `esp_err_to_name`.
   - **After each perform:** `SendScriptCommand`, `SendSyncRequest` and `sendPanicPost` read the status, then post exactly one modal: `resultMessage(kind, classifyHttpError(err), status, wifiController.LinkState(), destination)`. A NULL `esp_http_client_init` posts the `OtherError` text.
   - **Sync's body:** `SendSyncRequest` posts `SCRIPTS_RECEIVED` before its modal, only when `shouldSaveSync`.
   - **The event handlers:**
     - `httpScriptHandler` and `httpSyncHandler` post nothing; they only log and copy data.
     - The sync handler's `ON_FINISH` branch stops posting `SCRIPTS_RECEIVED`. It's dead code: `user_data` is always set.
4. **`main.cpp`:**
   - **At press time:** `sendScriptToQueue`, `onSyncScripts` and `onPanicStop` post `refusedMessage(kind, wifiController.LinkState())` when it isn't empty, instead of `sendNotConnectedMessage`, which is removed (fixing its over-read). `onPanicStop`'s kind is ClearPanic while `isPanicked`, else PanicStop.
   - **At dequeue,** in `wifiTask` while `LinkState()` isn't `Connected`:
     - `SCRIPT_COMMAND` and `SYNC_SCRIPTS` post `refusedMessage` and skip.
     - `PANIC_BUTTON` takes the slot (emptying it), posts `refusedMessage` for the taken action's kind, and skips. If the slot held `NONE`, it posts nothing.
     - `PANIC_STATE_CHECK` clears `panicCheckPending` and skips silently.
     - Each payload is freed as today.
5. **QA:**
   - `.docs/qa/server-connection.md`: case 4's expected text becomes `WiFi is reconnecting. Try again in a moment`. Add the design's § QA cases 5 and 14–18.
   - `.docs/qa/panic-stop.md`: the not-sent texts, and any expected texts this changes ("Failed to send panic stop command" for a dead IP becomes `Panic Stop NOT sent: can't reach the Server at <ip>`).
   - `PLAN.md` Backlog: close "Double modals" and "`sendNotConnectedMessage` over-reads".

## Acceptance criteria

- [x] `scripts/native-tests.sh` passes with every `RequestMessages` test, each seen failing first; `scripts/check-native-purity.sh` passes.
- [x] `./idf.sh build` passes, and `git status --porcelain` is clean afterwards.
- [x] No HTTP event handler posts to `uiQueue` (code read), and each request posts exactly one modal.
- [x] `getDestination()` reads `wifiController.Gateway()` in gateway mode, and nothing calls `SetGateway` (code read: `grep -rn SetGateway main/` finds nothing).
- [ ] **Bench (Jeff), design § QA case 4:** a press while amber gives `WiFi is reconnecting. Try again in a moment` at once.
- [ ] **Bench, case 5:** Panic Stop while amber gives `Panic Stop NOT sent: WiFi is reconnecting`.
- [x] **Bench, case 14:** the Server stopped, or a wrong server IP: `Can't reach the Server at <ip>` with the IP it tried.
- [ ] **Bench, case 15:** the Screen pointed at a port that accepts and never replies (`nc -l 80` on the laptop): `The Server at <ip> didn't answer`.
- [ ] **Bench, case 16:** a wrong API key gives the 401 text on a script press and `Sync failed: the Server refused…` on Sync. The buttons keep their names, and still do after a reboot.
- [ ] **Bench, case 17:** cases 14–16 each show exactly one modal.
- [ ] **Bench, case 18:** with a dead server IP and three scripts queued, turn the hotspot off. Once amber, the queued presses each say `WiFi is reconnecting…`, and none fires after the rejoin.
- [ ] **Bench, case 19 (from the final review):** a sync whose body stops short of its `Content-Length` gives `Sync failed: the Server at <ip> didn't answer`, and the buttons keep their names after a reboot.
- [x] **Bench, `panic-stop.md` case 1 (regression):** Panic Stop and Clear Panic still show `Panic stop sent` and `Panic cleared`.
- [x] QA plans and `PLAN.md` Backlog updated.

## Out of scope

- The 2 KB sync limit (a truncated body still parses as a partial sync): Backlog.
- The API key in INFO logs, the `httpClient` string race, `sendToUiQueue`'s `char *` parameter: Backlog (E).
- The full-screen modal covering Panic Stop: project B.
- Any change to request timing, retries or the Server contract.

## Verification

- `scripts/native-tests.sh`, `scripts/check-native-purity.sh`, `./idf.sh build`, `git status --porcelain`, `scripts/check-format.sh origin/develop HEAD`.
- `grep -n sendToUiQueue main/httpclient/astros_http_client.cpp`: no call inside an event handler.
- The bench cases above with `./idf.sh -p <port> monitor --timestamps`; a laptop shell for `nc -l 80` (stop socat first if it holds port 80).

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [x] Quick fix on this branch, its own commit (Jeff, 2026-12-08): close `check-native-purity.sh`'s gaps (`sdkconfig.h`, `soc/`, `hal/`, `lwip/`, `mbedtls/`, `# include`, a grep error passing)
- [x] `lib_native/AstrOsRequestMessages/`: tests first, in slices (refused; success and statuses; can't reach and no reply; WiFi dropped; other error; `shouldSaveSync`; `panicFailureMessage`), each seen failing
- [x] `WifiController::Gateway()`, and `getDestination()` reading it; `SetGateway` removed
- [x] `main/httpclient/`: `classifyHttpError`, one modal after each perform, sync saves only on 2xx, the handlers post nothing
- [x] `main.cpp`: `refusedMessage` at press time and at dequeue; `sendNotConnectedMessage` removed
- [x] Checks: native tests, purity, `./idf.sh build`, clean `git status`, `check-format.sh`, the `sendToUiQueue` and `SetGateway` greps (2026-12-08: 77/77 native, 12 in `RequestMessages`; 49/49 script tests; build exit 0, tree clean; format clean; no `SetGateway`; no `sendToUiQueue` in a handler)
- [x] Docs: `server-connection.md` (case 4, cases 5 and 14–18), `panic-stop.md`, `lib_native/README.md`, CLAUDE.md (`httpclient/` row, the gateway), `PLAN.md` Backlog
- [x] Fresh review of the whole branch (Opus) and its fix
- [x] Bench (Jeff, 2026-12-08): accepted as passing after `panic-stop.md` case 1, case 14 and a 401 on Panic Stop; cases 4, 5, 15, 16, 18 and 19 not run (see **Bench**)
- [x] On GitHub: the PR's four checks green; merged (PR #9, merged as `c1d2e9c`, 2026-12-08)
- [x] Done (on `develop` after the merge): task file to `completed/`, `PLAN.md` checkbox, Status and Log

**Rulings** (builder decisions the task leaves open):
- **The purity fix anchors the directive to its line:** a commented-out `// #include <esp_…>` no longer trips it; the preprocessor reads directives only at line start. Cost if wrong: a `/* */` block hiding an include at line start still trips it (conservative).
- **`panicFailureMessage` moved in the lib's commit,** so every commit links with one definition. Cost if wrong: none.
- **Extra boundary cases inside the named tests:** Script 299 and a 204 after a drop succeed; 199 and Sync 300 are errors; `OtherError` ignores WiFi being Off. They pin "outside 200–299" and that `Sent`/`OtherError` ignore `stateAfter`.
- **`httpScriptHandler` and `httpPanicHandler` became one `httpLogHandler`:** without its posts the script handler was the panic one. Cost if wrong: a name.
- **The sync handler's no-`user_data` branch went with its `ON_FINISH` post:** its `calloc`'d buffer only fed that dead post. Cost if wrong: a future caller without `user_data` would crash (`SendSyncRequest` is the only caller).
- **The `esp_tls` last-error logging and two unused includes went:** `classifyHttpError` logs every failure's name. Cost if wrong: one fewer TLS diagnostic on a plain-HTTP client.
- **One helper, `refuseUnlessConnected(kind)`,** serves the three press sites and the three dequeue sites.
- **`panic-stop.md` cases 9 and 17 brought up to T-009** (amber while retrying, no "gives up after five tries"): their refusal texts depend on amber or red. Docs only.
- **A sync body cut short of its `Content-Length` counts as `NoReply`** (from the final review): the wiring in `SendSyncRequest`, not a new lib function, so the Contract's header is unchanged, and only when a length was declared (ESP-IDF stores "none" as -1). Cost if wrong: one commit to revert if Jeff prefers it Backlogged.

**Results** (before the bench):
- `scripts/native-tests.sh` 77/77 (12 new `RequestMessages` tests, each seen failing against stubs first); script unittests 49/49 (6 new purity tests, 11 failing cases seen first); purity OK; `check-format.sh origin/develop HEAD` clean.
- `./idf.sh build` passes with no new warnings; `main.bin` 1,787,168 bytes (T-010: 1,786,816), 15% free; `git status` clean afterwards.
- Code reads: no `sendToUiQueue` inside an HTTP event handler; `grep -rn SetGateway main/` finds nothing.
- ESP-IDF 5.2.2's source, read for the mapping: a blocking client's header timeout returns `ESP_ERR_HTTP_EAGAIN` (case 15's log), a FIN before the reply `CONNECTION_CLOSED`, and a body read that stops short still returns `ESP_OK` (the final review's fix).

**Final review** (a fresh reviewer, on Opus; "with fixes", no Critical, one Important):
- **Fixed:** a 200 whose body stopped short (a timeout or a close mid-body) was saved, since `esp_http_client_perform()` returns `ESP_OK`: every button "None", the 401 symptom again. `SendSyncRequest` now passes it as `NoReply` (`Sync failed: the Server at <ip> didn't answer`). Bench case 19 reproduces it with a laptop server that sends `Content-Length: 1000` and 11 bytes.
- **To the Backlog:** an SD save failure's modal overwritten by `Sync Complete` (pre-existing); `LoadScript`'s unchecked `valuestring` (pre-existing), under the script-parsing item.
- **Deferred minors:** a sync refused at dequeue logs nothing (script logs INFO, panic WARN); `httpSyncHandler` has no `user_data` null check; the purity pattern misses `esp32s3/`, `rom/`, `xtensa/`, `lv_conf.h` and `#include_next` (the host build fails on them anyway); the lib README links this file's `completed/` path, which exists once it moves.
- **Declined to judge, ruled:** each predates T-011 or is as designed: the 2 KB limit, the API key logs and the string race (Backlog); the full-screen modal (B); a 2xx with an empty or chunked body shows `Sync Complete` with nothing saved (the Server sends `Content-Length`); a press or a modal dropped on a full queue; a panic-state check after a panic POST across a drop (2 s, silent); `SetApiKey` before `Init`; the beacon-timeout limit (documented).

**Bench** (2026-12-08, `1.0.0-dev.142` = `ca88817`, router mode against the laptop's Server; walk page generated from the two QA plans; Jeff: "looks good. pass the QA"):
- **`panic-stop.md` case 1, pass:** `Sending panic stop`, `URL: http://192.168.40.92/api/panicStop, STATUS: 200` 30 ms later, then `Server panic state: panicked`; the Server logged `panic stop`. Clear Panic: `/api/panicClear`, `STATUS: 200`, then `Server panic state: clear`. Three more panic and clear rounds later gave the same.
- **Case 14, pass, with Panic Stop for step 3:** with Server IP `192.168.40.9` (nothing there), a script press failed 5.02 s later with `HTTP request failed: ESP_ERR_HTTP_CONNECT` on `http://192.168.40.9/…`, and Panic Stop the same after 5.02 s. With the IP back and the laptop's Server stopped, two Panic Stops failed in 30 ms each (refused at once). Step 2's Sync not run.
- **A wrong API key on Panic Stop** (`panic-stop.md` case 4's path): `STATUS: 401`, one modal; the next press, key restored, `STATUS: 200`.
- **One modal per press (case 17, partly):** 16 presses (`Sending …`), 16 `Received UI message: 8`, across successes, connect failures and the 401. Case 15's no-reply path not seen.
- No reboot, and no `HTTP request failed` other than `ESP_ERR_HTTP_CONNECT`. With socat stopped afterwards, the panic-state polls failed quietly (`Panic state check failed: ESP_ERR_HTTP_CONNECT`, no modal).
- **Not run:** case 4 and 5 (refusals while amber or red), 15 (no reply), 16 (a 401 on a script and on Sync, the buttons kept across a reboot), 18 (dropped while queued) and 19 (a sync cut off mid-body). Their logic is pinned by the `RequestMessages` tests; their wiring (the refusal call sites, `shouldSaveSync` and the cut-off check in `SendSyncRequest`) has only the code read and the final review.
