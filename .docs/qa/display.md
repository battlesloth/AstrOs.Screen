# QA: Display speed and image

Covers how fast the Screen redraws, and that the image holds still (T-014). Run it after any change to the display driver (`components/WZ8048C050/`), to the LCD, LVGL or compiler settings in `sdkconfig`, to LVGL's version, or to a screen change in SquareLine.

What T-014 measured on the bench: a full-screen redraw takes about 70 ms, and a button's highlight about 2 ms. Some tearing is accepted (Jeff, 2026-12-09): during a change, one frame can show a line where the old and new images meet.

## Preconditions

- The Screen runs a build with T-014 (the boot log's `App version:` line).
- Sync has run, so the buttons have names and there's more than one page.
- WiFi is set up in Settings. Case 6 needs a network to scan and a Server to sync from.

## Test cases

### 1. Screen changes are instant
1. On the main screen, press the Settings button.
2. On Settings, press the back button.

**Expected:** each change happens at once, with no slide.

### 2. The image holds still
1. Switch between the main screen and Settings ten times, quickly.
2. Page forward and back through the buttons.

**Expected:**
- The image never shifts sideways or jumps back.
- Nothing is left garbled or frozen.
- Touch keeps working.

### 3. Presses respond at once
1. Press the page buttons, then a script button.
2. In Settings, tap the password field and type a few keys on the keyboard.

**Expected:** each button and key highlights as soon as it's touched.

### 4. Pop-ups
1. Press a script button. Every request ends in a modal, whether it worked or not.
2. Close the modal.

**Expected:** the screen dims behind the modal, which can take a beat (about 170 ms: the dimmed backdrop blends the whole screen, and Jeff is fine with it). Closing the modal brings back the screen as it was.

### 5. Boot
1. Tap RESET.

**Expected:** the loading screen fades to the main screen in about half a second, without shifting.

## Edge cases / negative tests

### 6. Changes while WiFi is busy
1. In Settings, start a WiFi scan, and switch to the main screen and back while it runs.
2. Press Sync, and switch screens while it runs.

**Expected:** the image holds still, as in case 2; the scan lists networks, and the sync finishes with its modal.
