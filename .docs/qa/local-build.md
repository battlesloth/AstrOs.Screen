# QA: Local containerized build (`./idf.sh`)

Covers building, flashing and monitoring the Screen through `./idf.sh` (T-001), and the firmware version it embeds (T-002). Run it after any change to `idf.sh`, `dependencies.lock`, `main/idf_component.yml`, the root `CMakeLists.txt`, `VERSION`, `scripts/version_gen.py`, or the pinned image.

## Preconditions

- Linux host with podman (rootless), user in `dialout` (`id -nG` lists it).
- Network access for the first build (image pull, about 4.6 GB unpacked; components into `managed_components/`).
- The repo checked out with a clean tree (`git status --porcelain` prints nothing).
- For cases 3–4: the Screen (Elecrow WZ8048C050) on USB. Note its port: `ls -l /dev/serial/by-id/`. The Screen is the CH340, `usb-1a86_USB_Serial-…`; with other boards attached it may not be `/dev/ttyUSB0`.
- For case 4: AstrOs.Server reachable over WiFi, with a Remote Control config and the API key at hand.

## Test cases

### 1. Clean build
1. `./idf.sh fullclean && ./idf.sh build`
2. `ls build/main.bin build/main.elf build/flash_args`
3. `git status --porcelain`

**Expected:**
- (1) ends with `Project build complete`, and the size line reads `main.bin binary size 0x… bytes. Smallest app partition is 0x200000 bytes.` (about 1.7 MB as of 2026-12-05).
- (2) all three files exist and are owned by your user.
- (3) prints nothing. In particular `sdkconfig` and `dependencies.lock` are not modified.

### 2. Repeat configure leaves `sdkconfig` alone
1. Run `./idf.sh reconfigure` four times.
2. `git status --porcelain sdkconfig`

**Expected:** prints nothing after every run. (Before `PYTHONHASHSEED=0` was added, the ESP LCD TOUCH and LVGL menus swapped places on about half the runs.)

### 3. Flash and monitor
1. Put the Screen in download mode: hold BOOT, tap RESET, release BOOT. It can't be reset over USB.
2. `./idf.sh -p <port> flash monitor`
3. When the monitor attaches, tap RESET to boot the new firmware.

**Expected:**
- `esptool` writes the bootloader, partition table and app, then the monitor attaches. Its last line, "Hard resetting via RTS pin", does nothing on this board.
- The boot log shows `ESP-IDF v5.2.2`, with no `ESP_ERROR_CHECK failed` and no reboot loop. (GT911 1.2.2 built cleanly and boot-looped here; see T-001's Bench.)
- The Screen shows the loading screen, then the main screen with nine buttons.
- Ctrl-] exits the monitor, and the container exits (`podman ps` lists nothing).

### 4. The flashed firmware works end to end
1. In Settings: scan, pick the SSID, enter the password and connect.
2. Enter the server IP (router mode) or leave it blank (Server as access point), enter the API key, and Sync.
3. Close Settings, page through the buttons, press one, then press Panic Stop.

**Expected:**
- The WiFi indicator turns green.
- Sync replaces the button names with the Server's Remote Control config.
- The button runs its script on the droid, and Panic Stop stops it.
- Panic Stop shows `Panic stop sent` against an AstrOs.Server with T-031. Without T-031 it shows a 401 message, and builds before T-005 got a 404. Details: `panic-stop.md`.

### 5. Build from a subdirectory
1. `cd main && ../idf.sh build`

**Expected:** builds the whole project (same output as case 1). No "CMakeLists.txt not found" error.

### 6. Build in a git worktree
1. `git worktree add --detach .worktrees/qa-check`
2. `.worktrees/qa-check/idf.sh build`
3. `.worktrees/qa-check/idf.sh exec git rev-parse HEAD` and `git -C .worktrees/qa-check rev-parse HEAD`
4. `git worktree remove --force .worktrees/qa-check`

**Expected:** (2) succeeds; (3) prints the same SHA twice, with no ESP-IDF banner in the first.

