# T-014: Make the screen faster: display settings and instant screen switches

<!-- File: .docs/tasks/T-014-faster-screen.md. Branch: feature/T-014-faster-screen. PR title: "T-014: Make the screen faster: display settings and instant screen switches". -->

## Context

Jeff, 2026-12-09: switching screens was slow and button presses felt sluggish. A temporary timing probe measured each LVGL refresh on the bench. It used LVGL's `monitor_cb` and is not committed. Each run added one change:

| Run | Full-screen redraw (median) | Press highlight | Jeff on the bench |
|---|---|---|---|
| As it was | 234 ms | 17 ms | slow |
| No vsync wait per strip | 148 ms | 7 ms | "a lot better", some tearing |
| + `-O2` | 145 ms | 6 ms | the image shifts right and jumps back during transitions |
| + 20-line draw buffers in internal RAM | 71 ms | 2 ms | "the best so far", but the slide stutters |
| + instant screen switches | 68 ms, one frame per switch | 2 ms | "much snappier" |

What the runs showed:

- **The vsync wait.** `CONFIG_LCD_AVOID_TEAR_EFFECT_WITH_SEM` made every flush (one strip of the screen) wait for the panel's next vsync, about 29 ms at this panel's ~35 Hz. A page change spent 224 of its 243 ms waiting.
- **PSRAM bandwidth.** The panel refills its bounce buffers from a framebuffer in PSRAM. LVGL's draw buffers were in PSRAM too, so drawing competed with the refill. Once the wait was gone, the refill fell behind and the image drifted sideways. `-O2` alone didn't speed up drawing, so drawing is bound by memory, not the CPU. Moving the draw buffers to internal RAM fixed the drift and halved the redraw time.
- **The slide.** The 500 ms screen slide drew both screens for 8+ frames. Those frames took 37 to 102 ms each, getting slower as Settings slid in, so the motion stuttered. An instant switch is one redraw.
- **Internal RAM.** The two 20-line buffers took 64 KB of internal RAM, and its lowest free point during a run was 19,899 bytes. The flush copies each strip into the framebuffer before it returns, so LVGL never draws into the second buffer while a flush runs. One buffer gives back 32 KB.

Jeff accepted some tearing: the panel can show a frame while it's being copied (2026-12-09: "tolerable if fixing it is going to be a giant effort"). Pop-ups take about 170 ms, because the dimmed backdrop blends the whole screen; Jeff: "pop ups feel pretty good as is".

`PLAN.md` § Standalone tasks. Project B (UI speed) stays planned for what this leaves.

## Contract (pinned — do not change)

- The LVGL lock rule: every LVGL call outside `lvglTask` holds `xGuiSemaphore`.
- The Server's HTTP contract, the NVS layout, the partition table and the release artifact names: untouched.
- **`main/ui/` is changed by hand here, at Jeff's request** (2026-12-09: "can you make the change directly instead of through squareline?"). The change goes into both `main/ui/ui.c` and the matching fields of SquareLine's project file, `.squareline/AstrOsScreen.spj`, so a re-export writes the same code.

## Task

1. `sdkconfig`: `CONFIG_LCD_AVOID_TEAR_EFFECT_WITH_SEM` off; compiler optimization set to Performance (`-O2`). Configure normalizes the rest of the file.
2. `components/WZ8048C050/WZ8048C050.c` (single-framebuffer path): one 20-line LVGL draw buffer in internal RAM, instead of two 100-line buffers in PSRAM. A comment says why it stays out of PSRAM.
3. `main/ui/ui.c` and `.squareline/AstrOsScreen.spj`: the main screen's Settings button and the Settings screen's back button switch screens instantly (`LV_SCR_LOAD_ANIM_NONE`, 0 ms) instead of the 500 ms `OVER_BOTTOM` slide.
4. A QA plan for the display: `.docs/qa/display.md`.
5. `CLAUDE.md`:
   - one rule on what keeps the display fast;
   - a note in the SquareLine section on changing generated code by hand.

## Acceptance criteria

- [x] `./idf.sh build` passes.
- [x] Switching between the main screen and Settings has no slide, and the image never shifts or jumps.
- [x] With one draw buffer, internal RAM's lowest free point during a bench run is above 40,000 bytes. The two-buffer run's was 19,899.
- [x] The timing probe is not in the commit.
- [x] `.docs/qa/display.md` exists, and its cases pass on the bench.

## Out of scope

- Two framebuffers with LVGL direct mode, which would end the tearing (project B).
- The dimmed pop-up backdrop and the boot fade from the loading screen. Both are slow, but Jeff is fine with them.
- Pinning `lvglTask` to a core; 64-byte data cache lines; LVGL's refresh and input-read periods.
- Replacing SquareLine (project B).

## Verification

- `./idf.sh build` passes, and `scripts/check-format.sh origin/develop HEAD` passes.
- Bench, with the probe still in: flash, switch screens and press buttons, and read the probe's internal RAM low point from the serial log. That build differs from the commit only by the probe.
- Bench: `.docs/qa/display.md`'s cases on the Screen.

## Implementation checklist

- [x] `sdkconfig`: the vsync wait off, `-O2` (configure normalized the rest).
- [x] `WZ8048C050.c`: one 20-line draw buffer in internal RAM, with the comment.
- [x] `ui.c` and `.spj`: instant screen changes, both directions.
- [x] Bench with the probe: frame times and internal RAM (below).
- [x] Probe removed; `./idf.sh build` passes (the app is 16% under its partition); `check-format.sh origin/develop HEAD` passes (no C/C++ files it covers changed).
- [x] `.docs/qa/display.md`; `CLAUDE.md`'s display rule and SquareLine note.

## Bench

2026-12-09. Build `1.0.0-dev.146`: this branch at the task-file commit, plus the uncommitted change and the probe. Jeff walked `display.md` cases 1 to 6 from a generated walk page: all passed.

| | Two buffers (before) | One buffer |
|---|---|---|
| Internal RAM, lowest free | 19,899 bytes | 51,511 bytes |
| Full-screen redraw, median | 68 ms | 69 ms |
| Press highlight, median | 2 ms | 2 ms |

No crash or reset in either boot. The committed build differs from the benched one only by the probe's logging.

