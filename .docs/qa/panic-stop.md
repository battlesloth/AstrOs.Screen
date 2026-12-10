# QA: Panic Stop and Clear Panic

Covers the Screen's Panic button.
- Panic Stop, `POST /api/panicStop` (T-005).
- Clear Panic, `POST /api/panicClear`, and the button following the Server's panic state, which the Screen polls with `GET /api/panicState` (T-006).

Run it after any change to `SendPanicStop`, `SendPanicClear`, `CheckPanicState`, `lib_native/AstrOsRequestMessages/` (the texts, including `panicFailureMessage`), `PanicSlot`, `onPanicStop`, `wifiTask`'s `PANIC_BUTTON` case, the poll timer or the HTTP client's request setup, and against each new AstrOs.Server release. The refusals while WiFi is down are `server-connection.md` case 5.

## Preconditions

- The Screen runs a build with T-006 (the boot log's `App version:` line), with `./idf.sh -p <port> monitor` attached.
- AstrOs.Server includes T-031 (API-key access to `/panicStop` and `/panicClear`). No Server release has it yet: run its `develop`.
- The Screen is on WiFi (green indicator), reaching the Server as its access point or through a router. The API key in Settings is the one from the Server's Utility page. Sync has run.
- One button runs a script long enough to see it stop.
- The Server's web UI is open (its mobile remote for cases 13 and 17). While panic is set, the Server answers scripts with 200 but drops them; clear it after each case that sets it, from the Screen or the web UI.
- A laptop on the same network, for `curl`.

## Test cases

### 1. Panic Stop stops the droid
1. Press the long script's button, then Panic Stop.

**Expected:**
- The modal reads `Panic stop sent`, and the droid stops.
- The serial log has `Sending panic stop`, then `HTTP_EVENT_DISCONNECTED => URL: http://<server>/api/panicStop, STATUS: 200`, with no `?id=panic`, then `Server panic state: panicked`.
- The Server logs `panic stop`, and `curl http://<server>/api/panicState` prints `{"inPanicStop":true}`.
- Behind the modal, the button now reads `clear panic`, in blue (case 12).

Clear panic afterwards.

### 2. Panic goes ahead of queued scripts
Against a responsive Server this can't fail: each request finishes before the next tap, and every response puts up a full-screen modal that catches the taps. So make requests hang:
1. In Settings, check "Using WiFi Router" and set Server IP to an address on the Screen's subnet that nothing answers (check with `ping` from the laptop). Leave the field. A request to it hangs until its connect timeout: about 5 s for a script, 10 s for a sync.
2. On the main screen, within a second or two: tap three script buttons, then Panic Stop.
3. Wait for the requests to time out. Then restore the Server IP and the router setting.

**Expected:** `Sending panic stop` comes after at most one request, the one in flight when Panic was tapped, and ahead of every `Sending script command` still queued. The order is the evidence: panic never waits for a queued script.
- Usually that's the first `Sending script command`, then `Sending panic stop`, then the other two.
- The panic-state poll also hangs on the dead address, for 2 s out of every 5 (a `Panic state check failed` line). If a check was in flight when you tapped, panic goes out right after it, ahead of all three scripts. That's also a pass.
- Every request fails here, panic included: `Can't reach the Server at <ip>` for each script, `Panic Stop NOT sent: can't reach the Server at <ip>` for the panic. A `Panic state check failed` line follows the panic's failure.

### 3. Sync and scripts still work
1. Sync in Settings, close Settings, press a script button.

**Expected:** `Sync Complete` and the Server's button names, then `Script sent` and the script runs. (While the Screen knows panic is set, it refuses scripts instead: case 14.)

## Edge cases / negative tests

### 4. Wrong API key
1. In Settings, change one character of the API key and leave the field. Press Panic Stop.

**Expected:** `Panic stop failed (401): check the API key, or update AstrOs.Server`, and `/api/panicState` still prints `{"inPanicStop":false}`. The button stays `panic stop`: `/api/panicState` needs no key, so the state check still works.

2. Still with the wrong key, panic from the web UI, wait for the button to read `clear panic`, and tap it.

**Expected:** `Clear panic failed (401): check the API key, or update AstrOs.Server`, and the button stays `clear panic`. Restore the key, and clear panic.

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

**Expected:** after the connect timeout, `Panic Stop NOT sent: can't reach the Server at <ip>`, naming the IP it tried. The log has `HTTP request failed: ESP_ERR_HTTP_CONNECT`, then `Panic state check failed`.
- With a wrong IP, the wait is up to about 7 s: a panic-state check may be in flight (2 s), then the panic's own 5 s connect timeout.
- With the Server process stopped but its host up, the connection is refused at once, and the modal comes within about 2 s (case 16).
- Behind nginx (production), a stopped API answers `502 Bad Gateway` instead: `Panic stop failed (502)`.

### 9. WiFi down
1. Turn the access point off and wait for the amber indicator (the Screen retries forever, so it doesn't go red). Press Panic Stop.

**Expected:** `Panic Stop NOT sent: WiFi is reconnecting`; nothing is sent.

2. Red instead (Connect with a wrong password, refused twice: `server-connection.md` case 10). Press Panic Stop.

**Expected:** `Panic Stop NOT sent: not connected to WiFi`. Re-enter the right password afterwards.

### 10. Panic during a sync
A sync to a responsive Server finishes at once, and its `Sync Complete` modal must be dismissed before Panic can be pressed. So use case 2's unreachable Server IP:
1. Set it as in case 2, step 1. Press Sync, close Settings, then within a few seconds tap two script buttons and Panic Stop.
2. Wait for the requests to time out, then restore the Server IP and the router setting.

**Expected:** the log shows `Syncing scripts`, then, when the sync times out (about 10 s), `Sending panic stop` ahead of both `Sending script command` lines. If a panic-state check was in flight when you pressed Sync (case 2), the sync waits for it, and panic can then go out ahead of the sync as well: also a pass.

### 11. Other statuses
A firmware flash running on the Server gives `Panic stop failed (423): a firmware flash is running`, and a Server-side error gives `Panic stop failed (500): the Server hit an internal error`. Any other non-2xx status shows `Panic stop failed (<status>)` with no reason. Clear Panic shows the same texts, starting `Clear panic failed`. These are hard to provoke on demand; check them when the situation arises.

## Clear Panic and the panic state (T-006)

### 12. Clear panic from the Screen
1. Press Panic Stop, and dismiss the `Panic stop sent` modal. It covers the whole screen, button included (project B).
2. Tap the button, which now reads `clear panic`.

**Expected:**
- After step 1: within about 1 s of the press, the button reads `clear panic`, in blue (`0x2A5A97`, the web remote's), with the label inside the button.
- After step 2: the modal reads `Panic cleared`, and the button returns to `panic stop`, red.
- The log has `Sending clear panic`, then `URL: http://<server>/api/panicClear, STATUS: 200`, then `Server panic state: clear`. `/api/panicState` prints `{"inPanicStop":false}`.

### 13. Panic and clear from the web UI
1. Panic from the web UI's mobile remote (hold Stop All). Wait, watching the Screen.
2. Clear it from the web UI (hold Clear Panic). Wait.

**Expected:** within about 5 s of each (the poll interval plus one check's round trip), the Screen's button turns into `clear panic`, then back to `panic stop`, with no modal. The log shows `Server panic state: panicked`, then `clear`.

### 14. A script button while panicked
1. Panic (from the Screen or the web UI) and wait for `clear panic`. Press a script button.

**Expected:** the modal reads `Panic stop is active, clear it first`. The log has `Script <id> refused: panic stop is active` and no `Sending script command`, and the Server logs no `/remotecontrol`. Clear panic afterwards.

## Clear Panic edge cases

### 15. Repeated taps collapse
1. Set an unreachable Server IP, as in case 2, step 1.
2. Tap a script button, then Panic Stop three times quickly.
3. Wait for the requests to time out. Restore the Server IP and the router setting.

**Expected:** one `Sending panic stop` and one `Panic Stop NOT sent: can't reach the Server at <ip>` modal. Taps that land while a panic wake-up is queued change what it sends but queue nothing: the last tap wins.
- The panic goes out after the request in flight. That's usually the script's, so `Sending panic stop` follows its failure.
- If a panic-state check was in flight when you tapped (case 2), the panic goes out right after the check, ahead of the script. That's also a pass.

### 16. The Server stopped for a minute
1. With WiFi up, stop the Server process for one minute; leave its host on the network. (In production, stop the API behind nginx.) With the host down instead, requests wait for their connect timeouts: that's case 8. Watch the log.
2. During that minute, press Panic Stop once.
3. Start the Server again.

**Expected:**
- No modal appears from the state checks.
- The log has at most one `Panic state check failed` per 5 s from the poll, plus one right after the panic (step 2). ESP-IDF adds its own `transport_base` error lines. There's no `Failed to send message to UI update queue` and no `Wifi Task Stack HWM`.
- Panic Stop's failure modal appears within about 2 s of the press: `Panic Stop NOT sent: can't reach the Server at <ip>`, or `Panic stop failed (502)` behind nginx.
- After the restart, checks succeed silently, and the button shows the Server's state (a restarted Server isn't panicked).

### 17. WiFi dropped and reconnected while panicked
The panic state must change while the Screen is off the network. If it doesn't, the button is already right when WiFi returns, and the case tests nothing.
1. Panic, and wait for `clear panic`.
2. Drop the Screen's WiFi: turn the access point off and wait for the indicator next to the Panic button to leave green (amber while it retries). If the laptop or the Server shares that access point, drop only the Screen instead. In Settings, type a wrong WiFi password and press Connect: `Connect` drops the current connection first. The Screen saves the password, so step 4 restores the right one.
3. While it's down, clear panic on the Server. If the web UI can't reach it, run this on the Server's host: `curl -X POST -H "x-token: <API key>" http://localhost:3000/api/panicClear` (T-031 accepts the key). Check with `curl http://localhost:3000/api/panicState`.
4. Bring the WiFi back: turn the access point on, or type the right password and press Connect.

**Expected:**
- While the WiFi is down, tapping the button (which reads `clear panic`) shows `Clear Panic NOT sent: WiFi is reconnecting` while amber, or `Clear Panic NOT sent: not connected to WiFi` at red (the wrong password).
- Within about 1 s of the indicator turning green, the button returns to `panic stop`, red, and the log shows `Server panic state: clear`.

5. Panic again, wait for `clear panic`, and reboot the Screen (tap RESET).

**Expected:** the button reads `panic stop` at boot, then `clear panic` within about 1 s of WiFi connecting.
