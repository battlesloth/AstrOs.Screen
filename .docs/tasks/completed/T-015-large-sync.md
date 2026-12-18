# T-015: Load a sync of any realistic size, and never save one the Screen can't read

<!-- File: .docs/tasks/completed/T-015-large-sync.md. Branch: fix/T-015-large-sync, from release/rel_1.0. PR title: "T-015: Load a sync of any realistic size". -->

## Context

Bench, 2026-12-18, on `v1.0.0` (Jeff: "sync is completing but the buttons aren't updating"). The serial log of one sync:

- The Server answered 200 with more than four pages. The Screen kept exactly 2,048 bytes of it, ending partway through page 5 (`…"command":"s1790`).
- `Successfully saved /sdcard/scripts.json (2048 bytes)`, over the good file.
- `No scripts found, loading default script`, and all nine buttons read `None`. The modal still said `Sync Complete`.

The cause: `SendSyncRequest` collects the body in a `MAX_HTTP_OUTPUT_BUFFER` (2048) array on `wifiTask`'s 8 KB stack, and `httpSyncHandler` drops what doesn't fit. T-011's length check counts the bytes received, not the bytes kept, so it passes. Nothing parses the body before it replaces `scripts.json`. The limit dates from 2024-10-29 and was in the `PLAN.md` Backlog. A page is 430–510 bytes on Jeff's Server, so the fifth page breaks it.

Jeff, 2026-12-18: "lets fix it", on the proposal below, from `release/rel_1.0` so the merge publishes `v1.0.1`.

## Contract (pinned — do not change)

- **The Server's sync:** `GET /api/remotecontrolsync` with `x-token`, answering `{ "pages": [ [ {name, command} ×9 ], … ] }`. The Server doesn't change.
- **`scripts.json`** on the SD card stays the sync's body, byte for byte. `{"pages":[]}` is still a good sync: it saves, and shows the default page.
- **T-011:** one modal per request, posted after `esp_http_client_perform()` returns; only a complete 2xx is saved; every existing text. New texts are added, none changed.
- Queue message ownership, the LVGL lock, stack sizes, `sdkconfig`, the partition table.

## Task

Native tests first, seen failing, then the code.

1. **`lib_native/AstrOsResponseBody`** (PURE, header-only), `ResponseBody`:
   - `ResponseBody(size_t limit)` reserves the limit up front: one allocation, which lands in PSRAM because it's over `CONFIG_SPIRAM_MALLOC_ALWAYSINTERNAL` (16 KB), so internal RAM isn't touched;
   - `append(const char *data, int length)`, `tooLarge()`, `text()`;
   - past the limit it keeps nothing: `text()` is `""`, so a cut-off body can't be used by mistake.
2. **`AstrOsRequestMessages`:**
   - `RequestOutcome` gains `TooLarge` and `Unreadable`, with the texts `Sync failed: too many button pages for the Screen` and `Sync failed: couldn't read the Server's reply`. Only a sync has them; another kind gets its fallback text.
   - New `syncOutcome(outcome, status, SyncBodyState{tooLarge, cutOff, readable})` decides what a sync came to. Anything but a 2xx passes through, so a 401 still names the API key. For a 2xx: too large, then cut off (`NoReply`, as today), then unreadable, else `Sent`.
   - `shouldSaveSync` doesn't change: the new outcomes aren't `Sent`.
3. **`main/scripts/`:** `static bool AstrosScript::IsReadable(const std::string &blob)`: the JSON parses, `pages` is an array of pages of exactly nine buttons, and every button has a string `name` and `command` (what `LoadScript` dereferences).
4. **`main/httpclient/`:** `SendSyncRequest` uses the above with a 32 KB limit (about 65 pages), and `httpSyncHandler` appends to the `ResponseBody`. It copies a chunked body too: ESP-IDF has already decoded it, and `IsReadable` now catches an incomplete one. `sendToUiQueue` takes `const char *`.
5. **Logs:** the three lines that print the whole script JSON (`Received data`, `Loading script`, `Scripts file found`) print its size instead. At 115200 baud each print of 2 KB took about 0.2 s.
6. **Docs:** `server-connection.md` (new cases; 16 and 19 quote `Received data:`), both lib READMEs, `CLAUDE.md` (the modules and Server contract sections), `PLAN.md`.

