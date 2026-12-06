# QA: Panic Stop

Covers the Screen's Panic Stop button: `POST /api/panicStop` (T-005). Run it after any change to `SendPanicStop`, `panicFailureMessage`, `onPanicStop` or the HTTP client's request setup, and against each new AstrOs.Server release.

## Preconditions

- The Screen runs a build with T-005 (the boot log's `App version:` line), with `./idf.sh -p <port> monitor` attached.
- AstrOs.Server includes T-031 (API-key access to `/panicStop` and `/panicClear`). No Server release has it yet: run its `develop`.
- The Screen is on WiFi (green indicator), reaching the Server as its access point or through a router. The API key in Settings is the one from the Server's Utility page. Sync has run.
- One button runs a script long enough to see it stop.
- The Server's web UI is open, to clear panic after each case that sets it. While panic is set, the Server answers scripts with 200 but drops them.
- A laptop on the same network, for `curl`.

## Test cases

### 1. Panic Stop stops the droid
1. Press the long script's button, then Panic Stop.

**Expected:**
- The modal reads `Panic stop sent`, and the droid stops.
- The serial log has `Sending panic stop`, then `HTTP_EVENT_DISCONNECTED => URL: http://<server>/api/panicStop, STATUS: 200`, with no `?id=panic`.
- The Server logs `panic stop`, and `curl http://<server>/api/panicState` prints `{"inPanicStop":true}`.

Clear panic from the web UI afterwards.

### 2. Panic goes ahead of queued scripts
Against a responsive Server this can't fail: each request finishes before the next tap, and every response puts up a full-screen modal that catches the taps. So make requests hang:
1. In Settings, check "Using WiFi Router" and set Server IP to an address on the Screen's subnet that nothing answers (check with `ping` from the laptop). Leave the field. A request to it hangs until its connect timeout: about 5 s for a script, 10 s for a sync.
2. On the main screen, within a second or two: tap three script buttons, then Panic Stop.
3. Wait for the requests to time out. Then restore the Server IP and the router setting.

**Expected:** the log shows the first `Sending script command`, then `Sending panic stop`, then the other two `Sending script command` lines. The order is the evidence: panic waits for the one request in flight, never for the queued ones. Every request fails here (`Failed to send …` modals), panic included.

### 3. Sync and scripts still work
1. Sync in Settings, close Settings, press a script button.

**Expected:** `Sync Complete` and the Server's button names, then `Script sent` and the script runs. (A script while panic is set also reads `Script sent`, but the Server drops it: clear panic first.)

## Edge cases / negative tests

### 4. Wrong API key
1. In Settings, change one character of the API key and leave the field. Press Panic Stop.

**Expected:** `Panic stop failed (401): check the API key, or update AstrOs.Server`, and `/api/panicState` still prints `{"inPanicStop":false}`. Restore the key.

### 5. Empty API key
1. Clear the API key field, leave it, press Panic Stop.

**Expected:** no crash or reboot; the same 401 message as case 4. Restore the key.

### 6. A Server without T-031
1. Point the Screen at an AstrOs.Server that lacks T-031, if one is at hand. Press Panic Stop.

**Expected:** a Server from `b59cac87` (2026-04-08, when `POST /panicStop` arrived) up to T-031 gives `Panic stop failed (401): check the API key, or update AstrOs.Server`. An older Server has no such route and gives `Panic stop failed (404): update AstrOs.Server`. (The Server's release tags, `v0.1.0`–`v.0.3.0`, are from 2023 and predate both.)

### 7. The Server's serial services are unavailable
The Server answers 503 for two reasons only: it skipped serial setup at startup (started with `NODE_ENV=test`; its log says `Skipping serial port setup`), or its database is newer than it supports (which blocks every route). An unplugged or failed serial device doesn't do it: the Server still answers 200, so the Screen shows `Panic stop sent` though nothing reached the droid. That's Server behavior; the Screen can't tell.
1. Start a development Server with `NODE_ENV=test`. Press Panic Stop.

**Expected:** `Panic stop failed (503): check the Server (serial link or database)`. If such a Server isn't practical, leave this case to case 11.

### 8. The Server can't be reached
1. Stop the Server (or set a wrong server IP in router mode) while WiFi stays up. Press Panic Stop.

**Expected:** after the connect timeout (5 s at most), `Failed to send panic stop command`. The log names the error (`ESP_ERR_HTTP_CONNECT` or similar).

### 9. WiFi down
1. Disconnect WiFi (turn the access point off and wait for the red indicator). Press Panic Stop.

**Expected:** `Not connected to wifi`; nothing is sent.

### 10. Panic during a sync
A sync to a responsive Server finishes at once, and its `Sync Complete` modal must be dismissed before Panic can be pressed. So use case 2's unreachable Server IP:
1. Set it as in case 2, step 1. Press Sync, close Settings, then within a few seconds tap two script buttons and Panic Stop.
2. Wait for the requests to time out, then restore the Server IP and the router setting.

**Expected:** the log shows `Syncing scripts`, then, when the sync times out (about 10 s), `Sending panic stop` ahead of both `Sending script command` lines.

### 11. Other statuses
A firmware flash running on the Server gives `Panic stop failed (423): a firmware flash is running`, and a Server-side error gives `Panic stop failed (500): the Server hit an internal error`. Any other non-2xx status shows `Panic stop failed (<status>)` with no reason. These are hard to provoke on demand; check them when the situation arises.
