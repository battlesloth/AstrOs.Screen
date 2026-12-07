# QA Test Plans

This directory holds manual, hands-on-hardware QA test plans for features in AstrOs.Screen. QA plans are the primary verification for anything that runs on the Screen itself: LVGL rendering and touch, WiFi, the HTTP calls to AstrOs.Server, NVS and SD-card persistence.

## Relationship to automated checks

QA plans **complement**, not replace, automated checks. Anything that can be tested off-device (host-side unit tests: the native unit tests of `lib_native/`, and the build scripts' tests under `scripts/`) gets those tests first; they run in CI on every PR. QA plans then cover the end-to-end behavior on the Screen that host tests cannot reach:

- Touch input and screen navigation (main screen pages, settings, modals, keyboard)
- WiFi scan, connect, reconnect after the access point drops
- Direct-to-server (server as access point, gateway IP) vs. router mode (configured server IP)
- Config sync from the AstrOs.Server Remote Control page, and the button names it produces
- Script trigger and panic stop reaching the server
- Settings (SSID, password, API key, server IP, router mode) surviving a reboot (NVS)
- `scripts.json` on the SD card surviving a reboot, and behavior with no SD card

## Filename convention

Use descriptive kebab-case filenames, with no timestamp prefix, since QA plans track a feature rather than a point in time:

```
server-connection.md
config-sync.md
settings-persistence.md
local-build.md
```

Commit the QA plan alongside the feature work it covers.

## Plan structure

Each QA plan should contain:

### Preconditions
Required state and setup before testing: firmware version (the `App version:` boot line), AstrOs.Server version and how it's reached (access point or router), SD card present or not, what's configured on the Server's Remote Control page.

### Test cases
Numbered, step-by-step user actions. Each step should be specific enough that a different person could execute it without asking questions. Group related steps under subheadings when a plan covers multiple scenarios.

### Expected results
What should happen after each step or group of steps. Where relevant, quote the exact on-screen text or the serial monitor line.

### Edge cases / negative tests
Invalid inputs, error states, boundary conditions, and recovery: wrong API key, server unreachable, WiFi dropping mid-sync, an empty Remote Control config, more pages than fit. These are often the most valuable part of the plan: they exercise the paths nobody hits on a good day.
