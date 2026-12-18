# QA: WiFi and the connection to the Server

Covers the Screen's WiFi and its requests to the Server: joining, retrying after a drop or a boot with the access point down, the status color, scanning, presses while WiFi is down, and what a failed request says.
- The WiFi controller task retries forever and owns the status (T-009).
- A new password that's refused twice stops with red and a message; the `wifiProven` key remembers whether the saved password has ever worked, so boot follows the same rule (T-010).
- A press refused for WiFi says whether it's reconnecting or off. A failed request names its cause: the Server's IP, no answer, the API key, a status, or WiFi dropping. Each request shows one modal, and a failed sync keeps the buttons (T-011).
- A sync loads whole up to 32 KB, and a reply the Screen can't read is never saved (T-015).

The decisions themselves (waits, the 30 s abandon, guards, scans during attempts, stale timers) are pinned by T-008's native tests (`scripts/native-tests.sh`, suite `WifiReconnect`). This plan covers the wiring on the Screen. Run it after any change to `main/wifi_controller/`, `lib_native/AstrOsWifiReconnect/`, the `WIFI_*` cases in `uiUpdateTask`, or what reads `LinkState()`. Run cases 4, 5 and 14–21 after any change to `lib_native/AstrOsRequestMessages/` (pinned by suite `RequestMessages`), `lib_native/AstrOsResponseBody/` (suite `ResponseBody`), `main/httpclient/`, `main/scripts/`, or the refusals in `main.cpp` (`refuseUnlessConnected`, at the press and in `wifiTask`). Run cases 9–13 after any change to `wifiProven` (`main/storage/`), the credentials payload (`lib_native/AstrOsWifiCredentials/`, pinned by suite `WifiCredentials`), `onWifiConnect`, `wifiTask`'s `CONNECT` case, or the boot path.

## Preconditions

