# AstrOs.Screen: WiFi that recovers by itself, and failure messages that name the cause (design)

Status: approved by Jeff · 2026-12-07 · project A (`PLAN.md` § Planned projects, A)

## Intent and why

The Screen sometimes can't reach AstrOs.Server, and the operator can't tell why. The bench (2026-12-06, `1.0.0-dev.82`) confirmed the main cause: `WifiController` retries a dropped connection five times back to back (about 12 s), then gives up for good. Only Connect in settings or a reboot brings it back. The five retries are a budget for the whole power-on, not for each drop (`retryCount` resets only in `Connect()`). Booting while the access point is down gives up at 16.4 s, so in gateway mode the droid's Pi must have its access point up within 16 s of the Screen powering on.

Two more things make WiFi trouble look like Server trouble:
- While reconnecting (amber), the Screen still counts as connected. Presses are sent, wait out the timeout and fail; the panic-state polls fail quietly.
- Every failure (WiFi down, wrong IP, Server off, timeout) shows the same "Failed to send script command".

The first RC (T-004) waits for this project (Jeff, 2026-12-05).

The project also brings native unit tests to the Screen, as AstrOs.ESP has them: "we should have native tests in this project where possible" (Jeff, 2026-12-07). The reconnect rules are their first real user.

## Goals

1. The Screen rejoins a network that has worked before by itself, however long the outage, within about 15 s of the access point returning. That includes powering on before the access point.
2. The WiFi button tells the truth: green only with an IP address, amber while trying, red only when it has stopped trying.
3. A press while not connected is refused at once, saying why.
4. A failed request says what failed: WiFi, reaching the Server at a given IP, the Server not answering, or the Server's status.
5. A wrong password typed into settings is reported as one, not retried forever.
6. A failed sync leaves the buttons as they were.
7. Pure firmware logic has native unit tests that run in seconds, locally and on every PR.

## Non-goals

- Roaming, or picking the strongest access point (router mode joins the first match).
- WiFi power save (`WIFI_PS_MIN_MODEM`, an unproven suspect).
- The `httpClient` string race, the 2 KB sync limit, the API key in the logs, the dropped-panic modal. They stay in the Backlog.
- Writing down the Screen↔Server HTTP contract (Backlog). No request changes here.
- Measuring how long the Pi takes to bring up its access point: retrying forever makes it moot.
- Moving existing logic into `lib_native/` beyond what these tasks touch. Script JSON parsing (cJSON) is a later candidate.

## Anti-goals

- Any state the Screen reaches by itself in which it stops trying a network that has worked. Only "no saved network" and "an unproven password was refused" stop it.
- Blocking or slowing ESP-IDF's event loop.
- Dropping a working connection to scan.
- A slower Panic Stop while connected.
- Pure code that quietly grows an ESP-IDF dependency, so its tests stop building (the purity guard catches it).

## Constraints

- Contracts unchanged: the Server HTTP contract, the partition table, the existing NVS keys, the release artifact names, the LVGL lock rule, queue message ownership, the Panic button's slot rule (CLAUDE.md § Rules that keep it working).
- The one NVS change is additive: a new key, approved by Jeff on 2026-12-06 (§ T-010).
- No change to SquareLine's generated UI (`main/ui/`). Colors and modals change from `main.cpp`, under `xGuiSemaphore`, as today.
- ESP-IDF 5.2.2, `sdkconfig` unchanged. The event task keeps its 2,304-byte stack; nothing new runs on it beyond a queue send.
- `./idf.sh` stays the one firmware build path. The native tests are a separate host build.
- A new required PR check means a new branch-protection rule (CLAUDE.md § Branching): Jeff adds it.
- Screens in the field get this over USB (no OTA yet).

## Approaches considered

**Reconnect policy.** Jeff's pick: 1.
1. **Retry forever with short waits: 1, 2, 4, 8 s, then every 10 s; start over after each join.** Chosen by Jeff. Rejoins within about 15 s of the access point returning (a 10 s wait, a ~2.4 s scan, the join). The radio scans about 20% of the time while the network is gone.
2. Retry forever with waits up to 60 s. Less radio time, but a Pi that boots after the Screen could mean a minute's wait.
3. Keep the five-retry budget, refill it on each join, add a Retry button on red. Powering on before the Pi still needs a tap.

