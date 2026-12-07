# AstrOsWifiReconnect: the WiFi reconnect rules

PURE, standard C++ only (`lib_native/README.md`). This lib makes every decision the WiFi controller task (T-009) takes about reconnecting, as events in and actions out, so the native tests can drive it (`test/test_native/wifi_reconnect_tests.cpp`, suite `WifiReconnect`). ESP-IDF calls, the timer, NVS and the UI stay with the caller. Design: `.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md` § T-008 to § T-010.

## What it decides

- **States:**
  - `Off`: never started, or stopped on a refused password.
  - `Connecting`: an attempt in flight, a wait, or one of its own disconnects.
  - `Connected`: got IP.

  `stateChanged` is set exactly when `State()` changed during the call.
- **Attempts and waits:**
  - `Start` connects at once.
  - An attempt ends with got IP or a disconnect. With neither after `kAttemptLimitMs` (30 s), it is abandoned: a disconnect, counted as a failure.
  - The *n*th failure since the last join, start or scan waits `kRetryWaitsMs[n-1]` (1, 2, 4, 8 s), then `kRetryWaitCapMs` (10 s) every time after.
  - A drop from `Connected` is failure 1. Nothing is used up: it retries forever.
- **Its own disconnects:** the event after a `Disconnect` it returned is expected, so it is neither a failure nor a refusal. Then it does what the disconnect was for: connect, scan, or the next wait.
- **Guards:** every step but `None` comes with a timer.
  - A `Disconnect` with no event after `kDisconnectLimitMs` (5 s), or a `Scan` with no scan done after `kScanLimitMs` (15 s), is taken as done: the rules carry on as if the event had come.
  - A late event after that costs at most one retry: a late disconnect counts as the next attempt's failure, and a late scan done is ignored.
  - So while `Connecting` a timer is always running, and a lost event costs seconds, never a reboot.
- **Lost IP:**
  - While `Connected`: disconnect, then rejoin from a 1 s wait.
  - Otherwise ignored: ESP-IDF sends it about 120 s after any drop.
- **Scan:**
  - Joined: scan, and the connection stays.
  - Waiting: scan (the wait is dropped), then connect at once.
  - During an attempt: disconnect, scan, then connect.
  - Off: just scan.

  One scan runs at a time. A scan resets the waits, not the refusals. A drop, a lost IP or a Connect press during a scan takes effect when the scan ends.
- **Password:**
  - Reasons 15, 202 and 204 are refusals (`IsPasswordRefusal`).
  - An unproven password (`Start(false)`) stops on the second refusal since the last `Start` with no join between. The call returns `None` with `passwordRefused`, and the state goes `Off`. Other failures neither count nor reset the count.
  - Its first join sets `markProven`, once; from then on it counts as proven.
  - After a stop, only `Start` and `ScanRequested` do anything.
- **Stray events change nothing:** a disconnect with no attempt in flight, got IP outside an attempt, or a timer with a stale token.

## Carrying out an action (T-009 follows this)

- **Timer first:** before any step other than `None`, stop the timer.
- `Connect`: call `esp_wifi_connect()`, then start the timer for `timerMs` with `timerToken`. If the call fails, feed `OnConnectCallFailed()`.
- `Wait`: start the timer for `timerMs` with `timerToken`.
- `Disconnect`: call `esp_wifi_disconnect()`, then start the timer for `timerMs` with `timerToken`. If the call fails, feed `OnDisconnectCallFailed()`.
- `Scan`: start a non-blocking scan, then start the timer for `timerMs` with `timerToken`. If the scan fails to start, feed `OnScanDone()`.
- **The flags,** whatever the step: report `State()` if `stateChanged`; show the modal if `passwordRefused`; store the key if `markProven`.
- **Chaining:** each fed call returns an action, carried out the same way.

## Not here

- ESP-IDF, the timer, NVS (`config/wifiProven`, T-010) and the UI.
- The reason codes are ESP-IDF's numbers (`WifiReason`). T-009 `static_assert`s each against `wifi_err_reason_t`.
