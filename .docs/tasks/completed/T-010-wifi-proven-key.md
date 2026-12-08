# T-010: Stop on a wrong WiFi password, remembering which passwords have worked

<!-- File: .docs/tasks/completed/T-010-wifi-proven-key.md. Branch: feature/T-010-wifi-proven-key. PR title: "T-010: Stop on a wrong WiFi password, remembering which passwords have worked".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

After T-009 the Screen retries every saved network forever, so a wrong password retries in amber with no hint. WPA2 never says "wrong password": the access point goes quiet mid-handshake, just as a lost packet looks. Jeff's rulings (2026-12-06):
- a password refused right after a Connect press stops with red and a message;
- an NVS key remembers whether the saved password has ever worked, so a reboot can tell too.

This task adds that key, gives boot and the Connect press separate paths, and fixes credentials containing `:`.
- Design: `.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md` § T-010.
- Project: `PLAN.md` § WiFi that recovers by itself (A).
- **After T-009:** the rule itself is T-008's (`Start(proven)`, `passwordRefused`, `markProven`); T-009's controller carries it out.

## Contract (pinned — do not change)

- **The new NVS key** (Jeff approved, 2026-12-06): namespace `config`, key `wifiProven`, type `u8`.
  - `1` means the saved `ssid`/`password` have joined and got an IP address; `0` means not yet.
  - **Missing counts as `1`.**
  - `saveServiceConfig` writes `0` in the same commit as `ssid` and `password`.
  - The first got-IP while it reads `0` writes `1`.
  - `clearServiceConfig` erases it.
