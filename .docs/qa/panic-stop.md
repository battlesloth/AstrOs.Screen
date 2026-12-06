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
1. Tap three script buttons, then Panic Stop, as fast as you can.

**Expected:** `Sending panic stop` appears in the log ahead of every `Sending script command` still waiting in the queue. The first script may already be in flight; panic waits for that one request, never for the queued ones. Clear panic afterwards.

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
1. Point the Screen at an AstrOs.Server from v0.2.0 on that lacks T-031, if one is at hand. Press Panic Stop.

**Expected:** `Panic stop failed (401): check the API key, or update AstrOs.Server`. A Server older than v0.2.0 gives `Panic stop failed (404): update AstrOs.Server`.

### 7. The Server's serial link is down
1. Start the Server without its serial device (unplug the USB link to the droid's controller, then restart the Server). Press Panic Stop.

**Expected:** `Panic stop failed (503): check the Server (serial link or database)`.

### 8. The Server can't be reached
1. Stop the Server (or set a wrong server IP in router mode) while WiFi stays up. Press Panic Stop.

**Expected:** after the connect timeout (5 s at most), `Failed to send panic stop command`. The log names the error (`ESP_ERR_HTTP_CONNECT` or similar).

### 9. WiFi down
1. Disconnect WiFi (turn the access point off and wait for the red indicator). Press Panic Stop.

**Expected:** `Not connected to wifi`; nothing is sent.

### 10. Panic during a sync
1. Press Sync, then immediately close Settings and press Panic Stop.

**Expected:** the sync finishes or times out (10 s at most), then panic is sent next and shows `Panic stop sent`.

### 11. Other statuses
A firmware flash running on the Server gives `Panic stop failed (423): a firmware flash is running`, and a Server-side error gives `Panic stop failed (500): the Server hit an internal error`. Any other non-2xx status shows `Panic stop failed (<status>)` with no reason. These are hard to provoke on demand; check them when the situation arises.
