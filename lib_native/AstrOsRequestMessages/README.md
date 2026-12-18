# AstrOsRequestMessages

The modal texts for the Screen's HTTP requests (T-011): a script press, Sync, Panic Stop and Clear Panic. PURE, so `test/test_native/request_messages_tests.cpp` pins every row of the design's table (`.docs/specs/20261206-2129-wifi-reconnect-and-failure-messages-design.md` § T-011). The exact texts are in the task file, `.docs/tasks/completed/T-011-failure-messages.md`.

## How the caller uses it

- **Before sending** (at the press, and again when `wifiTask` dequeues it): `refusedMessage(kind, wifiController.LinkState())`. A non-empty text means WiFi isn't connected. Post it and don't send.
- **After `esp_http_client_perform()`:** sort its `esp_err_t` into a `RequestOutcome` (`classifyHttpError` in `main/httpclient/`), read the status, and post exactly one modal: `resultMessage(kind, outcome, status, wifiController.LinkState(), destination)`. The WiFi state is read *after* the request, so a failure that came with a drop names WiFi rather than the Server.
- **A sync's body** is saved as `scripts.json` only when `shouldSaveSync(outcome, status)`: `Sent` with a 2xx. A 401's "Unauthorized" never replaces the buttons.
- **A sync's outcome** goes through `syncOutcome(outcome, status, body)` first, which judges a 2xx by its body (T-015). In order: over the Screen's limit (`TooLarge`), cut short of its `Content-Length`, which ESP-IDF reports as success (`NoReply`), not the script JSON (`Unreadable`). Anything but a 2xx keeps its own outcome.

## The rules behind the texts

- **2xx is 200–299.** Redirects are disabled, so a 3xx is a failure like a 4xx or 5xx.
- **A status came back:** a 401 names the API key and anything else reads `Server error <N>`. The panic requests keep `panicFailureMessage`'s texts (T-005, T-006).
- **No status, WiFi still connected:** `CouldNotConnect` reads "can't reach the Server at `<ip>`" (the request never left). `NoReply` reads "the Server at `<ip>` didn't answer", and for a panic request "may not have arrived", because the Server may have acted on it before going quiet.
- **No status, WiFi gone:** "WiFi dropped" instead of a Server message. Sync says only "Sync failed: WiFi dropped", since it carries no command that could have arrived.
- **A sync body the Screen can't use:** `TooLarge` reads "Sync failed: too many button pages for the Screen", and `Unreadable` reads "Sync failed: couldn't read the Server's reply", whatever WiFi did afterwards.
- **`OtherError`:** each request's text from before T-011. The caller logs the error's name.
- **Sync** prefixes its failures with `Sync failed: ` and lowercases the first letter of what follows.
