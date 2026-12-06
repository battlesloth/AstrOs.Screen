# T-005: Send Panic Stop to the Server's POST /api/panicStop

<!-- File: .docs/tasks/T-005-panic-stop-route.md. Branch: feature/T-005-panic-stop-route. PR title: "T-005: Send Panic Stop to the Server's POST /api/panicStop".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

On the 2026-12-05 bench, Panic Stop got a 404. The firmware sends `GET /api/remotecontrol?id=panic`, but AstrOs.Server dropped that in `b59cac87` (2026-04-08) for `POST /panicStop`. Jeff's ruling: the Server is correct and the Screen is out of date.
- Design: `.docs/specs/20261205-1908-panic-stop-and-clear-design.md`.
- Project: `PLAN.md` § Panic Stop and Clear Panic.
- This task makes Panic Stop work again. T-006 adds Clear Panic.

**Depends on AstrOs.Server T-031** (`/panicStop` and `/panicClear` accept `x-token`). The code can be written first, but the bench needs a Server running T-031; without it, Panic Stop gets a 401.

## Contract (pinned — do not change)

- **The request:** `POST /api/panicStop` to the configured destination (the server IP in router mode, else the WiFi gateway). Header `x-token: <API key>`. No body, no query.
- **Its responses:**
  - 200 `{"message":"success"}`;
  - 401 wrong API key, or a Server without T-031;
  - 404 a Server from before `b59cac87` (2026-04-08), which has no such route;
  - 423 a firmware flash is running (the Server blocks panic during a flash on purpose: its frame would corrupt the transfer);
  - 500 an internal error on the Server;
  - 503, for one of two reasons:
    - the database is newer than the Server supports (`Database version is newer than this server supports`), which blocks every route, panic included;
    - the Server skipped serial setup at startup (`Serial services unavailable`; `NODE_ENV=test` or `skipSerialSetup`).
  - A serial device that is missing or fails after startup gives no error: the Server still answers 200, though nothing reaches the droid.
- _Amended 2026-12-06, on Jeff's ruling to match reality: the 404 cutoff (no Server release tag contains `b59cac87`; its tags `v0.1.0`–`v.0.3.0` are from 2023) and the 503 causes, checked against AstrOs.Server's `api_server.ts` and `guard/write_guard.ts`. It first said "older than v0.2.0" and "the serial link is down"._
- **Unchanged:** `GET /api/remotecontrolsync`, `GET /api/remotecontrol?id=<command>`, and `x-token` on every request.
- **Also pinned:** NVS layouts, the partition table, release artifact names, the LVGL lock rule, and `main/ui/` (generated; not edited).

## Task

1. **The request:** `AstrOsHttpClient::SendPanicStop()` (`main/httpclient/astros_http_client.cpp`) sends the request above, with a response handler of its own; `httpScriptHandler` keeps its "Script …" wording. The modal text:
   - 2xx: `Panic stop sent`
   - otherwise: `panicFailureMessage("Panic stop", status)`
   - transport error, no status: `Failed to send panic stop command` (existing text)
2. **`std::string panicFailureMessage(const char *action, int status)`,** declared in `astros_http_client.hpp` (T-006 reuses it). It returns `"<action> failed (<status>)"` plus a reason:
   - 401: `: check the API key, or update AstrOs.Server`
   - 404: `: update AstrOs.Server`
   - 423: `: a firmware flash is running`
   - 500: `: the Server hit an internal error`
   - 503: `: check the Server (serial link or database)`
   - any other status: no suffix
3. **Panic jumps the queue:** `onPanicStop` (`main/main.cpp`) posts `PANIC_STOP` with `xQueueSendToFront` instead of `xQueueSend`. The 500 ms send timeout and the free-on-failure stay.
4. **Fix the freed `host` pointer** in `SendSyncRequest`, `SendScriptCommand` and `SendPanicStop`:
   - The bug: `getDestination()` returns a `std::string` by value, so `.host = getDestination().c_str()` points into a temporary that is destroyed before `esp_http_client_init` reads it.
   - The fix: hold the destination in a local `std::string` that lives until `esp_http_client_init` returns. That's enough, because `esp_http_client_init` copies the config strings.
