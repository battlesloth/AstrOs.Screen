# lib_native: PURE libraries

Everything under `lib_native/` is **PURE**: standard C++ only, so the same sources build in two places.

- **The firmware:** each `lib_native/<Lib>/` is an ESP-IDF component. The root `CMakeLists.txt` adds this directory to `EXTRA_COMPONENT_DIRS`, and `main` requires every component.
- **The native unit tests:** `test/CMakeLists.txt` compiles the same sources for the host with googletest. `scripts/native-tests.sh` builds and runs them, locally and in CI's `Native unit tests` job.

The layout follows AstrOs.ESP's `lib_native/`, so tests read the same way in both repos.

## The purity rule

No file here includes a header matching:

```
^[[:space:]]*#[[:space:]]*include[[:space:]]*[<"](freertos/|esp_|driver/|nvs_|sdmmc_|lvgl|cJSON|sdkconfig|soc/|hal/|lwip/|mbedtls/)
```

That's AstrOs.ESP's list, plus the headers the host build doesn't have: LVGL, cJSON, `sdkconfig.h`, and ESP-IDF's `soc/`, `hal/`, `lwip/` and `mbedtls/`. `scripts/check-native-purity.sh` enforces it, in CI and locally, and treats a grep error (an unreadable file) as a failure, not a pass.

The native build compiles like the firmware: `gnu++2b`, no exceptions, no RTTI, unsigned `char` (`test/test_native/native_build_tests.cpp` pins them). It can't match the target's 4-byte `long`, `size_t` and pointers, so use fixed-width types (`uint32_t` …) where width matters.

Pure code still uses the standard library freely (`<atomic>`, `<string>`, `<cstdint>` …). Logging, locks, queues and timers stay with the caller in `main/`. Return a value that says what happened and let the caller log it.

## Adding a PURE lib

1. **Create `lib_native/<Lib>/`:**
   - `include/` for the headers;
   - `src/` for any `.cpp` (the native build compiles every `lib_native/*/src/*.cpp`);
   - a `CMakeLists.txt` calling `idf_component_register(SRCS … INCLUDE_DIRS include)`, with no `SRCS` for a header-only lib, plus `REQUIRES <OtherLib>` when it includes another lib's header.
2. **Write its tests first** in `test/test_native/<lib>_tests.cpp`. The native build picks them up automatically.
3. **Run** `scripts/native-tests.sh` and `scripts/check-native-purity.sh`, then `./idf.sh build`.

## Libraries

| Lib | What it holds |
|---|---|
| `AstrOsPanicSlot` | `PanicSlot`, the Panic button's pending action: the last tap wins, at most one wake-up queued (CLAUDE.md § The Panic button). Header-only. |
| `AstrOsWifiReconnect` | `WifiReconnect`, the WiFi reconnect rules: events in, actions out (retry waits, the attempt limit, scans, the password rule). The WiFi controller task wires it up from T-009. Its README states how the caller carries out each action. |
| `AstrOsWifiCredentials` | `packCredentials` / `unpackCredentials`: the `CONNECT` message's payload (SSID, NUL, password, NUL), so a `:` in either survives. Unpacking cuts the SSID to 32 bytes and the password to 64. From T-010. |
| `AstrOsRequestMessages` | `refusedMessage`, `resultMessage`, `syncOutcome`, `shouldSaveSync` and `panicFailureMessage`: the modal for each HTTP request, from what happened (refused for WiFi, a status, couldn't connect, no reply, an unusable sync body), and whether a sync's body is saved. Its README states how the caller uses them. From T-011. |
| `AstrOsResponseBody` | `ResponseBody`: an HTTP response body collected piece by piece up to a limit. Past the limit it keeps nothing, so a cut-off body can't pass for a whole one. Header-only. From T-015. |
