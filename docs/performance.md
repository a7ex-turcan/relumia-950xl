# Android performance on the 950 XL

Where LineageOS's speed stands, what is in place, what was tried and rejected, and what is left. Status: **21 Dec 2026** (LineageOS build 49, Android kernel #20). The last performance work was on 19 Dec; nothing since has changed the numbers.

Every figure below is *Live*, measured on this phone. The full data, with the exact commands, is in [log.md](log.md) under the date given. Related issues: [#9](https://github.com/a7ex-turcan/relumia-950xl/issues/9) (display and GPU), [#19](https://github.com/a7ex-turcan/relumia-950xl/issues/19) (CPU clocks and thermal), [#37](https://github.com/a7ex-turcan/relumia-950xl/issues/37) (battery undervoltage), [#41](https://github.com/a7ex-turcan/relumia-950xl/issues/41) (bus clocks), [#42](https://github.com/a7ex-turcan/relumia-950xl/issues/42) (video decode).

## Summary

- **Settings and the app drawer run at ~58–59 fps** on the 60 Hz panel. **The notification shade runs at ~47–50 fps** (52–53 in its best runs, with a cool battery) and is the one that visibly lags.
- The shade is held by **SystemUI's own CPU work** (its UI thread, its RenderThread and the garbage collector). Higher CPU clocks, stronger boosts and Mesa's threading switches did not move it.
- **The A57 cap (1536 MHz, for the battery) does not limit the UI.** Lifting it to 1958 MHz gained ~2 fps in the shade, within the noise. The new battery matters for heavy sustained loads (games, benchmarks), not for UI smoothness.
- The biggest real-world gap left is **video**: no hardware decoder, so every video is decoded on the CPU (#42).

## Current numbers

Build 35+ (UI at 1080×1920), on the PC's USB port.

| Scenario | fps | Frame time p50 / p90 | Source |
|---|---|---|---|
| Settings scroll | 58.3–58.9 | 10 / 15 ms | log, 18 Dec 20:31 (the 1080p A/B) |
| App drawer | 57.6–59.1 | p90 18–20 ms | log, 18 Dec 20:31; 19 Dec 01:11 |
| Notification shade | 46.4–49.0 | p90 53 ms | log, 18 Dec 20:31; 19 Dec 01:11 |
| Recents | 59.1 | 14 / 25 ms | log, 18 Dec 10:45 (build 27, at 1440p) |

How the Settings scroll got there, on 17 Dec:

| Step | Settings fps |
|---|---|
| First LineageOS boot (SurfaceFlinger rendering at 30 Hz) | 29 |
| Render rate held at 60 Hz | 47 |
| Every layer on a display plane, no GPU composition | 53.5 |
| CPU capacities in the DT (the scheduler stopped putting RenderThread on the small cores) | 58.4 |

## How it is measured

All tools are in `tools/android/` and run from the PC over adb (no root needed, except `prof.sh`).

- **`fps-bench.sh <label>`**: scripted gestures per scenario, results from `dumpsys gfxinfo` and SurfaceFlinger's timestats, the battery sampled every 0.5 s.
  - Settings: 8 flings down, then 8 up. The app drawer: 6 flings. Also the shade, recents and a cold launch.
  - It scales its gestures to `wm size`.
- **`ab.sh`**: runs two settings in alternating rounds (usually 2–3 rounds each) and prints both sides.
- **`framestats.py`**: splits each frame into its stages: UI thread, GL issue, GPU.
- **`prof.sh <label> <scenario>`**: a simpleperf profile of every CPU during one scenario, as root through the build 35+ hook. `prof-sym.sh` gives it Mesa's symbols.
- **`idle-ab.sh`**: idle battery current and per-core busy share, for power-only changes.

Rules that keep the numbers comparable:

- **Charge to 60–70 % first.** The old battery resets under load when low (#37), and a warm, low battery skews everything.
- **Dismiss the keyguard** (`wm dismiss-keyguard`). Until the first unlock, the lock screen redraws itself every few seconds (#40).
- **Restart the framework per arm** (`setprop debug.cityman.fw_restart 1`) for anything read only at start-up: SurfaceFlinger's durations and the Mesa switches. Then wait well over 50 s: at 50 s the start-up work still drew 700–870 mA and lowered the shade's fps (log, 19 Dec 01:19).
- **Noise:** the shade moves between 47 and 53 fps from round to round. A change worth adopting has to win every round.
- **Heat:** with the battery at 51 °C the shade dropped to 45–47 fps (log, 18 Dec 17:37). Let it cool between long runs.
- Everything runs on the PC's port: the phone is awake, and the firmware allows only 500 mA in. So the battery always discharges during a bench.

## What is in place

| Change | Where | Effect | Log |
|---|---|---|---|
| Render rate held at 60 Hz | `vendor.prop`: `ro.surface_flinger.enable_frame_rate_override=false`, `use_content_detection_for_refresh_rate=false`; also `min_refresh_rate 60.0`, set by hand in `/data` | Settings 29 → 47 fps | 17 Dec 17:34 |
| Every layer on a display plane | `android/patches/external/drm_hwcomposer-upstream/0001`: the status bar's uninitialized colorspace made drm_hwcomposer flatten every frame on the GPU | Settings 47 → 53.5 fps; SurfaceFlinger's GPU time to 0 | 17 Dec 18:52 |
| CPU capacities | `cityman-cpufreq.dtsi`: `capacity-dmips-mhz` 578 (A53) / 1024 (A57) | Settings 53.5 → 58.4 fps | 17 Dec 19:20 |
| Background work on the small cores | `init.cityman.rc` cpusets: background, system-background and restricted on CPUs 0–3 | (with build 13; not measured on its own) | 17 Dec 17:53 |
| GMEM rendering (OCMEM) | kernel patches 0025–0028, 0033 | ~200 mA less than sysmem for the same fps | 17 Dec 22:02 |
| Overscroll stretch drawn as a plain scale | `android/patches/frameworks/base/0001` (from the Lumia 830), `debug.hwui.stretch_as_scale=true` | Same fps for ~300 mA less; the GPU's mean clock ~500 → ~300 MHz | 18 Dec 10:33 |
| Power HAL: touch and app-launch boost | `android/device/microsoft/cityman/power/`, `debug.cityman.boost_uclamp=50` (top-app) | Settings p50 22 → 15 ms, at no measurable cost | 18 Dec 11:55 |
| Energy-aware scheduling | `CONFIG_ENERGY_MODEL`, the DT's `dynamic-power-coefficient` (Juno r0's values, *Pre-arrival*) | Idle work moves to the A53s; ~4 mA less at idle | 18 Dec 12:31 |
| SurfaceFlinger in duration mode, app window 20.5 ms | `vendor.prop`: `debug.sf.use_phase_offsets_as_durations=1`, `debug.sf.late.app.duration=20500000` | Settings late frames 61/26 → 13/14 per run; costs ~4 ms of input-to-screen latency | 18 Dec 14:14 |
| GPU floor 303 MHz at a touch | `debug.cityman.boost_gpu_hz=303000000` | Better p90 in the shade and the drawer, fewer GPU-late frames, no extra current. Without it the GPU starts every pull at 27 MHz. | 18 Dec 16:14 |
| SystemUI boost at a touch | `debug.cityman.boost_fg_uclamp=50` (SystemUI sits in the `foreground` group, even with the shade open) | Shade +2–3 fps, won all 3 rounds; ~70 mA more while a finger is down | 18 Dec 16:22 |
| UI at 1080×1920, scaled up by the display planes | `overlay/CitymanFrameworksOverlay` (`config_maxUiWidth` 1080, density 420) | The GPU's share of a frame −38 %; drawer late frames halved | 18 Dec 20:31 |
| Mesa damage region | `android/patches/external/mesa/0001` (`debug.mesa.fd.damage=0` turns it off) | Works (skips reloading tiles), but no measurable fps or current change; left on | 17 Dec 19:42, 22:02 |
| zram, no swap read-ahead | `persist.sys.zram_enabled=1`, `vm.page-cluster 0` (from the Lumia 830) | Memory pressure, not fps; not measured | 18 Dec |
| A57s capped at 1536 MHz | `vendor.prop`: `debug.cityman.a57_max=1536000` | Keeps the old battery out of undervoltage resets (#37); costs the UI nothing measurable (see below) | 17 Dec 21:52 |

For going back to the full resolution, see the next section.

## Resolution: 1080p (now) or the panel's 1440p

The UI is drawn at 1080×1920 and the display planes scale it up to the 1440×2560 panel. From the A/B of 18 Dec 20:31 (`ab.sh res1080 2`, 2 rounds each):

| | 1440p | 1080p |
|---|---|---|
| Settings fps; p50 / p90 | 59.0, 59.4; 12 / 17, 12 / 18 ms | 58.3, 58.9; 10 / 15, 10 / 15 ms |
| Settings late frames | 3, 6 | 2, 2 |
| Drawer fps; p90; late frames | 59.1, 57.2; 23, 23 ms; 29, 37 | 57.6, 58.6; 20, 18 ms; 16, 14 |
| Shade fps; p90 | 49.9, 48.6; 65, 85 ms | 49.0, 47.6; 53, 53 ms |
| GPU time per frame (median), Settings / drawer | 5.7 / 7.9 ms | 3.6 / 4.9 ms |

What going back to 1440p would cost:

- **No fps.** All three scenarios are within the noise.
- **Some smoothness.** The drawer's late frames double, and the shade's worst frames get longer (p90 65–85 ms against 53).
- **GPU headroom.** The GPU does ~60 % more work per frame. Simple UI does not notice; heavier apps and games would reach the GPU's limit sooner.
- **Memory and bandwidth** (*calculated, not measured*): a screen buffer grows from 8.3 to 14.7 MB, and each window has 3–4. That means tens of MB more, and more traffic on a memory bus that already runs at its top clock (#41).
- **Power and heat: not measured.** The A/B did not record the current.

What it would gain: **native sharpness**, 518 ppi instead of 386 on the 5.7" panel, with no scaling step. Only a look at the phone can tell whether that shows; the desk camera is too far away and at too steep an angle to judge.

How to switch: `config_maxUiWidth` is in a static overlay (`android.overlay.cityman`), read once at boot, and WindowManager applies it on top of any `wm size`. So today 1440p needs a build without the overlay. Making the overlay non-static would let `cmd overlay disable android.overlay.cityman` plus a reboot switch it (planned, not done).

## Tried and not adopted

| Change | Result | Log |
|---|---|---|
| GPU governor up-threshold 80 (instead of 50) | Lower GPU clocks, but slower frames and no current saved | 18 Dec 10:35 |
| GPU capped at 388 MHz | Settings the same fps for ~100 mA less, the drawer within noise; never made a default | 17 Dec 22:02 |
| GPU polling every 20 ms (instead of 50) | No difference | 18 Dec 16:17 |
| Top-app uclamp 50 held all the time (not only at a touch) | Settings faster, the shade slightly worse, +50–100 mA | 18 Dec 10:39 |
| CPU floors of 1248 MHz at a touch | Nothing beyond the noise, for 150–250 mA more | 18 Dec 12:00 |
| SystemUI boost at uclamp 100 (instead of 50) | No gain | 18 Dec 21:13 |
| A57s up to 1958 MHz (cap lifted) | Shade ~+2 fps, inside its 47–53 spread; Settings and the drawer unchanged. The A57s averaged only 1.1–1.3 GHz in the shade either way. | 19 Dec 01:11 |
| SurfaceFlinger waking only 10.5 ms ahead (Pixel's durations) | Drawer and shade ~2 fps worse | 18 Dec 13:33 |
| Mesa `KHR_no_error` (`debug.mesa.no.error`) | No gain | 18 Dec 15:06 |
| Mesa threaded context on the a4xx (`debug.mesa.fd.tc`, patches 0002/0003) | Draws correctly, but no gain, +~300 mA, and the boot animation never ends | 18 Dec 17:37 |
| glthread (`debug.mesa.fd.glthread` + `debug.mesa.mesa.glthread`) | No change: a frame's GL work must be finished by its swap either way | 18 Dec 18:24 |
| A 4 GB phone's ART heap settings | No gain | 19 Dec 01:19 |
| Compiling SystemUI and the launcher | Already compiled `speed` in the image; nothing to gain | 18 Dec |

The Mesa patches stay in the tree with their switches off, for later tries.

## What limits the shade

From the profile of 19 Dec 01:16 (`out/prof/`, not in the repo) and the traces of 18 Dec 15:29 and 16:21:

- **SystemUI's CPU time** goes to its UI thread (44 %), its RenderThread (24 %) and **the garbage collector (22 %)**. ART runs its userfaultfd compacting collector here.
- **The UI thread** spends its time in SystemUI's own code (Compose, coroutines), ART and the framework, with no single hotspot. It runs 95 % on the A57s, so the boost places it right, but **its frame time does not follow the clock** (uclamp 100 and 1958 MHz both gave nothing). It looks bound by memory latency or waiting, not compute.
- **The memory bus is already at its top clock** all the time (#41), so the bus clock is not a lever.
- **The longest frames** come as the quick settings expand: one RenderThread frame took 81 ms, 53 ms of it drawing offscreen layers. Meanwhile the UI thread waits for its RenderThread, which serves both of SystemUI's windows (`postAndWait`).
- **RenderThread** spends 37 % of its samples in the kernel, and **about 10 % of all its samples go to zeroing and cache-cleaning freshly allocated pages** (`__pi_clear_page`, `dcache_clean_poc`, `shmem_get_folio_gfp`, memcg charging): new GPU buffers, apparently allocated every frame.

## Open leads

Ranked by value. None has been started.

1. **Hardware video decode (#42).** Every video is decoded on the CPU: heavy, hot and hard on the battery. This is the largest real-world gain left. It means bringing up the Venus video block in the kernel and Android's codec stack, which is a multi-session project.
2. **Per-frame buffer allocation in RenderThread.** Find which buffers are new every frame (HWUI's layers, or Mesa's buffer cache missing) and whether reusing them saves the ~10 %. It needs a trace first; the outcome is uncertain.
3. **The garbage collector.** Try ART's concurrent copying collector instead of the userfaultfd one. `ro.dalvik.vm.enable_uffd_gc` is read-only, so this takes a build and an A/B (about 45 min), not a runtime switch.
4. **App compilation.** On 18 Dec, 116 of 125 packages were only `verify` (interpreted and JIT-compiled). ART's background dexopt runs during idle maintenance (screen off, charging, idle). On the PC the USB wakelock keeps the phone awake, so that may never run (*not verified*). Check `dumpsys package dexopt` after some use, and run `cmd package bg-dexopt-job` by hand if needed.
5. **The quick settings' offscreen layers.** These are SystemUI and HWUI internals, so this is hard to change from the device side.
6. **Power, not speed:** re-test the 388 MHz GPU cap now that the touch boost floors the GPU at 303 MHz; lower the bus clocks at idle (#41); let Android suspend on the PC (#36).
7. **With the new battery:** lift the A57 cap for sustained loads, and run games or 3D benchmarks in Android. Neither has been measured yet, and neither has the CPU cost of video playback.

Not examined yet: drm_hwcomposer waits for the previous frame's present fence before each commit, and in command mode that fence signals at the end of the panel transfer, ~15 ms after kickoff (log, 17 Dec 22:35). Whether this costs frames has not been measured.

## Switches

The runtime switches (clock caps and floors, boost knobs, GPU governor, Mesa, `fw_restart`) are listed in CLAUDE.md's Android section. The power HAL's live state: `adb shell dumpsys android.hardware.power.IPower/default`.
