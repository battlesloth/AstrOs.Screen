# AstrOs.Screen: Panic Stop and Clear Panic, caught up with AstrOs.Server (design)

Status: approved by Jeff · 2026-12-05 · amended 2026-12-06 to match the Server's source (Jeff's ruling): the route's cutoff is commit `b59cac87`, not v0.2.0, and the 503 causes

## Intent and why

On the 2026-12-05 bench, the Screen's Panic Stop got a 404. AstrOs.Server `b59cac87` (2026-04-08; no release tag contains it, since the Server's tags `v0.1.0`–`v.0.3.0` are from 2023) moved panic stop to its own route, `POST /panicStop`, and dropped the `id=panic` case from `GET /remotecontrol`. That route now treats any id starting with `p` as a playlist. **Jeff's ruling: the Server is correct; the Screen is out of date.**

Panic Stop is the Screen's safety control, and it has been broken against every Server since `b59cac87`. Fixing the route isn't enough on its own:
- The Server **latches** panic. While `inPanicStop` is set, it silently drops every new script or playlist, still answering 200, until `POST /panicClear`.
- The web mobile remote handles this by turning its Panic button into Clear Panic. A Screen that can only panic would leave its own buttons dead until someone cleared panic from the web UI.

## Goals

1. Panic Stop works from the Screen against a current Server.
2. The Screen can clear panic, like the web remote, and shows when the Server is panicked, whoever panicked it.
3. A Panic press never waits behind other Screen requests.

## Non-goals

- A WebSocket client on the Screen. It polls instead.
- A hold gesture. The web remote uses a 600 ms hold; project B may revisit this.
- Falling back to the pre-`b59cac87` request.
- Writing down the whole Screen↔Server contract (`PLAN.md` Backlog, likely project A).

## Anti-goals

- Weakening the Server's JWT protection on any other route.
- A Panic press that can sit in a queue behind a sync or a state check.

## Constraints

- AstrOs.Server's API is the reference (Jeff, 2026-12-05).
- No change to the NVS layout, the partition table or SquareLine's generated UI. The Panic button's label and color change from `main.cpp`, holding `xGuiSemaphore`.
- Screens in the field have no OTA (project D). They get this over USB.

## Approaches considered

**Authenticating the Screen to the panic routes** (both routes accept only the web UI's JWT today; the Screen holds only the API key, sent as `x-token`):
1. **The Server's `/panicStop` and `/panicClear` also accept `x-token`.** Chosen by Jeff: a small Server change, and no new settings on the Screen.
2. The Screen logs in for a JWT. Rejected: it needs a stored username and password, new NVS keys (a pinned contract) and token-expiry handling.
3. Restore `id=panic` in `/remotecontrol`. Rejected by the ruling: the Server is correct.

**Clearing panic:**
- (a) **On the Screen, like the web remote.** Chosen by Jeff.
- (b) Only from the web UI.
- (c) Decide later.

## The design

### AstrOs.Server task (that repo's T-031)

- `POST /api/panicStop` and `POST /api/panicClear` accept either a valid JWT (`Authorization: Bearer …`) or the API key in `x-token`. Every other route keeps its current auth.
- Unchanged:
  - Requests have no body. Success is `200 {"message":"success"}`.
  - `/panicStop`'s serial guard still returns 503 (`Serial services unavailable`) when serial setup was skipped at startup, and 500 on an internal error. A serial device that fails after startup doesn't trip it: panic still answers 200.
  - Both routes stay allowed in read-only mode and blocked while a firmware flash runs.
  - A request carrying neither credential is still refused with 401.
- `GET /api/panicState` is unchanged: unauthenticated, `{"inPanicStop": <bool>}`.

The two Screen tasks were split while planning (2026-12-05) so that each can be checked on the bench by itself: a Clear request with no button to press couldn't be. T-005 makes Panic Stop work again; T-006 adds the clear and state requests along with the UI that uses them.

### Screen T-005: Panic Stop works again

- **Panic stop:** `POST /api/panicStop`, with `x-token`.
- **Queueing:** panic stop (and, in T-006, panic clear) goes to the front of `wifiQueue` (`xQueueSendToFront`), so they're sent next, ahead of anything already queued.
- **Fix the freed `host` pointer in every request.** `getDestination()` returns a `std::string` by value, so the `.c_str()` stored in `esp_http_client_config_t.host` dangles before `esp_http_client_init` reads it. New requests must not copy this. It may bear on project A, the intermittent connection.
- **Errors** show in the existing modal with the HTTP status:
  - 401: wrong API key, or a Server without T-031;
  - 404: a Server from before `b59cac87` (2026-04-08);
  - 423: a firmware flash is running;
  - 500: an internal error on the Server;
  - 503: the Server's database is incompatible, which blocks even panic; or (`/panicStop` only) the Server skipped serial setup at startup. A serial device that fails after startup gives no error: panic answers 200.

### Screen T-006: Clear Panic

- **Panic clear:** `POST /api/panicClear`, with `x-token`, to the front of `wifiQueue`.
- **Panic state:** `GET /api/panicState`. Its `inPanicStop` goes to `uiQueue`. A failed check is logged, never shown.
- While the Server is panicked, the Panic button reads "Clear Panic" and changes color, and pressing it sends panic clear.
- **When the Screen checks the panic state:** every 5 s while WiFi is connected (2 s timeout, at most one check queued), plus right after each Panic or Clear response.
- **Taps, not holds:** both buttons work on a tap. Panic should be instant, and clearing starts nothing by itself.
- A script press while the Screen knows the Server is panicked shows "Panic stop is active, clear it first" instead of sending.

### Compatibility

- **New Screen, Server without T-031:** Panic gets a 401, shown in the modal. The Screen's release notes name the minimum Server version. There's no fallback to the old request.
- **Screens not updated:** stay broken against any Server from `b59cac87` on until reflashed over USB.

## Left to the builder

- **Server:** how the either-credential check is composed (middleware or a wrapper), as long as JWT-only routes are untouched and neither credential still gets 401.
- **Screen:**
  - message-type names;
  - where the poll timer lives (a FreeRTOS timer posting to `wifiQueue` is the expected shape);
  - the Clear Panic color, if not the web remote's blue;
  - modal wording beyond the quoted string.

## Order

AstrOs.Server T-031 → Screen T-005 → Screen T-006. T-005's bench needs a Server running T-031.
