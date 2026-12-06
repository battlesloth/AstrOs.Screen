# T-005: Send Panic Stop to the Server's POST /api/panicStop

<!-- File: .docs/tasks/T-005-panic-stop-route.md. Branch: feature/T-005-panic-stop-route. PR title: "T-005: Send Panic Stop to the Server's POST /api/panicStop".
     Everything above "Implementation checklist" is written and committed BEFORE implementation code.
     Sizing rules and rationale: .docs/agentic-workflow.md §1. -->

## Context

On the 2026-12-05 bench, Panic Stop got a 404. The firmware sends `GET /api/remotecontrol?id=panic`, but AstrOs.Server dropped that in v0.2.0 (`b59cac87`) for `POST /panicStop`. Jeff's ruling: the Server is correct and the Screen is out of date.
- Design: `.docs/specs/20261205-1908-panic-stop-and-clear-design.md`.
- Project: `PLAN.md` § Panic Stop and Clear Panic.
- This task makes Panic Stop work again. T-006 adds Clear Panic.

**Depends on AstrOs.Server T-031** (`/panicStop` and `/panicClear` accept `x-token`). The code can be written first, but the bench needs a Server running T-031; without it, Panic Stop gets a 401.

## Contract (pinned — do not change)

- **The request:** `POST /api/panicStop` to the configured destination (the server IP in router mode, else the WiFi gateway). Header `x-token: <API key>`. No body, no query.
- **Its responses:**
  - 200 `{"message":"success"}`;
  - 401 wrong API key, or a Server without T-031;
  - 404 a Server older than v0.2.0;
  - 423 a firmware flash is running;
  - 500 an internal error on the Server;
  - 503 the Server's serial link is down (`Serial services unavailable`), or its database is incompatible.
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

- [ ] `./idf.sh build` passes, and `git status --porcelain` is clean afterwards (no `sdkconfig` or lock churn).
- [ ] `grep -rn 'getDestination().c_str()' main/` prints nothing.
- [ ] The serial log for a Panic press shows `URL: http://<server>/api/panicStop`, with no `?id=panic`.
- [ ] **Bench (Jeff, Server running T-031):**
  - Panic Stop shows `Panic stop sent`.
  - The Server logs `panic stop`, and `curl http://<server>/api/panicState` from the laptop prints `{"inPanicStop":true}`. Clear it from the web UI afterwards.
- [ ] **Bench, queue order:** tap three script buttons, then Panic Stop, quickly. The log shows `Sending panic stop` ahead of every script command still waiting in the queue.
- [ ] **Bench, wrong API key** (temporarily, in Settings): Panic Stop shows `Panic stop failed (401): check the API key, or update AstrOs.Server`. Restore the key afterwards.
- [ ] **Bench, no regression:** Sync and a script button still work.
- [ ] `.docs/qa/panic-stop.md`, `CLAUDE.md` and `.docs/qa/local-build.md` are updated.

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
- [x] Docs: `.docs/qa/panic-stop.md`, `CLAUDE.md`, `.docs/qa/local-build.md`, README (a new Requirements section, naming the Server's `develop`: no Server release includes T-031 yet; its newest tag is `v.0.3.0`)
- [ ] Final review (fresh reviewer) and its fixes
- [ ] Bench (Jeff): the acceptance cases, with a Server running T-031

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
