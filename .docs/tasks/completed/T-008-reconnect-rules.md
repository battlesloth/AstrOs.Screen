# T-008: Decide WiFi reconnects in pure code, pinned by native tests

<!-- File: .docs/tasks/completed/T-008-reconnect-rules.md. Branch: feature/T-008-reconnect-rules. PR title: "T-008: Decide WiFi reconnects in pure code, pinned by native tests".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

The Screen gives up on WiFi for good after five back-to-back retries, a budget for the whole power-on (bench, 2026-12-06). Project A replaces that with retrying forever (Jeff's pick). This task writes every reconnect decision as pure code with native tests, so T-009 (the controller task) and T-010 (the password rule) only wire it up. The tests also cover what the bench can't: short outages that rejoin, over and over, need RF shielding.
- Design: `.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md` § T-008, with the behavior in § T-009 and § T-010.
- Project: `PLAN.md` § WiFi that recovers by itself (A).
- **After T-007:** uses its `lib_native/` layout, native build and purity guard.
- The lib is compiled into the firmware but unused until T-009.

## Contract (pinned — do not change)

- **From T-007:** the `lib_native/` layout, `scripts/native-tests.sh`, and the purity rule (no `freertos/`, `esp_`, `driver/`, `nvs_`, `sdmmc_`, `lvgl`, `cJSON` includes).
- **The design's values:** waits of 1000, 2000, 4000, 8000 ms after the first four failures since the last join or start, then 10000 ms; a 30000 ms attempt limit; a refused password counts on reasons 15, 202 and 204 only; an unproven password stops after 2 refusals. *Amended 2026-12-07 (Jeff, from the final review):* guards of 5000 ms on the Screen's own disconnects and 15000 ms on scans.
- **Produces** (T-009 and T-010 rely on these names and types exactly). Header `lib_native/AstrOsWifiReconnect/include/wifi_reconnect.hpp`:

```cpp
enum class WifiLinkState { Off, Connecting, Connected };
enum class WifiStep { None, Connect, Disconnect, Scan, Wait };

struct WifiAction
{
    WifiStep step = WifiStep::None;
    uint32_t timerMs = 0;         // Connect: the attempt limit; Wait: the wait; Disconnect and Scan: the guard
    uint32_t timerToken = 0;      // Connect, Wait, Disconnect and Scan: hand back to OnTimer when the timer fires
    bool stateChanged = false;    // State() differs from before this call: report it
    bool passwordRefused = false; // stopped on an unproven password: show the modal
    bool markProven = false;      // first join with an unproven password: store wifiProven = 1
};

namespace WifiReason // ESP-IDF's wifi_err_reason_t numbers; T-009 static_asserts each
{
constexpr uint8_t FourWayHandshakeTimeout = 15;
constexpr uint8_t BeaconTimeout = 200;
constexpr uint8_t NoApFound = 201;
constexpr uint8_t AuthFail = 202;
constexpr uint8_t HandshakeTimeout = 204;
constexpr uint8_t NoApFoundWithCompatibleSecurity = 210;
constexpr uint8_t NoApFoundInAuthmodeThreshold = 211;
constexpr uint8_t NoApFoundInRssiThreshold = 212;
} // namespace WifiReason

bool IsPasswordRefusal(uint8_t reason);

class WifiReconnect
{
public:
    WifiAction Start(bool proven);              // boot with a saved network, or a Connect press (proven = false)
    WifiAction ScanRequested();
    WifiAction OnScanDone();
    WifiAction OnDisconnected(uint8_t reason);  // WIFI_EVENT_STA_DISCONNECTED
    WifiAction OnGotIp();                       // IP_EVENT_STA_GOT_IP
    WifiAction OnLostIp();                      // IP_EVENT_STA_LOST_IP
    WifiAction OnTimer(uint32_t token);         // the one timer fired
    WifiAction OnConnectCallFailed();           // esp_wifi_connect() returned an error: no event will come
    WifiAction OnDisconnectCallFailed();        // esp_wifi_disconnect() had nothing to disconnect: no event will come
    WifiLinkState State() const;
};
```

- **How the caller carries out an action** (the lib's README states it; T-009 follows it):
  - **Timer first:** before any step other than `None`, stop the timer.
  - `Connect`: call `esp_wifi_connect()`, then start the timer for `timerMs` with `timerToken`. If the call fails, feed `OnConnectCallFailed()`.
  - `Wait`: start the timer for `timerMs` with `timerToken`.
  - `Disconnect`: call `esp_wifi_disconnect()`, then start the timer for `timerMs` with `timerToken`. If the call fails, feed `OnDisconnectCallFailed()`.
  - `Scan`: start a non-blocking scan, then start the timer for `timerMs` with `timerToken`. If the scan fails to start, feed `OnScanDone()`.
  - **The flags,** whatever the step: report `State()` if `stateChanged`; show the modal if `passwordRefused`; store the key if `markProven`.
  - **Chaining:** each fed call returns an action, carried out the same way.
  - *Amended 2026-12-07 (Jeff, from the final review): `Disconnect` and `Scan` gained their timers, and a scan that fails to start feeds `OnScanDone()`, so a lost event can't strand the rules.*

## Task

1. **The lib** `lib_native/AstrOsWifiReconnect/`: `include/wifi_reconnect.hpp` (the Contract's declarations, plus the design's values as named `constexpr`s), `src/wifi_reconnect.cpp`, `CMakeLists.txt` (`idf_component_register(SRCS src/wifi_reconnect.cpp INCLUDE_DIRS include)`), and a `README.md`: what it decides, the carry-out rules above, purity.
2. **The behavior, beyond the Contract** (the design's § T-009 and § T-010):
   - **Waits:**
     - The *n*th failure since the last join or start waits `kRetryWaitsMs[n-1]`, or 10000 from the fifth on.
     - A drop from `Connected` is failure 1.
     - Each `Connect` or `Wait` carries a fresh `timerToken`. `OnTimer` with any other token, or with nothing pending, returns `None`.
   - **Disconnects it asked for:**
     - A `Disconnect` it returns makes the next `OnDisconnected` (any reason) expected: not a failure and not a refusal.
     - What follows is what it was for: `Connect` after a `Start`, `Scan` after a scan request, the next `Wait` after the attempt limit (that one counts as a failure, though not a refusal), and `Wait 1000` after a lost IP.
     - `OnDisconnectCallFailed()` stands in for that event.
   - **Start:**
     - While `Connected`, or during an attempt: `Disconnect`, then `Connect`.
     - While waiting or `Off`: `Connect` at once.
     - During a scan: `None`, then `Connect` on `OnScanDone`.
     - Every `Start` resets the failure and refusal counts and takes the new `proven` value.
   - **Scan:**
     - While `Connected`: `Scan`, and the state stays `Connected`.
     - While waiting: `Scan`, the wait is dropped, then `Connect` on `OnScanDone`.
     - During an attempt: `Disconnect`, then `Scan`, then `Connect`.
     - While `Off`: `Scan`, then `None`.
     - A second request during a scan: `None`.
     - A scan resets the waits (the next failure waits 1000) but not the refusal count.
   - **Lost IP:** while `Connected`, `Disconnect` and go `Connecting`. Otherwise `None`.
   - **Password:**
     - Proven: never stops.
     - Unproven: the second refusal since the last `Start` with no join between returns `None` with `passwordRefused` and goes `Off`. Other failures neither count nor reset the count.
     - `OnGotIp` with an unproven password sets `markProven` once, and from then on the password counts as proven.
   - **After a stop:** everything but `Start` and `ScanRequested` returns `None`.
3. **Tests** (`test/test_native/wifi_reconnect_tests.cpp`, suite `WifiReconnect`), each written and seen failing before its code:
   - `StartsOff`: `State()` is `Off`.
   - `StartConnectsAtOnce`: `Start(true)` gives `Connect`, `timerMs` 30000, `stateChanged`, state `Connecting`.
   - `GotIpConnects`: then `OnGotIp()` gives `None`, `stateChanged`, state `Connected`.
   - `WaitsGrowThenCap`: after `Start(true)`, seven rounds of `OnDisconnected(201)` then `OnTimer(token)`. The waits are 1000, 2000, 4000, 8000, 10000, 10000, 10000; each `OnTimer` gives `Connect` 30000.
   - `StateChangedOnlyOnChanges`: in that series, only `Start` sets `stateChanged`.
   - `DropWaitsOneSecond`: from `Connected`, `OnDisconnected(200)` gives `Wait` 1000, `stateChanged`, state `Connecting`.
   - `GotIpResetsWaits`: three failures (waits 1000, 2000, 4000), `OnGotIp()`, `OnDisconnected(200)`: `Wait` 1000.
   - `ShortDropsRejoinForever` (the old bug): 100 rounds of `Connected` → `OnDisconnected(200)` → `OnTimer` → `OnGotIp()`. Every drop waits 1000, and the state is never `Off`.
   - `ProvenNeverStops`: `Start(true)`, then 1000 failures cycling reasons 15, 201, 202, 204, 200, 2. Never `Off`, never `passwordRefused`, and every wait from the fifth is 10000.
   - `AttemptLimitAbandons`: `Start(true)`, `OnTimer(connect token)` gives `Disconnect`, `OnDisconnected(8)` gives `Wait` 1000.
   - `ConnectPressWhileConnected`: from `Connected`, `Start(false)` gives `Disconnect`, `stateChanged`, state `Connecting`. `OnDisconnected(8)` gives `Connect` (not `Wait`).
   - `ConnectPressDuringAttempt`: `Start(true)`, `Start(false)` gives `Disconnect`, `OnDisconnected(8)` gives `Connect`.
   - `ConnectPressWhileWaiting`: after one failure, `Start(false)` gives `Connect` at once.
   - `DisconnectCallFailedActsAsTheEvent`: from `Connected`, `Start(true)`, then `OnDisconnectCallFailed()` gives `Connect`.
   - `ConnectCallFailedCountsAsFailure`: `Start(true)`, `OnConnectCallFailed()` gives `Wait` 1000.
   - `StaleTimerIsIgnored`: `Start` (token t1), `OnDisconnected(201)` (token t2). `OnTimer(t1)` gives `None`, `OnTimer(t2)` gives `Connect`. After `OnGotIp()`, `OnTimer` with that attempt's token gives `None`.
   - `LostIpWhileConnectedRejoins`: `OnLostIp()` gives `Disconnect`, `stateChanged`, state `Connecting`. `OnDisconnected(8)` gives `Wait` 1000.
   - `LostIpWhileWaitingIsIgnored`: `None`.
   - `ScanWhileConnectedKeepsTheConnection`: `ScanRequested()` gives `Scan` with no `stateChanged`. `OnScanDone()` gives `None`, state `Connected`.
   - `ScanWhileWaitingPausesThenConnects`: after one failure, `ScanRequested()` gives `Scan`. `OnTimer(wait token)` gives `None`, and `OnScanDone()` gives `Connect` 30000.
   - `ScanDuringAttemptDisconnectsFirst`: `Start`, `ScanRequested()` gives `Disconnect`, `OnDisconnected(8)` gives `Scan`, `OnScanDone()` gives `Connect`.
   - `ScanResetsWaits`: four failures, a scan, `OnScanDone()`, `OnDisconnected(201)`: `Wait` 1000.
   - `ScanWhileOff`: `Scan`, then `OnScanDone()` gives `None`, state `Off`.
   - `SecondScanRequestIsIgnored`: during a scan, `ScanRequested()` gives `None`.
   - `StartDuringScanConnectsAfterIt`: from `Off`, `ScanRequested()`, then `Start(false)` gives `None`, then `OnScanDone()` gives `Connect`.
   - `PasswordReasons`: `IsPasswordRefusal` is true for 15, 202, 204 and false for 2, 8, 200, 201, 210, 211, 212.
   - `UnprovenStopsAfterTwoRefusals`: `Start(false)`, `OnDisconnected(15)` gives `Wait` 1000, `OnTimer`, then `OnDisconnected(204)` gives `None`, `passwordRefused`, `stateChanged`, state `Off`.
   - `NotFoundNeitherCountsNorResets`: `Start(false)`, then failures 15, 201 and 202 (each after its `OnTimer`): the 202 stops, with `passwordRefused`.
   - `UnprovenJoinMarksProven`: `Start(false)`, `OnGotIp()` gives `markProven`. Then a drop and five refusals (reason 15): never `Off`.
   - `ProvenJoinDoesNotMarkProven`: `Start(true)`, `OnGotIp()`: no `markProven`.
   - `NewStartResetsRefusals`: `Start(false)`, refusal, `Start(false)`, refusal gives `Wait` (not `Off`). A second refusal then gives `Off`.
   - `StoppedStaysOffUntilStart`: after a stop, `OnTimer` (any token), `OnDisconnected(201)` and `OnLostIp()` give `None`. `Start(false)` gives `Connect`.

## Acceptance criteria

- [x] Every test above exists in suite `WifiReconnect`, was seen failing before its code, and passes: `scripts/native-tests.sh` reports 0 failures (T-007's `PanicSlot` tests included).
- [x] `scripts/check-native-purity.sh` prints `lib_native purity OK`.
- [x] The header declares exactly the Contract's names and types (T-009 and T-010 compile against them).
- [x] `./idf.sh build` passes with the lib compiled in, and `git status --porcelain` is clean afterwards.
- [x] clang-format 18.1.8 clean on the new files.
- [x] The lib's `README.md` states the carry-out rules.
- [x] The PR's four checks pass.

## Out of scope

- Any firmware wiring: the controller task, events, timers, NVS (T-009, T-010).
- Messages and modals beyond the `passwordRefused` flag (T-010 shows it; T-011 owns request messages).
- Roaming or picking the strongest access point.

## Verification

- `scripts/native-tests.sh`: all tests pass; the count matches the list above plus T-007's six.
- `scripts/check-native-purity.sh`.
- `./idf.sh build` and `git status --porcelain`.
- `scripts/check-format.sh origin/develop HEAD`.

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [x] Branch `feature/T-008-reconnect-rules` off `develop` at `0cc8617`
- [x] Header (the Contract, plus `kRetryWaitsMs`, `kRetryWaitCapMs`, `kAttemptLimitMs`, `kRefusalsToStop`), component `CMakeLists.txt`, an empty-action scaffold
- [x] Slice 1 (start, join, waits, drops, attempt limit, failed connect call, stale timers): 10 of 11 RED on the scaffold, then GREEN (`StartsOff` checks the default; mutant-checked below)
- [x] Slice 2: Connect presses, failed disconnect call: 4 of 5 RED, then GREEN (`ConnectPressWhileWaiting` passes on arrival; mutant-checked below)
- [x] Slice 3: lost IP, stray events: 1 of 4 RED, then GREEN (the three "ignored" tests pass on arrival; mutant-checked below)
- [x] Slice 4: scan, and changes during a scan: 11 of 11 RED, then GREEN
- [x] Slice 5: the password rule: 6 of 8 RED, then GREEN (`ProvenJoinDoesNotMarkProven` and `ProvenNeverStops` pass on arrival; mutant-checked below)
- [x] Mutants for the tests that pass on arrival: each of the seven caught its mutant (see Results)
- [x] Lib README (what it decides; the carry-out rules), `lib_native/README.md` row, CLAUDE.md, `pr-validation.md` counts (one count, in case 11)
- [x] `./idf.sh build` and `git status --porcelain`; purity; clang-format
- [x] Final review (fresh reviewer, Opus; "with fixes") and its in-scope fixes
- [x] Guard timers on `Disconnect` and `Scan`, and the failed-scan rule (Contract amended by Jeff, 2026-12-07)
- [x] On GitHub: PR #6's four checks green on `440d550` (60 native tests in CI); merged as `c8e4ab5`
- [x] Done (on `develop` after the merge, as for T-007): task file to `completed/`, `PLAN.md` checkbox, Status and Log

**Rulings** (builder decisions the task leaves open; each pinned by a test):
- **Seven tests beyond the task's 32**, plus twelve more from the final review (below), so the count is 51, plus T-007's nine, making 60. They pin event/phase pairs the task leaves open, which T-009 will feed:
  - `ConnectPressWhileDisconnectingConnectsAfterTheEvent`
  - `DisconnectWhileWaitingIsIgnored`
  - `GotIpOutsideAnAttemptIsIgnored`
  - `ConnectPressDuringConnectedScanReconnectsAfterIt`
  - `DropDuringConnectedScanConnectsAfterIt`
  - `LostIpDuringConnectedScanReconnectsAfterIt`
  - `ScanRequestDuringOurDisconnectScansThenConnects`

  Cost if wrong: seven tests to delete.
- **A Connect press during a scan reports `Connecting` at once:** `stateChanged` is set on the `Start` that returns `None`. Cost if wrong: the amber shows a scan later.
- **A drop or lost IP during a connected scan rejoins at once when the scan ends** (a lost IP disconnects first), not from a 1 s wait. The design says the first attempt after a scan goes at once. Cost if wrong: up to 1 s sooner.
- **A scan request during one of our own disconnects survives a later Connect press:** scan, then connect. Cost if wrong: none.
- **Stray events are ignored:** a disconnect with no attempt in flight (waiting, off, or scanning while not joined), and got IP outside an attempt. ESP-IDF sends one disconnect per attempt.
  - Cost if wrong, for a stray disconnect: none, since no attempt is in flight to fail.
  - Cost if wrong, for a got IP while waiting (corrected after the final review): under an event race the Screen sits amber while actually joined, refusing presses, until the link drops. The race: a press during an attempt that has just failed; both that failure's event and our own disconnect's event arrive; the attempt joins anyway.
  - Accepting got IP while waiting would trade that for a possible false green. Which is safer depends on ESP-IDF behavior nobody has measured yet, so it stays as is, for T-009's bench (Notes from T-008's review, in T-009's task file).
- **`NewStartResetsRefusals` needs the retry's `OnTimer` before its last refusal,** because a refusal while waiting would be a stray. The task's other tests say "each after its OnTimer". Cost if wrong: none.
- **Verification's "plus T-007's six" is nine now:** T-007's final review added suite `NativeBuild`.

**Finding for T-009 (resolved after the final review):**
- By the original Contract, a `Disconnect` started no timer. If `esp_wifi_disconnect()` succeeded but no event ever came, the rules would wait in `Disconnecting` forever. The final review found the same for `Scan`.
- Jeff chose guard timers (Final review, below), so recovery no longer depends on what T-009's bench finds.

**Results:**
- `scripts/native-tests.sh`: 48/48 (39 in `WifiReconnect`). Each slice was RED first: 10 of 11, 4 of 5, 1 of 4, 11 of 11, and 6 of 8.
- Seven tests passed on arrival, because the behavior already existed or ignoring is the default. Each was caught by a mutant that breaks exactly its rule:
  - `StartsOff`: the initial state is `Connecting`.
  - `ConnectPressWhileWaiting`: `Start` keeps the failures.
  - `LostIpWhileWaitingIsIgnored`: lost IP acts while waiting.
  - `DisconnectWhileWaitingIsIgnored`: a stray disconnect is counted.
  - `GotIpOutsideAnAttemptIsIgnored`: got IP is accepted while waiting.
  - `ProvenJoinDoesNotMarkProven`: `markProven` is always set.
  - `ProvenNeverStops`: refusals count for a proven password.
- `./idf.sh build` passes. ESP-IDF lists `AstrOsWifiReconnect` as a component and compiles it with no warnings. `main.bin` is still 1,778,080 bytes: the lib is unused until T-009. `git status` is clean afterwards (no `sdkconfig` change).
- Purity OK. clang-format 18.1.8 is clean on the three new C++ files.

**Final review** (a fresh reviewer, on Opus; verdict "with fixes"). It ran the suite, the purity check, and scratch scenario tests and mutants in a throwaway worktree.
- **Fixed (Important 3): rules the task names that no test pinned.** Five tests now pin them. Each passes on the real code and failed against a mutant that breaks its rule:
  - `ConnectPressFromProvenNetworkIsUnproven` and `ConnectPressFromProvenNetworkMarksTheNewPasswordProven` (T-010's central case). Mutant: `Start` never un-proves.
  - `StaleAttemptTimerAfterConnectPressIsIgnored` and `StaleAttemptTimerAfterScanRequestIsIgnored`. Mutant: `BeginDisconnect` keeps the attempt's timer.
  - `RefusalReasonOnOurDisconnectDoesNotCount`. Mutant: our own disconnect counts refusals.

  The suite is now 53/53.
- **Fixed after Jeff's ruling** (he chose guard timers now; the Contract amended, 2026-12-07):
  - **Important 1:** a scan that never starts (`esp_wifi_scan_start()` fails) left the rules waiting for a `SCAN_DONE` that never comes, ignoring presses until a reboot.
    - The carry-out rules now say: feed `OnScanDone()`.
    - Pinned by `FailedScanStartRecoversThroughScanDone`. It passed on arrival, since `OnScanDone()` already did the right thing. A mutant that keeps a scan from returning to `Connected` fails it.
  - **Important 2:** `Disconnect` and `Scan` had no guard timer, so a lost event, or an idle station's disconnect posting none, left the rules stuck.
    - Now a `Disconnect` carries a 5 s guard and a `Scan` a 15 s one. A guard that fires acts as the missing event.
    - Pinned by `DisconnectGuardActsAsTheEvent`, `AbandonWithNoDisconnectEventStillRetries`, `LateDisconnectEventAfterTheGuardOnlyCostsARetry`, `ScanGuardActsAsScanDone` and `LateScanDoneAfterTheGuardIsIgnored`. Each failed first.
  - **`ConnectingAlwaysHasATimerThatMovesItOn` pins the promise behind both.** It runs 2,000 random sequences of 60 events, carried out as T-009 will, and checks that while `Connecting` a timer is always running that moves the rules on. It fails on the pre-guard lib.

  The suite is now 60/60.
- **Ruling:** `ConnectPressWhileWaiting` runs three failures where the task says "after one failure". It stands, because it also pins that the press resets the waits.
- **Deferred minors:**
  - No test pins that a scan resets the waits in the attempt and our-disconnect cases.
  - No test pins that a disconnect during a scan begun while not joined is ignored.
  - `BeginWait()` indexes `kRetryWaitsMs[failures_ - 1]`. Every path has `failures_ >= 1` today; a clamp would guard a future one.
  - The README's `Connecting` list leaves out a scan that will connect or reconnect when it ends.
- **The reviewer's declined-to-judge list stands:**
  - The refusal reasons: T-010's bench.
  - Repeated `esp_wifi_connect()` errors retry forever: the Contract makes a call failure a failure.
  - The amber shows a scan early on a press: cosmetic.
  - The scan rulings.
  - The reserved-identifier include guard: the repo's convention.
  - `PrintTo` linkage.
  - ESP-IDF's own behavior: T-009's bench.
  - Out-of-scope wiring.
  - `./idf.sh`: run by the executor.
