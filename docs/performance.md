# Android performance on the 950 XL

Where LineageOS's speed stands, what is in place, what was tried and rejected, and what is left. Status: **26 Dec 2026** (LineageOS `super` `6174850b…`, Android kernel `#74`, `EFIESP` `6177f0b9…`). Native **1440×2560** is the default, with a live **Settings → Display → Screen resolution** switch (`1440×2560` ↔ `1080×1920`, hardware MDP5 plane scaling, automatic `560 ↔ 420 dpi` density scaling, no reboot).

Every figure below is *Live*, measured on this phone. The full data, with the exact commands, is in [log.md](log.md) under the date given. Related issues: [#9](https://github.com/a7ex-turcan/relumia-950xl/issues/9) (display and GPU), [#19](https://github.com/a7ex-turcan/relumia-950xl/issues/19) (CPU clocks and thermal), [#37](https://github.com/a7ex-turcan/relumia-950xl/issues/37) (battery undervoltage), [#41](https://github.com/a7ex-turcan/relumia-950xl/issues/41) (bus clocks), [#42](https://github.com/a7ex-turcan/relumia-950xl/issues/42) (video decode).

## Summary

- **Settings, the app drawer, and recents run at ~58.5–59.5 fps at native 1440×2560** on the 60 Hz panel (and **58.6–60.3 fps** in the 1080×1920 performance mode). **The notification shade runs at ~49–51 fps** (`p90` 48–53 ms at native 1440p, matching the earlier 1080p build's 53 ms and down from 65–85 ms at 1440p before).
- **RenderThread kernel overhead was cut from 37–39 % down to 28.1 % at native 1440p** via transparent hugepages for shmem/DRM GEM (`shmem_enabled=within_size`), GPU SMMU runtime-PM autosuspend (patch `0044`, eliminating 13.5 % of RenderThread CPU spent in TrustZone `restore_sec_cfg(18)` SMCs and GDSC power-collapse spin-waits during buffer unmap), and a 388 MHz GPU touch boost floor.
- The shade is still held primarily by **SystemUI's own UI thread** (`73/78` late frames in 1440p shade; Compose, coroutines, ART allocation/GC). Higher CPU clocks, stronger boosts, CC GC, and 64 KiB anonymous mTHP did not reliably move it.
- **The A57 cap (1536 MHz, for the battery) does not limit the UI.** Lifting it to 1958 MHz gained ~2 fps in the shade, within the noise. The new battery matters for heavy sustained loads (games, benchmarks), not for UI smoothness.
- **Hardware video decode & encode (#42, closed 22 Dec):** Qualcomm Venus (`qcom-venus` + `v4l2_codec2`) now decodes 1080p60 H.264/HEVC and 720p30 VP8 (`media.swcodec` **0.0 %** vs 230–364 % CPU) and encodes H.264 for screen recording and camera video.
- **Interconnect bus scaling (#41, closed 22 Dec):** `qnoc-msm8994` + MDP5/Adreno ICC scaling drops idle bus votes (`mmss_mmssnoc_axi_clk` `300 → 75 MHz`), saving **~130–141 mA (~550–570 mW)** at idle.

## Current numbers

Latest verification on **kernel `#60` + `super` `0e9d1a54…` (24 Dec 2026, native 1440×2560, `0` `pp done` timeouts across all 4 scenarios, W10M-interpolated CPR open-loop OPPs + `rt_uclamp=256`/`sugov=4000 us`):** Settings **60.0 fps** (`p50=9 ms`, **`+135 mA` net charging** on 1200 mA USB vs `-163 mA` on `#41`), App drawer **58.1 fps** (`+254 mA`, `0` client composition), Notification shade **55.4 fps** (`208/228` frames at 16 ms, `p50/p90/p99 21 / 48 / 69 ms`, `+130 mA`, `0` client composition), Recents **58.0 fps** (`0` client composition).

Previous reference on **kernel `#41` + `super` `3befe5ef…` (23 Dec 2026, native 1440×2560, `0` client composition frames, `0` `pp done` timeouts across 1,952 frames):** Settings **59.1 fps** (`p50=12 ms`, `-163 mA` mean on 1200 mA USB), Notification shade **53.3 fps** (`201/228` frames at 16 ms), Recents **59.3 fps** (`p50=13 ms`).

Kernel #23 (`da6764dd…`) + `super` `3f97e380…` (21 Dec 2026), on the PC's USB port, switched live via **Settings → Display → Screen resolution** (`usesDeviceComposition=true`, `clientCompositionFrames=0` in both modes).

| Scenario | Native 1440×2560 (560 dpi, default) | 1080×1920 mode (420 dpi) | Source |
|---|---|---|---|
| Settings scroll | **59.2 fps**, p50/p90/p99 **11 / 15 / 25 ms**, 1.18 % jank, GPU 4.8 ms | **58.6 fps**, p50/p90/p99 **10 / 13 / 24 ms**, 0.18 % jank, GPU 3.0 ms | log, 21 Dec 17:58–18:01 |
| App drawer | **58.4–58.6 fps**, p50/p90/p99 **13–14 / 16–19 / 24–40 ms**, 2.68–3.42 % jank, GPU 6.6 ms | **60.3 fps**, p50/p90/p99 **11 / 17 / 40 ms**, 2.70 % jank, GPU 4.0 ms | log, 21 Dec 17:58–18:10 |
| Notification shade | **49.1–50.6 fps**, p50/p90/p99 **21–26 / 48–53 / 73–81 ms**, 0 missed SF frames | **50.1 fps**, p50/p90/p99 **19 / 48 / 89 ms**, 0 missed SF frames | log, 21 Dec 17:58–18:10 |
| Recents | **59.5 fps**, p50/p90/p99 **10 / 14 / 30 ms**, 1.15 % jank | — | log, 21 Dec 18:00 |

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
| GPU floor 388 MHz at a touch | `vendor.prop`: `debug.cityman.boost_gpu_hz=388000000` (raised from 303 MHz) | At native 1440p, drawer GPU median 8.0 → 6.7 ms, GPU-late frames halved (20/11 → 8/6), drawer 58.6–59.0 fps at no extra drawer current (A/B 21 Dec) | 18 Dec 16:14; 21 Dec |
| SystemUI boost at a touch | `debug.cityman.boost_fg_uclamp=50` (SystemUI sits in the `foreground` group, even with the shade open) | Shade +2–3 fps, won all 3 rounds; ~70 mA more while a finger is down | 18 Dec 16:22 |
| Native 1440×2560 default + live 1080×1920 mode switch | `android/patches/external/drm_hwcomposer-upstream/0002`, `vendor.hwc.drm.scaled_modes=1080x1920`, `displayconfig/default.xml` (`560 ↔ 420 dpi`) | Restores native 518 ppi default; unlocks stock **Settings → Display → Screen resolution** live switch with hardware MDP5 plane scaling (`clientCompositionFrames=0`) and identical physical UI size | 21 Dec |
| Transparent hugepages for shmem/DRM GEM | `tools/linux/android.config` (`CONFIG_TRANSPARENT_HUGEPAGE=y`, `_MADVISE=y`), `init.cityman.rc`: `shmem_enabled within_size` | Backs ≥ 2 MiB `drm_gem` buffers (`ShmemHugePages: ~237–256 MiB`, `AnonHugePages: 0`) with 2 MiB folios / 1 MiB SMMU sections instead of ~2,040–3,600 4 KiB pages; `shmem_get_folio_gfp` + memcg charging dropped below 0.45 % on RenderThread | 21 Dec |
| GPU & GPU SMMU runtime-PM autosuspend (250 ms) | `tools/linux/patches/0044` (GPU SMMU `sec_id=18` post-attach 250 ms autosuspend), `init.cityman.rc` (GPU `autosuspend_delay_ms 250`) | Eliminated 13.5 % of RenderThread CPU at 1440p (`7.1 % __delay_cycles` + `6.4 % __arm_smccc_smc` in `qcom_iommu_unmap` GDSC/TZ restore thrashing); RenderThread kernel share 39.1 % → 28.1 %; SMMU still suspends cleanly when idle | 21 Dec |
| USAP pre-forked Zygote pool | `device.mk`: `dalvik.vm.usap_pool_enabled=true` | Pre-forks Zygote workers for faster cold app launches | 21 Dec |
| Mesa damage region | `android/patches/external/mesa/0001` (`debug.mesa.fd.damage=0` turns it off) | Works (skips reloading tiles), but no measurable fps or current change; left on | 17 Dec 19:42, 22:02 |
| zram, no swap read-ahead | `persist.sys.zram_enabled=1`, `vm.page-cluster 0` (from the Lumia 830) | Memory pressure, not fps; not measured | 18 Dec |
| Hardware video decode & encode (Venus, #42) | `qcom-venus` (`0600`–`0604`) + `v4l2_codec2` (`0001`–`0004`) | 1080p60 H.264/HEVC & 720p30 VP8 decode at `0.0 %` video SW CPU (vs 230–364 % SW); patch `0004` eliminates `4096×4096` `HW is overloaded` (`510 MHz` turbo slam) and cuts input CMA `64 → 16 MiB`; H.264 encode for screenrecord & camera video | 21–24 Dec |
| MSM8994 interconnect scaling (#41) | `qnoc-msm8994` (`0700`–`0702`), `cityman-icc.dtsi` | Scales 6 NoCs via SMD-RPM (`mmss_mmssnoc_axi_clk` `300 → 75 MHz`); saves **~130–141 mA** (~550–570 mW) at idle | 22 Dec |
| QFPROM CPR open-loop voltages + W10M per-frequency interpolation (#19) | `tools/linux/patches/0049`, `cityman-{cpufreq,thermal}.dtsi` | Applies per-chip QFPROM CPR fuses + W10M `QCpep8994.sys` `0x4899e4` linear MHz interpolation (`A53 890..1080 mV`, `A57 830..1125 mV`, retaining `+25..35 mV` open-loop margin); saves `-48..-57 mA` at mid-OPPs, raises heavy-load `VBAT` min by `+245 mV`, and keeps 60 s 8-core `dvfs-torture` below thermal stop (`tmax=88 °C`) | 24 Dec |
| RT uclamp & schedutil rate-limit tuning | `init.cityman.rc`: `sched_util_clamp_min_rt_default=256`, `schedutil/rate_limit_us=4000` | Eliminates `sugov:0` `12.9 %` RT churn, cuts A53/A57 frequency transitions `2.3×` / `3.7–4.8×`, and saves `-83 mA` settled idle A/B | 24 Dec |
| Zero-copy DMABUF Camera viewfinder + Hardware PDAF + native 16:9 WOI crop 1080p30 + live `59.98 fps` `720p60` + NEON 20 MP demosaic, HDR+ & aligned night stacking (#16) | `tools/linux/patches/{0805,0807,0810,0811}`, `android/device/microsoft/cityman/camera/{Imx230Camera,CameraSession,Torch}.{h,cpp}` | Imports single-stream gralloc NV12 buffers (`1280×960` Photo, `1280×720` High-Speed, & `1920×1080` with `0810` padded `uvOff=2088960`) directly into VFE 4.6 PIX (`V4L2_MEMORY_DMABUF`, depth 3): exact `31.71 fps` Photo & **`59.984 fps` `720p60`** (`1284×724 → 1280×720` `4×4` `0xFF0D` with `0807` `BINNING_WEIGHTING=2`) at `0.00 ms` copy/isp (`camera.provider` CPU `46.8 % → 7.3–8.0 %`); `0805` `ccs_set_crop()` fix unlocks seamless `16:9 ↔ 4:3` switching and true IMX230 16:9 WOI readout (`5344×3008 → 2672×1504`, `crop +0`, **`30.67 fps`** dual-stream 1080p30); **live-calibrated 1-frame IMX230 Area-Mode Hardware PDAF (`0807` + `0811` `VFE0_RDI1 WM6` `DT=0x36` side-channel, `8×6` grid, `K_dcc = 1.06 DAC/Q2-LSB`)** + 3-point `±18 DAC` CDAF micro-polish locks focus in **`383 ms`** (`conf=255`); 16-wide NEON Hamilton-Adams 20 MP demosaic runs in **`467–501 ms`** (**`0.94 s`** total); live 20 MP NEON 3-bracket `-1.5/0/+1.5 EV` HDR+ fusion (`SCENE_MODE_HDR`, `803 ms`) and handheld `±16 px` Bayer-aligned 4-frame night stacking (`ISO >= 800`, `-47.6%` raw noise, `3.39 → 1.78`, `~523 ms`) | 24–26 Dec |
| Native zero-fork C `cityman-usb-heal` + `cityman-chg-watch` daemons & zero-spam NFC idle | `android/device/microsoft/cityman/init/{cityman-usb-heal.c,cityman-chg-watch.c,Android.bp}`, `android/patches/hardware/nxp/nfc/0002-pn8x-silence-idle-select-timeout.patch` | Replaced `mksh` polling scripts (which still consumed `144 s` of CPU over a `6 h 45 min` overnight soak on `#72` from `/system/bin/sleep` forks) with zero-fork native C binaries using `nanosleep()`, raw `open()/read()/write()`, `__system_property_get/set()`, and `syscall(__NR_finit_module)` — cutting standby daemon CPU by ~300× (`00:00:00` CPU on cold-booted `#74`, 5/5 host regression tests passed); NFC `pn8x` `0002` silences normal 2.0 s idle `select()` timeouts (`E/NxpTml` logcat spam `~1,670/hour → 0/hour`) | 24–26 Dec |
| A57s capped at 1536 MHz | `vendor.prop`: `debug.cityman.a57_max=1536000` | Keeps the old battery out of undervoltage resets (#37); costs the UI nothing measurable (see below) | 17 Dec 21:52 |

For switching between 1440p and 1080p, see the next section.

## Resolution: native 1440p (default) and live 1080p mode

Native **1440×2560** (515–518 ppi, 560 dpi) is the default again: the static `CitymanFrameworksOverlay` (`config_maxUiWidth=1080`) was removed, and `drm_hwcomposer` patch `0002` (`vendor.hwc.drm.scaled_modes=1080x1920`) exposes a second logical display mode (`1080×1920 @ 60.01 Hz`, distinct config group) backed by the physical `1440×2560` KMS mode. When `1080×1920` is selected in **Settings → Display → Screen resolution**:

- `HwcDisplay` scales every layer's `display_frame` onto MDP5 hardware planes (`usesDeviceComposition=true`, `usesClientComposition=false`, zero GPU composition).
- `/vendor/etc/displayconfig/default.xml` (`<densityMapping>`) automatically switches logical density between **560 dpi** (`1440×2560`) and **420 dpi** (`1080×1920`), keeping every UI element the exact same physical size on screen with no reboot (verified on desk camera).
- With kernel #23 (THP + GPU SMMU autosuspend + 388 MHz GPU touch floor), native 1440p now matches or beats the earlier 1080p build's p90/p99 frame times in Settings (`15 / 25 ms`), Drawer (`16–19 / 24–40 ms`), Recents (`14 / 30 ms`), and Shade (`48–53 / 73–81 ms`). Switching to 1080p still cuts GPU time per frame by ~38–40 % (e.g. Settings `4.8 → 3.0 ms`, Drawer `6.6 → 4.0 ms`) for extra thermal/GPU headroom in heavier apps or games.

## Tried and not adopted

| Change | Result | Log |
|---|---|---|
| GPU governor up-threshold 80 (instead of 50) | Lower GPU clocks, but slower frames and no current saved | 18 Dec 10:35 |
| GPU capped at 388 MHz | On 1080p (17 Dec): same fps for ~100 mA less; on **native 1440p** (24 Dec 2-round A/B): regressed Settings `59.9/59.6 → 56.6/55.3 fps`, doubled `p50` (`9 → 17–20 ms`), and multiplied >16.7 ms frames `6×` (`9–12 → 59–66`) with no power win — keep `628 MHz` default | 17 Dec 22:02; 24 Dec |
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
| ART Concurrent Copying GC (`OVERRIDE_ENABLE_UFFD_GC := false`) | Regressed shade UI median (`9.7–11.9 → 12.0–14.2 ms`) and p50 (`19–20 → 25–27 ms`), added `1.64 %` ARM64 read-barrier overhead on UI thread, and raised `HeapTaskDaemon` CPU (`0.80 % → 1.00 %`); reverted to UFFD Mark-Compact GC | 21 Dec |
| Longer touch boost window (`boost_ms=1000` vs `600`) | Added ~150 mA in the shade with no fps/p90 gain; kept at 600 ms | 21 Dec |
| Linux 6.12 64 KiB anonymous mTHP (`hugepages-64kB/enabled=always`, ARM64 `CONT-PTE`) | Worked cleanly (`454` allocs, `0` fallbacks, ~0 RAM overhead), but split 1–1 on shade in 2-round A/B (`50.0, 51.0` vs `50.6, 49.1` fps); left at `never` | 21 Dec |
| Globally forcing `cmd package compile -m speed` on `verify` apps | Helped small pure-Java/Compose apps (`calculator2` `1151 → 947 ms`), but neutral/slower on larger I/O-bound apps (`dialer`, `documentsui`) due to larger `.odex` read-in; leave to normal `speed-profile` `bg-dexopt` | 21 Dec |

The Mesa patches stay in the tree with their switches off, for later tries.

## What limits the shade

From the kernel #23 native-1440p profiles of 21 Dec (`out/prof/perf-final-1440p-1221-180241.txt` and DWARF UI-thread profile, not in the repo):

- **SystemUI's CPU time** goes to its UI thread (`1.95 %` of all-CPU time), its RenderThread (`1.11 %`, down from `1.53 %` before patch `0044`) and **the garbage collector** (`HeapTaskDaemon` `0.89 %`). In framestats, **73 of 78 late frames** in 1440p shade are UI-thread-longest (`ui` median `10.8–12.1 ms`, `p90` `33 ms`), while `issue` median is `3.4–3.8 ms` and GPU-longest late frames are 0.
- **The UI thread** spends 35.7 % in `SystemUI.odex` (Compose runtime, coroutines), 16.6 % in `libart.so` (`5.6 %` inclusive in `art_quick_deliver_exception`—mostly Kotlin coroutine `CancellationException` on shade open/close—and `~2.5 %` in `nterp` for uncompiled `framework.jar` methods outside the 8.5 MiB `boot-framework.oat` profile), 15.0 % in the kernel (`3.8 %` in `el0_da` 4 KiB page faults inside ART TLAB allocations after UFFD GC), 10.7 % in `boot-framework.oat`, and 7.1 % in `boot.oat`.
- **The memory bus is already at its top clock** all the time (#41), so the bus clock is not a lever.
- **RenderThread** kernel overhead dropped from `37–39 %` to **`28.1 %`** at native 1440p (THP + patch `0044`). The largest remaining kernel cost on RenderThread is **`5.1 % __pi_dcache_clean_poc + 4.7 % __pi_clear_page + 1.0 % dcache_inval_poc` (`10.8 %`)**: kprobe tracing (`msm_gem_new_handle`) showed `NotificationShade` destroys its `BLASTBufferQueue` on close and re-allocates `4 × 15 MiB` gralloc buffers per pull (`8 × 15 MiB` across 2 pulls), which `msm_gem` lazily zeroes and cache-cleans on RenderThread's first submit.

## Open leads

Ranked by value.

1. **Power, not speed:** re-test the 388 MHz GPU cap now that the touch boost floors the GPU at 388 MHz.
2. **With a fresh battery:** lift the A57 cap for sustained loads, and run games or 3D benchmarks in Android.

*(Investigated and closed 23 Dec: per-pull `NotificationShade` `4 × 15 MiB` gralloc churn (`NotificationShadeWindowControllerImpl.applyVisibility()` sets `View.INVISIBLE` → WMS destroys the `SurfaceControl` → `ViewRootImpl.destroySurface()` tears down `BLASTBufferQueue` + `minigbm` GEM buffers). Keeping `45–60 MiB` of unswappable GPU-mapped shmem pinned permanently on a 3 GB RAM phone (already carrying ~300 MiB zram at idle) would increase zram/GC pressure on SystemUI's UI thread (which causes 73/78 late shade frames) merely to save ~0.12 % of all-CPU time (`10.8 %` of RenderThread's `1.11 %`, with 0 GPU-late frames). Left untouched by design.)*

*(Completed from previous leads: #42 hardware video decode & encode — closed 22 Dec; #41 idle bus clock scaling — closed 22 Dec; #49 Glance AOD & real `s2idle` suspend — closed 22 Dec.)*

Not examined yet: drm_hwcomposer waits for the previous frame's present fence before each commit, and in command mode that fence signals at the end of the panel transfer, ~15 ms after kickoff (log, 17 Dec 22:35). Whether this costs frames has not been measured.

## Switches

The runtime switches (clock caps and floors, boost knobs, GPU governor, Mesa, `fw_restart`) are listed in CLAUDE.md's Android section. The power HAL's live state: `adb shell dumpsys android.hardware.power.IPower/default`.