5. **QA and docs:** create `.docs/qa/panic-stop.md` (preconditions, cases, edge cases). Update:
   - `CLAUDE.md` § The AstrOs.Server contract (the panic line);
   - `.docs/qa/local-build.md` case 4's known-failure line;
   - the README: a requirements line saying Panic Stop needs an AstrOs.Server that includes T-031. Name its first release once one exists; until then, its `develop`. The Screen release that ships this repeats it in its notes.

## Acceptance criteria

- [x] `./idf.sh build` passes, and `git status --porcelain` is clean afterwards (no `sdkconfig` or lock churn).
- [x] `grep -rn 'getDestination().c_str()' main/` prints nothing.
- [x] The serial log for a Panic press shows `URL: http://<server>/api/panicStop`, with no `?id=panic`.
- [x] **Bench (Jeff, Server running T-031):**
  - Panic Stop shows `Panic stop sent`.
  - The Server logs `panic stop`, and `curl http://<server>/api/panicState` from the laptop prints `{"inPanicStop":true}`. Clear it from the web UI afterwards.
- [x] **Bench, queue order:** tap three script buttons, then Panic Stop, quickly. The log shows `Sending panic stop` ahead of every script command still waiting in the queue. (Method: `.docs/qa/panic-stop.md` case 2, with an unreachable server IP so the queue can build; see the final review's ruling.)
- [x] **Bench, wrong API key** (temporarily, in Settings): Panic Stop shows `Panic stop failed (401): check the API key, or update AstrOs.Server`. Restore the key afterwards.
- [x] **Bench, no regression:** Sync and a script button still work.
- [x] `.docs/qa/panic-stop.md`, `CLAUDE.md` and `.docs/qa/local-build.md` are updated.

## Out of scope

- Clear Panic, the panic-state check and the button change: T-006.
- A host test target for pure logic like `panicFailureMessage` (`PLAN.md` Backlog).
- Other HTTP-client debt: the API key logged in full, and the sync handler's static buffers (Backlog, projects A and E).
- Any Server change: AstrOs.Server T-031.

## Verification

- `./idf.sh build` and `git status --porcelain`.
- `grep -rn 'getDestination().c_str()' main/`.
- The bench cases above, with `./idf.sh -p <port> monitor` running. Hold BOOT, tap RESET and release BOOT to flash, then tap RESET to boot.

**Review focus** (failure modes the cases above don't fully exercise):
- A Panic press arriving while a sync is in flight. It waits for that one request, at most its 10 s timeout, but must not wait behind anything still queued.
- An empty or unset API key must not crash the request: the header is sent, and the Server answers 401.
- A 2xx other than 200 counts as success.

## Implementation checklist

<!-- Added when work STARTS, not at authoring time. Check off + commit as work proceeds. -->

- [x] Task file: this checklist (branch `feature/T-005-panic-stop-route` off `develop` at `1d24100`; AstrOs.Server T-031 merged as its PR #151)
- [x] `panicFailureMessage`: a scratch host check first (not committed: a host test target is out of scope), seen failing, then the function
- [x] Freed `host` pointer: a local `std::string` in `SendSyncRequest`, `SendScriptCommand` and `SendPanicStop`
- [x] `SendPanicStop`: `POST /api/panicStop` with its own handler and modal text
- [x] `onPanicStop`: `xQueueSendToFront`
- [x] Build, `git status --porcelain`, the `getDestination().c_str()` grep
- [x] Docs: `.docs/qa/panic-stop.md`, `CLAUDE.md`, `.docs/qa/local-build.md`, README (a new Requirements section, naming the Server's `develop`: no Server tag includes T-031; its tags, `v0.1.0`–`v.0.3.0`, are from 2023)
- [x] Final review (fresh reviewer) and its fixes
- [x] Bench (Jeff): the acceptance cases, with a Server running T-031

**Checked before writing code (ESP-IDF 5.2.2 source in the pinned image):**
- A POST with no body sends `Content-Length: 0` (`post_len` starts at 0, and `http_client_prepare_first_line` writes it). So nginx won't answer 411.
- An empty API key is `""`, not NULL, so `x-token:` is still sent (empty) and the Server answers 401. Only a NULL value deletes a header.

**Rulings:**
- The modal is decided once, in `SendPanicStop`, from `esp_http_client_perform`'s result and the status code. `httpPanicHandler` only logs `HTTP_EVENT_DISCONNECTED` (URL and status). Why: ESP-IDF fires `DISCONNECTED` from every `esp_http_client_close`, and a failed request can close twice (once in `perform`, once in `cleanup`), so a handler that posts modals can show two. Cost if wrong: small; T-006 copies whichever shape this lands.
- Progress is tracked here, not in a `.superpowers/` ledger: this checklist is the repo's record. Cost if wrong: none.
- `SendPanicStop` checks `esp_http_client_init` for NULL (posts the transport-failure modal and returns), though the task doesn't list it: it's the safety control, and the next calls would dereference NULL. `SendSyncRequest` and `SendScriptCommand` keep the unchecked call (other HTTP-client debt, out of scope). Cost if wrong: none.

**Results (code):**
- Scratch host check (`panicFailureMessage`'s text compiled out of the source with g++ 13.3, 8 cases): RED first (function missing), then GREEN, 0 failures.
- `./idf.sh build` passes (`1.0.0-dev.63`, app 0x1b1380 bytes, 15% of the partition free). `git status --porcelain` lists only the three changed sources, so no `sdkconfig` or lock churn.
- `grep -rn 'getDestination().c_str()' main/` prints nothing.
- clang-format 18.1.8: clean on the three files.

**Deferred minor:** `sendToUiQueue` takes `char *`, so each string literal passed to it warns (`-Wwrite-strings`). This change adds two more of the existing seven in `astros_http_client.cpp`. Making the parameter `const char *` would clear them all (HTTP-client debt, project E).

**Final review** (fresh reviewer, Opus; verdict "with fixes"). No code findings: it checked the three review-focus cases against ESP-IDF 5.2.2 and the Server's source and agreed with the three rulings above. Every finding below was re-checked against the source before acting.
- Final: fixed QA case 7. The Server's 503 fires only when serial setup was skipped at startup (`isSerialWorkerAvailable()` is `serialWorker !== undefined`, and `setupSerialPort()` always sets it). An unplugged device still gets 200. The case now uses `NODE_ENV=test`, and says why an unplugged device shows `Panic stop sent`.
- Final: fixed QA cases 2 and 10. Against a responsive Server they pass with `xQueueSend` too: requests finish between taps, and each response's modal (800×480, `ui_mainscreen.c:211-212`) catches the next taps. Both now point the Screen at an unreachable server IP so the queue builds, and read the order from the log.
- Final: fixed the "v0.2.0" label in this branch's docs (`CLAUDE.md`, QA case 6, this checklist). Re-graded from Minor to Important by effect: case 6 told a tester to expect the wrong status. `b59cac87` (2026-04-08) is in none of the Server's tags (`v0.1.0`, `v0.2.0`, `v.0.3.0`, all 2023); its `package.json` said `1.0.0-dev.3`. The cutoffs are now stated by commit.
- Final: Ruling: the "Bench, queue order" acceptance check runs by QA case 2's method, because the literal method can't fail. The evidence (log order) is unchanged. Cost if wrong: none.
- Final: Ruling: the Contract's "404 a Server older than v0.2.0" and "503 the Server's serial link is down" wording is wrong in the same two ways, and so is the spec. It stays unchanged here (the Contract is pinned); raised with Jeff.
  - Jeff ruled 2026-12-06: update the Contract to match reality. Done in the Contract (see its amendment note) and the spec. Re-checking the Server source also showed the 503 has a second message: an incompatible database is refused by the Server's write guard before the serial guard is reached. Read-only mode doesn't block panic (it's allowlisted); a flash does (423).
- Final: minor (deferred): a Panic press is dropped with no log or modal when `wifiQueue` stays full for 500 ms (`main.cpp`, `onPanicStop`). Rare: 10 items must queue behind a slow request. Backlog.
- Final: minor (deferred): "with no `?id=panic`" (acceptance line, QA case 1) checks nothing, since `esp_http_client_get_url` never prints the query. The path is what tells old firmware from new.
- Final: minor (deferred): QA case 4 could warn that ESP-IDF logs "This request requires authentication, but does not provide header information for that" on the 401.
- Final: minor (deferred): `PLAN.md`'s Backlog line numbers for the API-key logs are stale. Fixed in `PLAN.md` at session close.
- Final: Ruling (the reviewer's declined-to-judge list), each standing for T-005:
  - Unlocked `std::string` settings: project A already lists it.
  - API key logged in full: Backlog.
  - Unchecked `esp_http_client_init` in sync and script requests: out of scope, as ruled above.
  - Double modals from `httpSyncHandler` and `httpScriptHandler`: pre-existing; Backlog.
  - Every response's full-screen modal covers Panic Stop, so stopping right after a script press takes two taps: pre-existing UI. Backlog (B or T-006), since it delays the safety control.
  - The Server answering `/panicStop` with 200 after its serial link dropped: Server behavior; raised with Jeff for AstrOs.Server's backlog.
  - `isWifiConnected` stays true while reconnecting: project A.
  - An unset key goes out as `x-token: error`: harmless, a 401.
  - Two front-sends run in reverse order (Clear then Panic behind a busy request would end with Clear): T-006 must handle it; raised with Jeff.
  - 500 ms blocking queue sends inside LVGL handlers: pre-existing, and the task pins the 500 ms.
  Cost if wrong: each item is recorded where its owner will see it.

**Results (bench, 2026-12-06, Jeff with the agent reading the logs).** Setup:
- Firmware `1.0.0-dev.67`, which is this branch at `7affc25`; `main/` hasn't changed since `8aaba5d`. Flashed to the WZ8048C050 over its CH340.
- Router mode, Server IP pointed at a laptop running AstrOs.Server `develop` with T-031, on port 80 through a bridge to its port 3000.
- Evidence came from three places: the serial monitor, the Server's log, and `curl http://<server>/api/panicState` from the laptop.

`.docs/qa/panic-stop.md` cases 1–5 (the acceptance cases) all pass:
- **Case 1, Panic Stop:**
  - The modal read `Panic stop sent` and the playlist stopped.
  - Screen log: `Sending panic stop`, then `URL: http://<server>/api/panicStop, STATUS: 200`, 30 ms later.
  - Server log: `panic stop`, then `POST /panicStop 200` (5 ms). `/api/panicState` read `{"inPanicStop":true}`, and Jeff cleared it from the web UI.
- **Case 2, queue order.** Server IP was set to a dead address on the subnet (no ping reply, ARP `FAILED`). Every request hung for its 5 s connect timeout, then failed with `ESP_ERR_HTTP_CONNECT`. Three rounds of taps, in send order:
  - Round 3, the textbook one: script, **panic**, script, script.
  - Round 2: script, **panic**, **panic**, script, script. Panic was tapped twice, and both copies went to the front.
  - Round 1: script, **panic**, script, **panic**, then five scripts. A second batch of taps landed while the 3rd request was in flight. Its panic still went ahead of all five scripts queued behind it, and those kept their tap order.
  - In every round, panic waited only for the one request already in flight.
  - Each failed panic posted one modal, against two for each failed script (pre-existing double modals; Backlog). No reboot across 18 failed requests.
- **Case 3, no regression:**
  - Sync: `remotecontrolsync, STATUS: 200, LENGTH: 356` and `Sync Complete`.
  - Script: `remotecontrol, STATUS: 200`, `Script sent`, and the Server logged `running playlist`.
  - Afterwards the Server logged `Timeout for message` with `controllerStatus:{}`. That's its wait for a droid controller's acknowledgement, after the Screen already had its 200, so it's outside T-005.
- **Case 4, wrong key** (one character changed, same length):
  - Modal: `Panic stop failed (401): check the API key, or update AstrOs.Server`.
  - Server log: `Invalid API key`, `POST /panicStop 401`. `/api/panicState` stayed `false`.
  - A sync afterwards gave 200, which shows the key was restored.
- **Case 5, empty key:**
  - The Screen logged the key as set to `''` (length 0). The modal showed the same 401 text, and the Server logged `Invalid API key`.
  - No crash or reboot; uptime ran straight through. `/api/panicState` stayed `false`.
  - ESP-IDF also logged its `This request requires authentication…` warning on each 401, as the deferred minor above expects.

Cases 6–11 weren't run: they cover older Servers, a 503 Server, an unreachable Server, WiFi down, a panic during a sync, and other statuses. The task's acceptance doesn't need them, and they stay in the plan as its regression suite.