- **Existing NVS keys** (`ssid`, `password`, `apikey`, `host`, `useGateway` in `config`) are unchanged in name, type and meaning.
- **From T-008:** `wifi_reconnect.hpp`, including the refusal reasons 15, 202 and 204. If case 10's bench shows a wrong password producing a different reason, the set changes in T-008's lib with a test, as the design allows; nothing else in T-008's Contract changes.
- **From T-009:** `WifiController::Connect(ssid, password, proven)`, `LinkState()`, `TaskEntry`, and the `uiQueue` state messages.
- **Queue message ownership** and the LVGL lock, as in CLAUDE.md.
- **Produces:**
  - `bool AstrOsStorageManager::loadWifiProven()`: true when the key reads `1`, is missing, or can't be read (an unreadable key must never strand a network). False only when it reads `0`.
  - `bool AstrOsStorageManager::saveWifiProven()`: writes `1`. Backed by `bool nvsLoadWifiProven()` and `bool nvsSaveWifiProven()` in `nvs_manager.c`.
  - `void WifiController::Init(QueueHandle_t uiQueue, void (*onProven)())`: the controller task calls `onProven` when an action has `markProven`.
  - **`CONNECT`'s payload:** the SSID, a NUL, the password, a NUL, in one `malloc`'d buffer.
    - Built by `char *packCredentials(const std::string &ssid, const std::string &password)` (`malloc`'d; the caller owns it).
    - Read by `void unpackCredentials(const char *packed, std::string &ssid, std::string &password)`, which truncates the SSID to 32 bytes and the password to 64.
    - Both live in `lib_native/AstrOsWifiCredentials/include/wifi_credentials.hpp`.

## Notes from T-009's review (2026-12-07)

- **Connect with no network selected:** an empty dropdown gives an empty SSID. `wifiTask` saves it, and since T-009 every retry fails at `esp_wifi_connect()` (`ESP_ERR_WIFI_SSID`), so the Screen sits amber until a network is picked. Before T-009 the press did nothing. The Connect path this task rewrites can refuse an empty SSID.

## Task

1. **NVS** (`main/storage/`): `nvsSaveServiceConfig` also sets `wifiProven` to `0` before its commit. Add `nvsLoadWifiProven`/`nvsSaveWifiProven` and the two storage-manager methods above. `nvsClearServiceConfig` erases `wifiProven`, tolerating `ESP_ERR_NVS_NOT_FOUND`.
2. **The credentials lib** `lib_native/AstrOsWifiCredentials/` (header-only or with `src/`, plus `CMakeLists.txt` and `README.md`), with tests in `test/test_native/wifi_credentials_tests.cpp`, suite `WifiCredentials`, each seen failing first:
   - `RoundTrip`: `"Droid"` / `"r2d2"` unpack to the same.
   - `ColonsSurvive`: `"my:net"` / `"pa:ss:word"` unpack to the same (the old bug).
   - `EmptyPassword`: `"Open"` / `""` unpack to `"Open"` / `""`.
   - `SsidTruncatedTo32`: a 40-character SSID unpacks to its first 32.
   - `PasswordTruncatedTo64`: a 70-character password unpacks to its first 64.
3. **The Connect press:**
   - `onWifiConnect` posts `CONNECT` with `packCredentials(ssid, pass)`.
   - `wifiTask` unpacks it, saves it into `svc_config_t` with bounded copies (no read past either string) through `saveServiceConfig`, which writes `wifiProven` `0`. Then it calls `wifiController.Connect(ssid, pass, false)` and frees the payload.
   - `AstrOsStringUtils::splitString` is no longer used for credentials.
4. **Boot:**
   - `app_main` still fills the settings screen from `loadServiceConfig`, but stops posting `CONNECT`.
   - After `wifiController.Init` and the controller task's creation, if the SSID isn't empty, it calls `wifiController.Connect(svcConfig.ssid, svcConfig.password, storageManager.loadWifiProven())`.
   - Boot saves nothing.
5. **The controller** (`main/wifi_controller/`):
   - `Init` takes `onProven` and keeps it. On `markProven` the task calls it; `app_main` passes a function that calls `storageManager.saveWifiProven()` and logs `wifiProven stored`.
   - On `passwordRefused`, it posts `MODAL_MESSAGE` with `Couldn't join <ssid>: check the password`, using the stashed SSID. The `WIFI_DISCONNECTED` state message comes through `stateChanged` as usual.
6. **QA:** extend `.docs/qa/server-connection.md` with the design's § QA cases 10–13, plus a case that `wifiProven stored` appears once after a new password's first join and not on later rejoins.
7. **Docs:**
   - CLAUDE.md § Modules: the `storage/` row lists `wifiProven`.
   - CLAUDE.md § Rules that keep it working: boot never re-saves credentials, because saving resets `wifiProven`.
   - `.docs/templates/task.md`: the Contract comment's list of NVS layouts includes `wifiProven`.

## Acceptance criteria

- [x] `scripts/native-tests.sh` passes, including the five `WifiCredentials` tests, each seen failing first; `scripts/check-native-purity.sh` passes.
- [x] `./idf.sh build` passes, and `git status --porcelain` is clean afterwards.
- [x] **Bench (Jeff), design § QA case 10, wrong password:** Connect with a wrong password. Red and `Couldn't join <ssid>: check the password` after two refusals. The reason codes logged are recorded in the task file. If any isn't 15, 202 or 204, T-008's set and a test are updated in this branch.
- [x] **Bench, case 11:** reboot after case 10. Red with the same message, not amber forever.
- [x] **Bench, case 9 (regression):** a good Connect turns green, and `wifiProven stored` is logged once. Reboot with the hotspot off: amber, retrying. Hotspot on: green, with no second `wifiProven stored`.
- [x] **Bench, case 12, field upgrade:** flash this build's `-app.bin` over a Screen whose credentials were saved by T-009's firmware (no `wifiProven` key). Hotspot off at boot: it keeps retrying.
- [x] **Bench, case 13:** a hotspot password containing `:` joins, and joins again after a reboot.
- [x] The boot path posts no `CONNECT` and calls no `saveServiceConfig` (code read, plus case 9's single `wifiProven stored`).
- [x] `.docs/qa/server-connection.md`, CLAUDE.md and the task template updated.

## Out of scope

- Telling a changed access-point password from a weak signal for a proven network (the design accepts amber until re-entered).
- Signal-strength guesses.
- Message wording for requests (T-011).
- Any other NVS key, or `svc_config_t`'s layout.

## Verification

- `scripts/native-tests.sh`, `scripts/check-native-purity.sh`, `./idf.sh build`, `git status --porcelain`, `scripts/check-format.sh origin/develop HEAD`.
- The bench cases above with `./idf.sh -p <port> monitor --timestamps`. Joining the hotspot replaces the saved WiFi: re-enter it afterwards.

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [x] Branch `feature/T-010-wifi-proven-key` off `develop` at `ea55990`
- [x] The credentials lib `lib_native/AstrOsWifiCredentials/` and its five `WifiCredentials` tests, each seen failing first
- [x] NVS: `wifiProven` written `0` in the credentials' commit, erased on clear; `nvsLoadWifiProven`/`nvsSaveWifiProven` and the two storage-manager methods
- [x] The controller: `Init(uiQueue, onProven)`; `markProven` calls it; `passwordRefused` posts the modal
- [x] `main.cpp`: the Connect press packs; `wifiTask` unpacks, saves, connects unproven; boot connects with `loadWifiProven()` and saves nothing
- [x] `./idf.sh build` and `git status --porcelain`; native tests; purity; clang-format; the `portMAX_DELAY` count
- [x] Docs: CLAUDE.md, the task template, `lib_native/README.md`; `.docs/qa/server-connection.md` cases 10–13 and `wifiProven stored` once; `pr-validation.md`'s test count (65)
- [x] Final review (fresh reviewer, Opus) and its fixes
- [x] Bench (Jeff): case 12 first (credentials from T-009's firmware), then 10, 11, 9 and 13; the reason codes recorded
- [x] On GitHub: PR #8's four checks green on `5945508`; merged as `46270f6`. Copilot reviewed with no findings
- [x] Done (on `develop` after the merge, as for T-007–T-009): task file to `completed/`, `PLAN.md` checkbox, Status and Log

**Rulings** (builder decisions the task leaves open; the final reviewer let each stand):
- **An empty SSID is refused at the Connect press:** `onWifiConnect` logs `Connect with no network selected: ignored` and posts nothing, with no modal (T-009's review note). A modal would need new wording, which is T-011's. Cost if wrong: no on-screen feedback for that press, as before T-009.
- **`nvsSaveServiceConfig` now calls `nvs_commit`,** which it never did, for the Contract's "same commit". In ESP-IDF 5.2.2 commit is a no-op; what protects old proven credentials is the write order, `wifiProven` last (commented). Cost if wrong: none.
- **Boot's Connect needs `loadServiceConfig` to succeed** as well as a non-empty SSID, as the old `CONNECT` post did: a failed read leaves `"error"` in `ssid`. Cost if wrong: none.
- **`main.cpp` drops the `astros_string_util` include:** `splitString`'s only use was the credentials. The header stays in `utility/`. Cost if wrong: none.

**Results** (before the bench):
- `scripts/native-tests.sh` 65/65 (five new `WifiCredentials` tests, each seen failing against a stub first); purity OK; `check-format.sh origin/develop HEAD` clean.
- `./idf.sh build` passes with no new warnings; `main.bin` 1,786,816 bytes (T-009: 1,785,728), 15% free; `git status` clean afterwards.
- `portMAX_DELAY`: 15 in `main.cpp`, 0 in the controller and storage.

**Final review** (a fresh reviewer, on Opus; "with fixes", no Critical, no Important as labelled). Re-graded by effect, and fixed before the bench:
- Case 9 could pass while a boot re-saved the credentials *before* reading the key (review focus #4): it gains a second RESET expecting `proven: yes` again.
- QA text the bench reads: case 10's last two lines were swapped, cases 9 and 11 named the wrong task for `AstrOs Screen` lines, and the stale-timer note didn't cover a password stop.
- A comment in `wifi_controller.cpp` still said `passwordRefused` and `markProven` never come.
- The lib's `README.md`, which the task lists, was missing.
- **To the Backlog:** a Connect press's save racing an earlier network's first join (a stale `wifiProven` 1; the fix changes the pinned `Init`), and non-ASCII credentials dropped by `cleanString` at boot (pre-existing).
- **Deferred minor:** `unpackCredentials` has no null check (no path passes null).
- **Declined to judge, ruled:** pressing Connect on proven credentials makes them unproven (as specified); a password `esp_wifi_set_config` rejects (64 non-hex characters) retries in amber, T-009's call-failed path; one modal slot shared with the SD card error, the free-without-log on a failed send, a partial save's log line, the flash write per new password and the include guard are pre-existing or as designed.

**Bench** (Jeff, 2026-12-07, build `1.0.0-dev.129` flashed with `app-flash` over T-009's firmware; serial log with host timestamps; the phone hotspot "Hitchhikers Guide"). All five cases pass, in the order planned:
- **Case 12, field upgrade:** the hotspot was saved by T-009's firmware (no `wifiProven` key), hotspot off at boot. `Saved network Hitchhikers Guide, proven: yes`, then amber, retrying 1000 → 10000 ms on `reason 201`, never `WiFi off`. Green at the first retry after the hotspot returned, with no `wifiProven stored`.
- **Case 10, wrong password** (`pwd_len:13`): the press dropped the good link (`reason 8`), then refusals `15`, `205`, `15`. On the second `15`: `WiFi off`, `Password for Hitchhikers Guide refused twice: stopped`, red, then the modal, 12 s after the press. No `Joining` after the stop. **Reason codes: 15 (refusal), 205 (connection failed; neither counts nor resets, as specified).** 15 is in T-008's set: no change.
- **Case 11, reboot after case 10:** `proven: no`, then `15`, `205`, **`204`** (handshake timeout, also in the set), `WiFi off`, stopped, red and the modal 20 s after boot. Not amber.
- **Case 9** (the right password, `pwd_len:14`): green and exactly one `wifiProven stored`, 20 ms after `WiFi connected`; no `Wifi Controller Task Stack HWM` at the next controller item (the stale timer), so the first flash write on the controller's 4096-byte stack leaves it more than 500 bytes. Reboot, hotspot off: `proven: yes`, amber for 90 s on `201`, green with no second store. Reboot, hotspot on (step 4): `proven: yes`, the phone's `203` and `205` while it settled, green, no store. One `wifiProven stored` across four boots: boot never re-saves.
- **Case 13, a colon:** a 15-character hotspot password containing `:`. The press: `pwd_len:15`, green, `wifiProven stored` (a new password). Reboot: `proven: yes`, `pwd_len:15`, green, no store.
- **Seen in passing:** when the hotspot restarted with the colon password, the Screen still held the old, proven one. It was refused `15`, `205`, `15` and kept retrying in amber (1000 → 8000 ms), never stopping: only an unproven password stops. No `Guru`, `abort` or stack overflow over six boots.

