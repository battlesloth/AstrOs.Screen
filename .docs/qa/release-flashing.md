# QA: Release artifacts and flashing

Covers the RC and release workflows (`rc-build.yml`, `release-build.yml`), `scripts/package.sh`, and flashing the published files (T-004). Run it at each new RC or release, and after any change to the workflows, `package.sh`, `next_tag.py` or the partition table.

## Preconditions

- The Screen on USB; note its port (`ls -l /dev/serial/by-id/` lists it as `usb-1a86_USB_Serial-…`). You are in `dialout`.
- **Download mode:** the Screen can't be reset over USB. Before each esptool command, hold BOOT, tap RESET, release BOOT; tap RESET afterwards to boot. After a `read_flash`, esptool's stub is still running, so a following command can skip the reset with `--before no_reset`.
- **The files inside the repo:** `./idf.sh exec` only sees the repo directory. Download a release's files into `artifacts/` (gitignored), or package locally (case 1).
- For cases 4–5: the Screen configured (WiFi, API key, server IP or access-point mode) and synced, so you can tell whether settings survive.

## Test cases

### 1. Local packaging
1. `./idf.sh build`
2. `./idf.sh exec scripts/package.sh "$(python3 scripts/version_gen.py)" wz8048c050`
3. `./idf.sh exec esptool.py --chip esp32s3 image_info --version 2 artifacts/astros-screen-<v>-wz8048c050-app.bin`

**Expected:** (2) lists `astros-screen-<v>-wz8048c050-flash.bin`, `-app.bin` and `.elf`. (3) shows `App version: <v>`, the same `<v>` as the filenames.

### 2. A published RC
1. After a `develop` → `main` merge, open the repo's Actions tab, then Releases.

**Expected:**
- `RC Build` runs compute-tag → build → release, all green.
- A pre-release `v<VERSION>-RC.<N>` exists with exactly the three files, named with `<VERSION>-RC.<N>`.
- The notes read `Release candidate <VERSION>-RC.<N>.`

### 3. Flash the merged image (fresh install; resets settings)
1. Download the RC's `-flash.bin` into `artifacts/`.
2. `./idf.sh exec esptool.py --chip esp32s3 -p <port> write_flash 0x0 artifacts/astros-screen-<v>-wz8048c050-flash.bin`
3. `./idf.sh -p <port> monitor`

**Expected:**
- The boot log shows `App version:      <v>`, matching the filename, and `ESP-IDF v5.2.2`.
- The Screen reaches the main screen.
- Settings are empty (WiFi, API key, server IP): the merged image overwrites NVS.
- The button names still come from the SD card's `scripts.json`.

**To keep the settings** (benching a build, not checking a fresh install):
- Before step 2: `./idf.sh exec esptool.py --chip esp32s3 -p <port> read_flash 0x9000 0x7000 build/settings-backup.bin`. Check that esptool reported the Screen's MAC. `0x9000`–`0xFFFF` is NVS plus phy_init (`astros_partitions.csv`), exactly what the merged image overwrites besides the bootloader, partition table and app.
- After checking the blank boot: `./idf.sh exec esptool.py --chip esp32s3 -p <port> write_flash 0x9000 build/settings-backup.bin`, then boot.

**Expected:** the boot log shows `Service Config Loaded`, and WiFi connects. The backup holds the WiFi password and API key in clear: delete it once the settings are back.

### 4. Update with the app-only binary (keeps settings)
1. Configure WiFi, the API key and the server, and sync.
2. `./idf.sh exec esptool.py --chip esp32s3 -p <port> write_flash 0x10000 artifacts/astros-screen-<v>-wz8048c050-app.bin`
3. `./idf.sh -p <port> monitor`

**Expected:**
- The boot log shows the new `App version:`.
- The settings are all still there, the Screen reconnects to WiFi, and a button press runs its script.

### 5. A release
1. When cutting one: push `release/rel_X.Y` from an RC-tagged `main` commit.
2. Flash its `-flash.bin` or `-app.bin` as above.

**Expected:**
- `Release Build` publishes `vX.Y.0` as a full release (not pre-release) with the three files, notes `Stable release X.Y.0.`
- The boot log shows `App version:      X.Y.0`, not the RC, even though that commit carries both tags.
- A later push to the branch publishes `vX.Y.1`.

## Edge cases / negative tests

### 6. A file outside the repo
1. `./idf.sh exec esptool.py --chip esp32s3 -p <port> write_flash 0x0 ~/Downloads/<file>`

**Expected:** esptool fails with a file-not-found error (the container can't see `~/Downloads`). Copy the file into `artifacts/` and retry.

### 7. Packaging under the wrong version
1. `./idf.sh exec scripts/package.sh 9.9.9 wz8048c050`

**Expected:** exits non-zero with `package: build/ embeds version <v>, not 9.9.9; …`, and `artifacts/` is unchanged.

### 8. Manual RC run off `main`
1. In Actions, run `RC Build` with "Use workflow from" set to `develop`.

**Expected:** compute-tag fails with `RC builds run from main only`, and no tag is created.

### 9. A build that fails after tagging
1. (Only if it happens.) compute-tag pushed `v…-RC.N`, then build failed. Use **Re-run failed jobs**.

**Expected:** compute-tag is not re-run; build and release run again and publish `RC.N`. ("Re-run all jobs" would instead tag `RC.N+1` and leave `RC.N` orphaned. Don't delete `RC.N` before "Re-run failed jobs": `package.sh` would then refuse a `-dev.N` build.)

### 10. Screen unplugged
1. `ESPPORT=/dev/ttyNOPE ./idf.sh exec esptool.py --chip esp32s3 write_flash 0x0 artifacts/<file>`

**Expected:** `idf.sh: serial port /dev/ttyNOPE not found; …`, exit 2, before any container starts.