**A wrong password.** Jeff's pick: 1.
1. **Stop only after a Connect press.** A password refused right after Connect stops with red and "check the password"; drops retry forever whatever the reason. Chosen by Jeff.
2. Never stop: amber forever.
3. Stop on any refusal, at boot too: one weak-signal handshake at boot strands the Screen again.

**Telling at boot whether the saved password is good.** Jeff's pick: 1. WPA2 never says "wrong password": the access point stops answering mid-handshake, exactly as a lost packet looks.
1. **Remember whether the saved password has ever worked: a one-byte "proven" key in NVS.** Chosen by Jeff, approving the new key.
2. Never keep a refused password (put the previous network back). Misses a password typed while out of range; settings show the old network after a reboot.
3. Guess from signal strength (the disconnect event carries `rssi`). A guessed threshold, and a wrong guess strands a good password.

**Who owns the WiFi state.** My call, after Jeff said "write it up".
- A. A timer and a lock inside `WifiController`. Three tasks would touch the state (the event loop, the timer service, `wifiTask`), and a Scan during a retry becomes a locking puzzle.
- B. Everything on ESP-IDF's event loop. No new task, but its stack is 2,304 bytes, and the NVS write and the scan list would run there.
- **C. `WifiController` gets its own task and queue.** Chosen: one task owns the state, so no locks; it never waits behind an HTTP request; it's the task-and-queue pattern `main.cpp` already uses. About 4 KB of RAM.
- Ruled out: forwarding WiFi events to `wifiTask`. An attempt could wait up to 10 s behind a sync, and a full `wifiQueue` could drop the disconnect event, stranding the Screen again.

**Native tests.** Jeff: yes, like AstrOs.ESP's (2026-12-07). How, my call:
- **1. AstrOs.ESP's framework and layout, run by a host CMake project.** Chosen. googletest, pure libs in `lib_native/`, tests in `test/test_native/`, a purity guard, as in ESP. Tests can be read and written the same way in both repos. No second build tool: cmake and g++ are on every Linux host and CI runner.
- 2. A PlatformIO `[env:test]`, exactly as ESP does it (`pio test -e test`). The same command in both repos, but it brings PlatformIO into a repo whose one build path is `./idf.sh` (T-001), and CI has to install and cache it.
- 3. ESP-IDF's own `linux` target with Unity. The vendor's way, but a preview in 5.2, slower (it runs through the container), and unlike ESP's googletest.

## The design

Five tasks, in order: T-007 native tests, T-008 the reconnect rules, T-009 the controller task, T-010 the password rule, T-011 the messages (§ Order).

### T-007: native unit tests

**Layout (as in AstrOs.ESP):**
- PURE libs live in `lib_native/<Lib>/`, with `include/` (and `src/` when needed) and a `README` stating the purity rule.
- PURE means standard C++ only. No includes matching `freertos/`, `esp_`, `driver/`, `nvs_`, `sdmmc_`, `lvgl` or `cJSON`: ESP's list plus LVGL and cJSON, which the host build doesn't have.
- Tests live in `test/test_native/<lib>_tests.cpp`, with a shared `test_main.cpp`.

**Two builds of the same sources:**
- **Firmware:** each `lib_native/<Lib>` is also an ESP-IDF component, found through `EXTRA_COMPONENT_DIRS` in the root `CMakeLists.txt`. `main` requires the ones it uses.
- **Native:** a plain CMake project under `test/` compiles the `lib_native` sources with googletest. googletest comes through `FetchContent`, pinned to a release by URL and SHA-256. It runs with the host's g++ and cmake.
- One script (for example `scripts/native-tests.sh`) configures, builds and runs the tests into a gitignored build directory. The same command runs locally and in CI.
- The host compiles with the same C++ standard as ESP-IDF 5.2.2's firmware build, so code that passes natively also builds on the target.