## Acceptance criteria

- [x] `scripts/native-tests.sh` and `scripts/check-native-purity.sh` pass, each new test seen failing first.
- [x] `./idf.sh build` passes with no new warning, and `scripts/check-format.sh` is clean.
- [x] Bench: a sync of Jeff's real config (five or more pages) fills every page's buttons, and they survive a reboot.
- [ ] Bench: an unreadable 200 shows its message and keeps the buttons. **Not run:** Jeff skipped case 21 (2026-12-18). The native tests and the host check cover the decisions; the modals haven't been seen on the Screen.
- [x] Docs updated.

## Out of scope

- `Sync Complete` covering `Failed to save scripts` (Backlog).
- Parsing in a PURE lib, which needs cJSON on the host (Backlog). `IsReadable` is checked on the bench.
- `LoadScript`'s unchecked fields for a `scripts.json` already on the card (Backlog). `IsReadable` keeps new ones out.
- The API key in the logs (Backlog).
- A page limit on the Server.

## Verification

- `scripts/native-tests.sh`: all pass, including suite `ResponseBody` and the new `RequestMessages` tests. `scripts/check-native-purity.sh` passes.
- `./idf.sh build` passes. `scripts/check-format.sh origin/release/rel_1.0 HEAD` is clean.
- Bench, on the flashed build: `.docs/qa/server-connection.md` cases 20 (a sync over 2 KB) and 21 (a reply the Screen can't read), and no `Wifi Task Stack HWM` or `UI Update Task Stack HWM` warning during either.

## Implementation checklist

- [x] Tests first: 10 new (6 in suite `ResponseBody`, 4 in `RequestMessages`), run against stubs with `v1.0.0`'s behavior (keep what fits, report `Sent`), so they failed on the bug itself.
- [x] `ResponseBody`, `syncOutcome` and the two texts. Green: 87 native tests; purity OK.
- [x] `AstrosScript::IsReadable`, `SendSyncRequest`, `httpSyncHandler`, the log lines. `IsReadable` and `LoadScript` checked on the host against ESP-IDF's cJSON with a throwaway harness (ASan and UBSan): six pages (2,669 bytes) load, and the same body cut at 2,048 is refused, as are nine other cases.
- [x] The commit's security review found three ways a 32 KB body could crash the Screen where a 2 KB one couldn't, or could more easily. All three fixed:
  - a long button name overflowed `uiUpdateTask`'s stack in `setButtonNameFromString`, which no longer copies it (LVGL does);
  - deeply nested JSON overflowed the parsing task's stack: `CJSON_NESTING_LIMIT` is 16, not 1000 (root `CMakeLists.txt`);
  - thousands of tiny pages used far more memory than their size: `IsReadable` requires nine buttons a page, as the contract says. Four host checks, seen failing first.
- [x] Docs: `server-connection.md` cases 20 and 21, both lib READMEs, `CLAUDE.md`.
- [x] Bench, 2026-12-18, `1.0.0-dev.159` (app-flash, settings kept), Jeff's Server:
  - Before the sync, the file `v1.0.0` had cut off loaded as 2,048 bytes and gave the default page.
  - Case 20: `Sync request ended: ESP_OK, status 200, 4232 bytes`, saved whole, ten pages. The log shows the names of all ten as Jeff paged through. No error and no `Stack HWM` warning.
  - The names survived a power cycle (Jeff; not in the log, since USB was unplugged).
  - Not run: a button press on a later page during the capture, and case 21 (skipped by Jeff).