### 7. Firmware version
1. `./idf.sh build`, then `python3 scripts/version_gen.py` and `git rev-list --count HEAD`.
2. Flash and monitor (case 3).
3. Make a commit (any branch), `./idf.sh build`, and flash again.

**Expected:**
- (1) the script prints `<VERSION>-dev.<count>`, and the build log has `-- App "main" version: ` with the same string.
- (2) the boot log shows `App version:      1.0.0-dev.N` with that N.
- (3) the number goes up by one, without `./idf.sh reconfigure`.

## Edge cases / negative tests

### 8. Screen unplugged
1. With nothing on USB: `ESPPORT=/dev/ttyNOPE ./idf.sh flash`; `echo $?`

**Expected:** immediately prints `idf.sh: serial port /dev/ttyNOPE not found; plug in the Screen or set ESPPORT (e.g. ESPPORT=/dev/ttyACM0)`, and the exit status is `2`. No container starts (no image activity, no delay).

### 9. Wrong port given explicitly
1. `./idf.sh -p /dev/ttyNOPE monitor`

**Expected:** the same message naming `/dev/ttyNOPE`, exit status `2`.

### 10. Non-flashing commands never ask for the board
1. With nothing on USB: `./idf.sh exec ls build/main.bin` and `./idf.sh build`.

**Expected:** both run normally. Only commands ending in `flash`, `monitor`, or an explicit `-p` need the port.

### 11. No arguments
1. `./idf.sh`; `echo $?`

**Expected:** usage text on stderr, exit status `2`.

### 12. Scripted capture
1. `v=$(./idf.sh exec git describe --always); echo "[$v]"`

**Expected:** prints just the short SHA in brackets. The ESP-IDF environment banner goes to stderr, not into the capture.

### 13. A local tag needs a reconfigure
1. `git tag v1.0.0-RC.99`, then `./idf.sh build`.
2. `./idf.sh reconfigure build`.
3. `git tag -d v1.0.0-RC.99` and `./idf.sh reconfigure`.

**Expected:** (1) still builds the `-dev.N` version (a tag alone doesn't re-run configure); (2) builds `1.0.0-RC.99`; (3) back to `-dev.N`. Never push a test tag.

### 14. git unusable
1. `./idf.sh exec env GIT_DIR=/nonexistent idf.py reconfigure`, then `./idf.sh reconfigure`.

**Expected:** (1) prints a CMake warning `version_gen: git unavailable; building as 1.0.0-dev.0` and still configures; the second command restores the real version.

### 15. Boot without an SD card
The SD card can work loose in the case. Before the fix (`5669480`), a card that failed to init made the Screen reboot forever: `sdmmc_card_init failed (0x107)`, then `assert failed: uxQueueMessagesWaiting`, with no Panic button reachable.
1. With the Screen off or held in RESET, take the SD card out. Boot it.
2. Put the card back and tap RESET.

**Expected:**
- (1) one boot, no `assert failed` and no reboot. The log has `sdmmc_card_init failed`, then `SD card not mounted; continuing without it`.
- The main screen comes up with the default buttons and an `SD Card error` modal. WiFi connects, and Panic Stop works.
- Sync gets `Failed to save scripts`, since there's nowhere to save.
- (2) the card mounts (`SD Card mounted successfully`), and the synced buttons are back.

### 16. A malformed `VERSION` fails the build
1. `printf '1.0\n' > VERSION && ./idf.sh reconfigure`
2. `printf '\xef\xbb\xbf1.0.0\r\n' > VERSION && ./idf.sh reconfigure`, then `python3 -c "import json; print(json.load(open('build/project_description.json'))['project_version'])"`.
3. `git checkout VERSION && ./idf.sh reconfigure`

**Expected:**
- (1) configure fails with `version_gen failed (exit 2)`, naming the file and `'1.0'` (T-013). An `-RC.N` suffix fails the same way. A pull request with such a bump fails its `build` check.
- (2) a byte-order mark and CRLF are ignored: `1.0.0-dev.N`.
- (3) back to the real version.