- The Screen runs the build under test (the boot log's `App version:` line), with `./idf.sh -p <port> monitor --timestamps` attached. Flashing: hold BOOT, tap RESET, release BOOT, flash; tap RESET to boot (CLAUDE.md § Build / flash).
- A phone hotspot on 2.4 GHz, WPA2, that you can turn off and on. The Screen has joined it once (Settings → Scan → pick it → password → Connect), so it's the saved network.
- The Screen reaches a Server: router mode, with the Server IP set to the laptop's Server and the laptop on the hotspot, or the Server as the access point. On Jeff's bench, the laptop's Server through its port-80 socat bridge (`PLAN.md` § Panic Stop and Clear Panic). Sync has run.
  - If the laptop's only uplink is WiFi, keep it on the usual network: on the hotspot, it would lose its own connection at every outage. The Screen then can't reach the Server on the hotspot, so every panic check fails (`ESP_ERR_HTTP_CONNECT`). That makes case 2's poll check stricter, since any check sent while amber shows. Run case 6 last, back on the usual network.
- Joining the hotspot replaces the saved WiFi. **Afterwards, re-enter the usual network** in Settings and press Connect.
- Colors: green (143, 206, 0) connected; amber (255, 192, 0) connecting or retrying; red (184, 28, 28) off. The same color shows on the main screen's WiFi button and the settings screen's Connect button.
- Log lines quoted below are from the controller (`AstrOs Wifi Controller`) unless they say otherwise.
- **For cases 14–21:** Settings' "Using WiFi Router" and Server IP, to point the Screen elsewhere, and the API key field. Restore all three afterwards. Every modal logs `Received UI message: 8` (`AstrOs Screen`), which is how case 17 counts them.

## Test cases

### 1. Boot before the access point
1. Hotspot off. Tap RESET.
2. Wait 60 s. Note the time.
3. Hotspot on. Note the time the button turns green.

**Expected:**
- After boot: `WiFi connecting`, then a repeating cycle of `Joining <ssid>`, `Disconnected, reason 201` (no access point found, about 2.4 s later), `Retrying in N ms`, and `Timer N fired`. The waits run 1000, 2000, 4000, 8000, then 10000 ms every time after.
- The button stays amber throughout, never red. (Before T-009 it went red for good at about 16 s.)
- Green within about 15 s of the hotspot returning, with no press: `Associated, waiting for an IP address`, `Got IP, gateway <ip>`, `WiFi connected, gateway <ip>`, then a panic-state check. (Since T-011 the HTTP client reads the gateway from the controller, so the old `Gateway set to: <ip>` line is gone.)

### 2. Long drop while connected
1. Green. Hotspot off for 60 s. Note the drop time and the time the button turns amber.
2. Hotspot on. Note the return time and the time it turns green.

**Expected:**
- Amber within a few seconds of the drop: `Disconnected, reason 200` (beacon timeout) or similar, `WiFi connecting`, `Retrying in 1000 ms`, then the cycle of case 1.
- Green within about 15 s of the return, with no press. A phone hotspot can be seen before it lets anyone join: on the 2026-12-07 bench it refused joins for about 13 s after it came back (`reason 203`, then `205`), and green came 1.3 s after the first join it accepted. Count from that join if the log shows refusals.
- **The panic-state polls pause while amber:** no `Panic state check failed` (the HTTP client) comes later than 2 s after `WiFi connecting` (the checks' timeout), until the rejoin. Before that line, one or two may appear: checks sent before the Screen noticed the drop, which a beacon timeout (`reason 200`) takes about 6 s to report, while the 5 s poll keeps running. After the rejoin, the polls resume (the button follows the Server's panic state again within 5 s).

### 3. Repeated short drops
Pinned by T-008's native tests (`ShortDropsRejoinForever`, `ProvenNeverStops`). On the bench only if RF shielding is at hand.
1. Green. Block the signal for under 12 s, then unblock. Repeat ten times.

**Expected:** every round returns to green by itself. (Before T-009, the fifth retry since power-on was the last.)

### 4. A press while amber
1. During case 2's outage (amber), press a script button, then Sync in Settings.

**Expected:** each shows `WiFi is reconnecting. Try again in a moment` at once, with no 5 s wait, and the log shows no `Sending script command` or `Syncing scripts`.

2. Red (a wrong password, as in case 10): press a script button.

**Expected:** `Not connected to WiFi`, at once.

### 5. Panic while amber
1. During case 2's outage (amber), press Panic Stop.

**Expected:** `Panic Stop NOT sent: WiFi is reconnecting` at once, and no `Sending panic stop`. Tapping again gives the same modal: a refused tap leaves nothing queued.

2. While the Server is panicked (the button reads `clear panic`; panic from the web UI and wait for it), drop WiFi again and tap the button.

**Expected:** `Clear Panic NOT sent: WiFi is reconnecting`. At red instead of amber, either button says `… NOT sent: not connected to WiFi`. Clear panic afterwards.

### 6. Scan while connected
1. Green. Settings → Scan.
2. When the list fills, close Settings and press a script button.

**Expected:**
- `Scan requested`, `Scanning`, then `Found N access points` and one `SSID: …` line per network; networks below WPA-PSK log `Skipping network due to security level`. The spinner stops and the list fills.
- The button stays green throughout: no `WiFi connecting`, no `Disconnecting`.
- The script press right after gives `Script sent`.

### 7. Scan while amber
1. Green. Hotspot off; wait for amber.
2. Settings → Scan. Wait for the list to fill (other networks nearby; the hotspot itself is gone).
3. Hotspot on.

**Expected:**
- The list fills and the spinner stops.
  - During a wait: `Scanning` comes at once.
  - During an attempt: `Disconnecting: ESP_OK`, then about 5 s later `Timer N fired`, then `Scanning`. ESP-IDF cancels the attempt without posting a disconnect event, so the 5 s disconnect guard starts the scan, and the spinner runs about 7.5 s instead of 2.5 s. To land a scan in an attempt, press Scan again the moment a list fills: the controller tries a join right after every scan.
- After the scan, `Joining <ssid>` at once (a scan resets the waits), then the retry cycle resumes, starting again at 1000 ms.
- Green within about 15 s of the hotspot returning.

### 8. Ten-minute outage
1. Green. Hotspot off for 10 minutes.
2. Hotspot on.

**Expected:**
- The waits in the log settle at `Retrying in 10000 ms` and stay there.
- About 120 s into the outage, `Lost IP` (ESP-IDF's late notice of the drop) changes nothing: no `Disconnecting`, and the 10 s cycle carries on. It repeats about every 2 minutes while the outage lasts (ESP-IDF restarts its lost-IP timer at the next failed attempt), each time changing nothing.
- No `Wifi Controller Task Stack HWM` warning at any point.
- Green within about 15 s of the return, with no press.

### 9. Proven across a reboot
1. Settings → Connect to the hotspot with the right password. Green.
2. Hotspot off. Tap RESET.
3. Wait 30 s, then hotspot on.

**Expected:**
- Step 1: `Connecting to wifi network` (`AstrOs Screen`), then the controller's `Connect to <ssid>, pwd_len:N`, and green. Right after `WiFi connected`, `wifiProven stored` (`AstrOs Screen`), **once**. On the next controller item (usually the attempt's stale timer, 30 s later), no `Wifi Controller Task Stack HWM`: that's the first flash write on the controller's stack.
- After the reboot: `Saved network <ssid>, proven: yes` (`AstrOs Screen`), then amber and retrying (the case 1 cycle), never red. Green when the hotspot returns, with **no** second `wifiProven stored`: the key is written once per new password, never per join.
4. Tap RESET once more, with the hotspot on.

**Expected (step 4):** `Saved network <ssid>, proven: yes` again, and green with no `wifiProven stored`. This catches a boot that re-saves the credentials before reading the key, which steps 2–3 alone would miss.

### 10. Wrong password
1. Settings → pick the hotspot → type a wrong password → Connect.

**Expected:**
- `Joining <ssid>`, then `Disconnected, reason N`, `Retrying in 1000 ms`, another `Joining`, and a second refusal. Then `WiFi off` and `Password for <ssid> refused twice: stopped`, within about 15 s of the press. A phone hotspot often answers `205` (connection failed) between the two refusals (on the T-010 bench: `15`, `205`, `15`): `205` neither counts nor resets the count, so the stop comes at the second refusal, one retry later.
- The button turns red, and the modal reads `Couldn't join <ssid>: check the password`.
- No more `Joining` after that: the Screen waits for a Connect press.
- **Record the reason codes.** T-008's rules count 15 (4-way handshake timeout), 202 (auth fail) and 204 (handshake timeout) as a refused password. The T-010 bench saw 15 and 204. If the log shows another code, and the Screen keeps retrying in amber instead of stopping, the set changes in T-008's lib, with a test.

### 11. Reboot after a wrong password
1. After case 10, tap RESET.

**Expected:** `Saved network <ssid>, proven: no` (`AstrOs Screen`), then two refusals (the codes may differ from case 10's, and a `205` may come between them), red and the same modal. Not amber forever.

### 12. Field upgrade
1. With firmware from before T-010 (T-009's), Connect to the hotspot, so its credentials are saved with no `wifiProven` key.
2. Flash this build's app only, which keeps NVS: `./idf.sh -p <port> app-flash`, or the release's `-app.bin` at `0x10000` (`.docs/qa/release-flashing.md`). Not the `-flash.bin`, which wipes the settings.
3. Hotspot off. Tap RESET. Wait 60 s, then hotspot on.

**Expected:** `Saved network <ssid>, proven: yes` (a missing key counts as proven), amber and retrying, never red; green when the hotspot returns, with no `wifiProven stored`. With the hotspot off every failure is `reason 201`, which never counts as a refusal, so the `proven: yes` line is what shows the key was read as missing.

### 13. A colon in the password
1. Change the hotspot's password to one containing `:` (for example `r2:d2:astro`).
2. Settings → pick the hotspot → that password → Connect. Green.
3. Tap RESET.
4. Afterwards, set the hotspot's usual password back, and Connect again.

**Expected:** green after the press, with `pwd_len` the full length (11 for the example), and `wifiProven stored`. Green again after the reboot (`proven: yes`). Before T-010 the password was cut at the first `:` and never joined.

While step 1 changes the hotspot's password, the Screen still holds the old, proven one: refusals then (`15` and the like) keep it amber and retrying, never red. Only an unproven password stops.

### 14. Server off, or a wrong server IP
1. Green, router mode. Set Server IP to an address on the Screen's subnet that nothing answers (check with `ping` from the laptop). Leave the field. Press a script button.
2. Press Sync in Settings, then Panic Stop.
3. Set Server IP back to the laptop's, and stop the Server there (on Jeff's bench, stop socat), so the host answers but nothing listens. Press a script button.

**Expected:**
- Step 1: after the connect timeout (about 5 s), `Can't reach the Server at <ip>` with the IP set. The log has `HTTP request failed: ESP_ERR_HTTP_CONNECT`.
- Step 2: `Sync failed: can't reach the Server at <ip>` (about 10 s), then `Panic Stop NOT sent: can't reach the Server at <ip>`.
- Step 3: the same script text with the laptop's IP, within about 2 s: the connection is refused at once (a panic-state check may be in flight first).

Restart the Server.

### 15. Server doesn't answer
1. On the laptop, stop socat (it holds port 80), then listen on port 80 without answering: `sudo nc -lk 80`. If that `nc` lacks `-k`: `sudo python3 -c "import socket,time; s=socket.socket(); s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1); s.bind(('', 80)); s.listen(16); time.sleep(1e9)"`.
2. Router mode, Server IP the laptop's. Press a script button, then Panic Stop.

**Expected:**
- About 5 s after the press, `The Server at <ip> didn't answer`. The log has `HTTP request failed: ESP_ERR_HTTP_EAGAIN` (the blocking client's read timeout).
- Panic Stop: `Panic Stop may not have arrived: the Server at <ip> didn't answer`.
- The panic-state polls fail quietly meanwhile (`Panic state check failed`, never a modal).

Stop the listener and restart socat.

### 16. Wrong API key
1. Green, reaching the Server, with buttons from a sync. In Settings, change one character of the API key and leave the field.
2. Press a script button.
3. Press Sync in Settings.
4. Tap RESET.

**Expected:**
- Step 2: `The Server refused the API key (401). Check it on the Server's Utility page`.
- Step 3: `Sync failed: the Server refused the API key (401). Check it on the Server's Utility page`. The log has `Sync request ended: ESP_OK, status 401`, and no `Received UI message: 10`. The buttons keep their names.
- Step 4: after the reboot, the buttons still have their names: `scripts.json` wasn't overwritten. (Before T-011 the 401's body, "Unauthorized", was saved and every button read "None".)

Restore the key, and Sync once to confirm it works again (`Sync Complete`).

### 17. One modal per failed request
1. Repeat one press from each of cases 14, 15 and 16, counting `Received UI message: 8` lines in the log after each.

**Expected:** exactly one per press, and the modal's text doesn't change while it's up. (Before T-011, a failed script or sync could post two: one from the HTTP event handler, one after the request.)

### 18. Dropped while queued
1. Green, router mode, Server IP an address nothing answers (case 14, step 1), so each script takes about 5 s to fail.
2. Press five script buttons in quick succession, then turn the hotspot off at once.
3. After the presses are all answered, turn the hotspot on and wait for green.

**Expected:**
- The script in flight when the drop is noticed (amber, about 6 s after the hotspot goes off) fails with `Script NOT sent: WiFi dropped`, or with `Can't reach the Server at <ip>` if it failed before the Screen noticed. That's the known limit: ESP-IDF reports a vanished access point only at its beacon timeout.
- Once amber, each press still queued shows `WiFi is reconnecting. Try again in a moment` at once, and logs `Script command <id> not sent: WiFi isn't connected` (`AstrOs Screen`).
- After the rejoin, no `Sending script command`: nothing fires late.

Restore the Server IP.

### 19. A sync cut off mid-body
ESP-IDF returns success when a body stops short of its `Content-Length` (a timeout, or a close mid-body), so the Screen checks the length itself (T-011 review).
1. On the laptop, stop socat, then run a server that sends a 200 with `Content-Length: 1000` and only the start of a body, then goes quiet:
   ```bash
   cat > /tmp/cutoff.py <<'PY'
   import socket, threading, time
   def serve(c):
       c.recv(4096)
       c.sendall(b'HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nContent-Length: 1000\r\n\r\n{"pages":[[')
       time.sleep(30)
       c.close()
   s = socket.socket()
   s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
   s.bind(('', 80))
   s.listen(8)
   while True:
       c, _ = s.accept()
       threading.Thread(target=serve, args=(c,), daemon=True).start()
   PY
   sudo python3 /tmp/cutoff.py
   ```
2. Green, with buttons from a real sync. Router mode, Server IP the laptop's. Press Sync in Settings.
3. Tap RESET.

**Expected:**
- About 10 s after the press (the sync's timeout), `Sync failed: the Server at <ip> didn't answer`. The log has `Sync body cut off before its Content-Length (1000)` and `Sync request ended: ESP_OK, status 200`, and no `Received UI message: 10`.
- The buttons keep their names, and still do after the reboot. (Without the check: `Sync Complete`, and every button reads "None".)
- The panic-state polls fail quietly meanwhile (`Panic state check failed: unreadable response`).

Stop the server, restart socat, and Sync once (`Sync Complete`).

### 20. A sync over 2 KB
`v1.0.0` kept 2,048 bytes of a sync, about four pages. A longer one was saved cut off, every button read "None", and the modal still said `Sync Complete` (T-015).
1. On the Server's Remote Control page, have at least five pages, with a named button on the last one.
2. Green. Press Sync in Settings.
3. On the main screen, go through every page, then press a button on the last one.
4. Tap RESET.

**Expected:**
- Step 2: `Sync Complete`. The log has `Sync request ended: ESP_OK, status 200, N bytes` with N over 2048, `Successfully saved /sdcard/scripts.json (N bytes)` with the same N, and `Setting button names: Page P` with the Server's page count. No `No scripts found`, and no `Stack HWM` warning.
- Step 3: every page shows the Server's names, and the button runs its script.
- Step 4: `Scripts file found: N bytes`, and the buttons still have their names.

### 21. A reply the Screen can't use
1. On the laptop, stop socat, then run a server whose every answer is a complete 200 that isn't a usable sync:
   ```bash
   cat > /tmp/badsync.py <<'PY'
   import sys
   from http.server import BaseHTTPRequestHandler, HTTPServer
   BODY = {'unreadable': b'{"pages":[[{"name":"No command"}]]}',
           'large': b'{"pages":[]}'.ljust(40000)}[sys.argv[1]]
   class Handler(BaseHTTPRequestHandler):
       def do_GET(self):
           self.send_response(200)
           self.send_header('Content-Length', str(len(BODY)))
           self.end_headers()
           self.wfile.write(BODY)
   HTTPServer(('', 80), Handler).serve_forever()
   PY
   sudo python3 /tmp/badsync.py unreadable
   ```
2. Green, with buttons from a real sync. Router mode, Server IP the laptop's. Press Sync in Settings.
3. Restart the server with `large` instead of `unreadable`, and press Sync again.
4. Tap RESET.

**Expected:**
- Step 2: `Sync failed: couldn't read the Server's reply`. The log has `Sync body isn't the script JSON`.
- Step 3: `Sync failed: too many button pages for the Screen`. The log has `Sync body over the limit (32768 bytes)`.
- Neither logs `Received UI message: 10`. The buttons keep their names, and still do after the reboot.
- The panic-state polls fail quietly meanwhile (`Panic state check failed: unreadable response`).

Stop the server, restart socat, and Sync once (`Sync Complete`).

## Edge cases / negative tests

- **Connect with no network picked:** an empty dropdown and Connect logs `Connect with no network selected: ignored`, saves nothing, and changes nothing on screen (T-010). Before, the empty SSID was saved and, since T-009, retried in amber forever.
- **`wifiProven not stored`** (an error): the key's write failed after a first join. The Screen stays green, but the next boot treats the password as unproven: two refusals then (a weak signal can look like one) stop it at red instead of retrying.

- **A late scan done:** a scan whose done never comes is stopped after 15 s (`No scan done after 15000 ms: scan stopped`), and the spinner stops. A scan done that comes after that logs `Scan done after its guard: results dropped`. Neither should appear on a healthy bench; record it if it does.
- **Got IP outside an attempt:** `Got IP outside an attempt: ignored` (a warning) should never appear. ESP-IDF joins only when the controller asks: it never rejoins by itself, and `esp_wifi_connect()` while joined returns `ESP_OK` and does nothing (T-009's bench probe). If it does appear, an item was lost from the controller's queue. The Screen stays amber while joined until the next attempt's 30 s limit drops the link and it rejoins: up to about a minute. Record it with the lines before it.
- **A timer that fires after a join, a scan or a stop:** each join, and each attempt a wrong password ends (case 10), leaves its attempt's 30 s limit running, and a scan while connected leaves its 15 s guard running. A `Timer N fired` with nothing after it, 30 s after `Joining` or 15 s after `Scanning`, is one of those, ignored as stale. Expected, not a fault.
- **A request that fails some other way** (not a connect failure or a missing reply) shows its old text (`Failed to send script command`, `Failed to send sync request`, `Failed to send panic stop command` or `Failed to send clear panic command`), and the log names the error: `HTTP request failed: <name>`. Record the name if it appears.
- **A failed sync with a body** (a 500's error page, a 401's "Unauthorized") never reaches `scripts.json`: only a complete, readable 2xx body is saved (cases 16, 19 and 21).
- **Timer or queue failures:** `Timer start failed`, `Timer stop failed` or `Controller queue full` should never appear. If one does, the controller may stall until the next press; record the lines around it.