**CI:**
- A new job in `pr-validation.yml`, `name: Native unit tests`: the purity guard (a grep over `lib_native/`, as in ESP's `native-purity` job), then the script.
- *(My call: one job, where ESP has two, so there's one new branch-protection rule.)*
- Jeff adds that rule on `main`, `develop` and `release/*` after the PR's first run (GitHub only offers checks it has seen).

**The first lib:** `PanicSlot` moves from `main/utility/panic_slot.hpp` to `lib_native/AstrOsPanicSlot/`, unchanged, and gets tests:
- a tap on an empty slot asks for a wake-up, and a second tap doesn't;
- the last tap wins (Stop then Clear: `Take` gives Clear);
- `Take` empties the slot, and so does `Cancel`.

The firmware's behavior doesn't change; only an include path does.

**Docs:**
- CLAUDE.md:
  - the required checks go from three to four;
  - the TDD paragraph says pure logic goes in `lib_native/` with native tests, like AstrOs.ESP (Jeff, 2026-12-07);
  - a short "adding a PURE lib" recipe, adapted from ESP's;
  - "Things that are not in the repo" loses its tests line.
- `PLAN.md` closes the Backlog's "host test target" item.

### T-008: the reconnect rules, pure, with native tests

`lib_native/AstrOsWifiReconnect/` holds every decision of T-009 and T-010 that doesn't need ESP-IDF: events in, actions out, so a test can drive it. T-009 and T-010 then only wire it up. It's compiled into the firmware but unused until T-009.

It covers, each pinned by tests:
- the waits (1, 2, 4, 8, then 10 s), the reset on got IP, an immediate first attempt after start or Connect, and a 1 s wait for the first retry after a drop;
- the 30 s abandon;
- ignoring the disconnect events it asked for, and carrying on when one of those, or a scan done, never comes (5 s, 15 s; amended 2026-12-07, Jeff);
- lost IP while connected or while connecting;
- the scan pause and resume;
- the password rule: the reasons that count, the count of two, proven versus unproven, and the reset on a new start;
- the states (`Off`, `Connecting`, `Connected`) and when one changes, so the controller reports only changes.

Two things the tests must show, because the bench can't:
- Repeated short drops that rejoin each time never use anything up. That was the old bug, and seeing it on the bench needs RF shielding.
- A proven network never reaches `Off` by itself, whatever the reasons and however many failures.

The reason codes are the lib's own constants, with ESP-IDF's numbers. The controller (T-009) `static_assert`s that they match `wifi_err_reason_t`. The interface is the builder's.

### T-009: the WiFi controller task retries forever

**Its own task.** `WifiController` starts a FreeRTOS task with its own queue. Everything that changes WiFi state reaches it as a message, in order:
- From the ESP-IDF event handler: station connected; disconnected (with `reason` and `rssi`); got IP (with the gateway); lost IP; scan done. The handler only copies the event into the queue with a zero timeout, and logs if the queue is full. It calls nothing else.
- From a one-shot timer: retry now, abandon the attempt, or carry on when an expected event never came (below). The timer callback only posts.
- From `wifiTask`: Scan, and Connect.

The task feeds each message to T-008's rules and carries out the action: `esp_wifi_connect()`, `esp_wifi_disconnect()`, start the timer, scan, or report a state change.

**States:**
- `Off`: nothing saved, or stopped (red).
- `Connecting`: an attempt in flight, or waiting to retry (amber).
- `Connected`: has an IP address (green).

The controller tells `uiQueue` only on a state change (`WIFI_CONNECTING`, `WIFI_CONNECTED` with the gateway, `WIFI_DISCONNECTED`), never per attempt, so `uiQueue` doesn't fill with repeats.

**Attempts and waits:**
- An attempt is `esp_wifi_connect()`. Its outcome is got IP (success) or disconnected (failure).
- An attempt with no outcome after 30 s is abandoned: the controller disconnects and counts it as a failure. That covers an access point that associates but never hands out an address. *(My call: 30 s.)*
- After a failure the controller waits, then tries again: 1, 2, 4, 8 s, then 10 s every time after. The wait starts at the failure.
- Got IP resets the waits.
- The first attempt after boot, after a Connect press or after a scan goes at once. The first retry after a drop waits 1 s.
- `esp_wifi_connect()` returning an error counts as a failed attempt: no event will come, so the next wait starts anyway.

**Disconnects the controller asked for** (a Scan or Connect during an attempt, Connect while joined, the 30 s abandon, lost IP while joined): the disconnect event that follows is expected and is never counted as a failure. If `esp_wifi_disconnect()` reports there was nothing to disconnect, no event comes, so the controller doesn't wait for one. If the event never comes anyway, the controller carries on after 5 s as if it had. *(Amended 2026-12-07, Jeff, from T-008's final review: a lost event must not strand the Screen.)*

**Lost IP** (`IP_EVENT_STA_LOST_IP`): while `Connected` and still associated (a lapsed DHCP lease), the controller disconnects and rejoins through the normal retries. While `Connecting` it's ignored: ESP-IDF sends it about 120 s after any drop.

**Scan:**
- While `Connected`: scan without disconnecting (ESP-IDF allows it). The button stays green. Today a scan disconnects, and the Screen stays off until someone presses Connect.
- While `Connecting`: cancel the waiting retry, or stop the attempt in flight (an attempt in flight makes `esp_wifi_scan_start` fail with `ESP_ERR_WIFI_STATE`, confirmed in 5.2.2's header). Scan, then try the saved network again at once, with the waits reset.
- While `Off`: just scan.
- The scan is non-blocking (`esp_wifi_scan_start(NULL, false)`), read on scan done. The record list goes on the heap, not the task's stack. Loop over the records actually fetched: today's loop runs to the access-point count, which can exceed the 20 fetched.
- Results go to `uiQueue` as today: one `SSID_DETECTED` each, then `WIFI_SCAN_COMPLETED`.
- A scan that fails to start, or whose scan done hasn't come after 15 s, counts as done, and the controller carries on. *(Amended 2026-12-07, Jeff.)*

**Connect:** stop whatever is in flight, set the new config, reset the waits, attempt at once.

**Status in `main.cpp`:**
- `isWifiConnected` becomes a three-valued atomic status (off, connecting, connected). *Amended in planning, confirmed by Jeff (2026-12-07):* the controller task owns it (`WifiController::LinkState()`) and stores each new state before posting the state message. It's no longer set in `uiUpdateTask`. That lets `httpClient` read it too (T-011), and it never lags behind `uiQueue`.
- Only `connected` counts as connected. Presses while connecting take the not-connected path at once, and the panic-state poll pauses (`postPanicStateCheck`). `WIFI_CONNECTED` still posts a panic-state check, so the button catches up on rejoin.
- T-009 keeps today's "Not connected to wifi" text; T-011 splits it by status.

In T-009 every saved network counts as proven, so it never stops by itself. A wrong password retries in amber until T-010 lands. That's acceptable on `develop`, since the RC waits for all of A.

### T-010: the "proven" key and the password rule

**The NVS key** (a contract change, approved by Jeff on 2026-12-06): namespace `config`, key `wifiProven`, type `u8`.
- `1`: the saved `ssid` and `password` have joined and got an IP address. `0`: not yet.
- **Missing counts as `1`**, so Screens already in the field (credentials saved by older firmware) keep retrying forever.
- `saveServiceConfig` writes it as `0`, together with `ssid` and `password`, in the same commit.
- The first got-IP while it reads `0` writes `1`. It's never written again for that password: one flash write per new password, not per join.
- `clearServiceConfig` erases it with the other keys (nothing calls `clearServiceConfig` today).
- Older firmware ignores it.

**The rule** (decided in T-008's lib; T-010 feeds it the real value):
- A failure counts as a refused password when its reason is `15` (4-way handshake timeout), `202` (auth fail) or `204` (handshake timeout). Not-found reasons (`201`, `210`–`212`) and all others never count.
- **Proven:** retry forever, whatever the reason.
- **Unproven:** after two refused-password failures since the last Connect press or boot, with no join in between, stop. The status goes to `Off` (red) and the modal says **"Couldn't join <ssid>: check the password"**. Other failures in between neither count nor reset the count. *(My call: two, so one lost packet on a weak signal doesn't fail a good password.)*
- Boot follows the same rule, using the stored value.
- The bench records the reason codes a wrong password actually produces (§ QA, case 10). If they differ from the three above, the reason set follows the bench, with a test.

**Boot versus a Connect press.** Today both post the same `CONNECT` message to `wifiQueue`, and `wifiTask` saves the credentials every time. With the key, re-saving at boot would clear `wifiProven` on every power-on. So:
- Boot hands the controller the saved network and its `wifiProven` value, and saves nothing.
- A Connect press saves the credentials (which writes `wifiProven` `0`) and connects as unproven.

**Credentials stop travelling as `"ssid:password"` split on `:`.** Today a password containing `:` is cut at the first colon, saved cut, and never joins; an SSID with a colon breaks the same way. *(My call: fixed here, because this task rewrites that path, and it's a can't-connect bug in its own right.)* The new format is the builder's; the ownership rule holds (one `malloc`'d buffer, the consumer frees it).

### T-011: failure messages that name the cause

Each request decides its modal once, after `esp_http_client_perform()` returns, from its error and status, as `sendPanicPost` already does. The HTTP event handlers stop posting modals. This also fixes the Backlog's "Double modals".

**The choice is pure.** The wiring sorts each `esp_err_t` into an outcome (sent, couldn't connect, no reply, other). A function in `lib_native/` picks the text from that outcome, the status, the WiFi status, the action and the IP. `panicFailureMessage` moves there too. Native tests pin every row below.

| Situation | Message |
|---|---|
| A press while connecting | "WiFi is reconnecting. Try again in a moment" |
| A press while off | "Not connected to WiFi" |
| Panic Stop while connecting / off | "Panic Stop NOT sent: WiFi is reconnecting" / "Panic Stop NOT sent: not connected to WiFi". Clear Panic says "Clear Panic NOT sent: …" |
| `ESP_ERR_HTTP_CONNECT` (nothing at that IP, refused, connect timeout) | "Can't reach the Server at <ip>" |
| `ESP_ERR_HTTP_EAGAIN`, `ESP_ERR_HTTP_FETCH_HEADER`, `ESP_ERR_HTTP_CONNECTION_CLOSED`, `ESP_ERR_HTTP_WRITE_DATA` | "The Server at <ip> didn't answer" |
| Status 401 | "The Server refused the API key (401). Check it on the Server's Utility page" |
| Any other status from 400 up | "Server error <N>" |
| Success | Unchanged: "Script sent", "Sync Complete", the panic messages |

- `<ip>` is the host the request went to (`getDestination()`: the server IP in router mode, else the gateway).
- Sync failures are prefixed "Sync failed: ".
- Panic keeps `panicFailureMessage` for statuses and gains the reach and no-reply cases. A panic with no reply reads "Panic Stop may not have arrived: the Server at <ip> didn't answer", because the Server may have received it before going quiet. *(My call.)*
- Any other `esp_err_t` falls back to the request's current failure text, with the error's name logged.
- `sendNotConnectedMessage`'s over-read (Backlog) goes with the rewrite.
- Shown to Jeff on 2026-12-06 as a table before he said "write it up"; the wording is open to his edits.

**WiFi that drops after the press.** *(My call, from the builder check.)* A press accepted while connected can still fail for lack of WiFi: it was queued behind a slow request, or the drop came mid-request. Without a rule, both would read as Server trouble.
- **At dequeue:** `wifiTask` refuses a request while the status isn't connected, with the press-time messages (the first three rows). Queued scripts don't fire late after a quick rejoin. A Panic wake-up taken while not connected says "Panic Stop NOT sent: …" and empties the slot.
- **After a transport failure:** if the status is no longer connected, the message names WiFi instead of the Server:
  - `ESP_ERR_HTTP_CONNECT`: "<Action> NOT sent: WiFi dropped".
  - The no-reply errors: "WiFi dropped: <action> may not have arrived".
  - <Action> is Script, Sync, Panic Stop or Clear Panic.
- **Known limit:** ESP-IDF notices a vanished access point only when its beacons time out (`Reason:200`), several seconds later. A request that fails before then still reads as a Server message.

**A sync saves `scripts.json` only on a 2xx** (Jeff, 2026-12-07; found by the builder check).
- **Today:** any non-empty body is saved, whatever the status. A wrong API key gets 401 with the body "Unauthorized", which is saved and fails to parse. Every button reads "None", even after a reboot.
- **After T-011:** a failed sync leaves the buttons and the file as they were. The save decision is part of the pure function and tested with it.

## Compatibility

- Server: no change; works with any Server the Screen works with today.
- Upgrading with `-app.bin` keeps the settings. Saved credentials have no `wifiProven`, so they count as proven. A `-flash.bin` wipes NVS, as it always has.
- Downgrading to older firmware and back: older firmware saving new credentials doesn't touch `wifiProven`. A stale `1` treats a new wrong password as proven (amber, retrying until fixed). A stale `0` treats new good credentials as unproven until their first join. Both are acceptable: the next Connect press sets it right.

## Left to the builder

- T-007: the googletest release, the script's name, the build directory, and how each `lib_native` component's CMake serves both builds.
- T-008: the rules' interface, and how they split into functions.
- T-009: the controller task's stack and priority (start at 4096 and 9; log the high-water mark like the other tasks), its queue length, the timer API (a FreeRTOS one-shot timer is suggested), and whether `WifiController` keeps its class shape. CLAUDE.md's Architecture: the task list in `app_main`, the `wifi_controller/` row, and a rule that only the controller task touches WiFi state.
- T-010: the credentials message format.
- T-011: the outcome enum and the function's signature.
- Log lines everywhere. Never the password; reason codes and attempt numbers help the bench.

## QA

Native tests cover the rules (T-008) and the message choice (T-011); the bench covers the wiring. A new feature plan, `.docs/qa/server-connection.md`: T-009 creates it, T-010 and T-011 extend it. T-011 also updates `panic-stop.md` for the not-sent messages. Bench: a phone hotspot on 2.4 GHz, `./idf.sh -p <port> monitor --timestamps` (`PLAN.md` § A, Bench repro).

1. **Boot before the access point:** hotspot off, reboot, wait 60 s, hotspot on. Green within about 15 s, no press. (Was: red for good at 16.4 s.)
2. **Long drop:** connected; hotspot off for 60 s, then on. Amber within a few seconds of the drop, green within about 15 s of the return. (Was: red for good.)
3. **Repeated short drops:** connected; block the signal for under 12 s, ten times. Every round returns to green. Pinned by T-008's native tests; on the bench only if shielding is at hand.
4. **A press while amber:** during case 2, press a script. Refused at once, with no 5 s wait: "Not connected to wifi" after T-009, "WiFi is reconnecting…" after T-011.
5. **Panic while amber:** "Panic Stop NOT sent: WiFi is reconnecting" (T-011).
6. **Scan while connected:** stays green; the list fills.
7. **Scan while amber:** the list fills; retries resume, and it rejoins when the hotspot returns.
8. **A long wait:** hotspot off for 10 minutes. It rejoins within about 15 s of the return; the controller's stack high-water mark stays healthy.
9. **Good Connect:** green; reboot with the hotspot off; amber, retrying; hotspot on, green (proven).
10. **Wrong password:** Connect with a wrong password. Red and "Couldn't join <ssid>: check the password" after two refusals. Record the reason codes in the log (T-010).
11. **Reboot after case 10:** red with the same message, not amber forever (T-010).
12. **Field upgrade:** flash the new `-app.bin` over a Screen with saved credentials from older firmware. Treated as proven: hotspot off at boot, it keeps retrying (T-010).
13. **A colon in the password:** a hotspot whose password contains `:` joins, and still joins after a reboot (T-010).
14. **Server off, or a wrong server IP:** "Can't reach the Server at <ip>" (T-011).
15. **Server doesn't answer:** point the Screen at a port that accepts and never replies (for example `nc -l 80` on the laptop). "The Server at <ip> didn't answer" (T-011).
16. **Wrong API key:** the 401 message on a script press and on Sync. After the failed sync, the buttons keep their names, and still do after a reboot (T-011).
17. **One modal per failed request:** cases 14–16 each show one modal (T-011).
18. **Dropped while queued:** point the Screen at a dead server IP so requests queue, press three scripts, then turn the hotspot off. Once amber, the queued presses each say "WiFi is reconnecting…" rather than a Server message, and nothing fires after the rejoin (T-011).

## Order

T-007 → T-008 → T-009 → T-010 → T-011.
- T-007 comes first: every later task adds tests to its target.
- T-008 pins the rules that T-009 and T-010 wire up.
- T-011 needs only T-009's three-valued status, so it can swap with T-010.
- Once T-007's PR has run the new check, Jeff adds the `Native unit tests` rule, so every later PR must pass it.
