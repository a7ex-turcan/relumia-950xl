# relumia-950xl

Mainline Linux + LineageOS (`arm64`) on a **Microsoft Lumia 950 XL** (`cityman`, Qualcomm MSM8994 / Snapdragon 810).

The Lumia 950 XL shipped in late 2015 with Windows 10 Mobile and never had official Android. This repository is the attempt to bring up **mainline Linux (`arm64`)** and **LineageOS** on it from scratch — reading the phone's own ACPI tables and Windows 10 Mobile driver/firmware dumps as ground truth, writing or fixing whatever kernel drivers, device-tree nodes, and Android HALs are missing.

Sibling to our Lumia 830 (`tesla`, 32-bit MSM8926) bring-up, kept in its own repository because the 950 XL is a completely different 64-bit platform (MSM8994 + PM8994 + PMI8994, 3 GB RAM, 32 GB eMMC, USB-C, 1440×2560 AMOLED, Adreno 430) and keeping one repo per physical phone prevents cross-device mistakes.

> **Repository visibility:** This repository is **public**. Never commit serial numbers, IMEIs, Wi-Fi/Bluetooth MAC addresses, USB instance IDs, root key hashes, flash backups, partition images, webcam frames, or proprietary Windows/Qualcomm/OEM binaries.

---

## Where It Stands

**Status (10 Dec 2026): Day-1 Steps 1–3 complete — `RM-1116` (`059X523`) identified, stock FFU + EDL loaders verified, Spec-B bootloader unlocked, custom dual-boot `EFIESP` flashed & stock W10M boot verified live.** Next mandatory step: full 32 GB raw eMMC backup + ACPI/W10M ground-truth extraction (Step 4). Track progress and claim work via the pinned Route & Milestone Tracker ([#21](https://github.com/a7ex-turcan/relumia-950xl/issues/21)).

All hardware claims in [docs/findings.md](docs/findings.md) remain pre-arrival reading until verified against this unit's ACPI (`PLAT`), Windows 10 Mobile (`MainOS`), and live mainline Linux dumps ([docs/day1-bringup.md](docs/day1-bringup.md)).

### Hardware status under mainline Linux / LineageOS

| Subsystem | Status | Notes |
|---|---|---|
| Bootloader unlock (Spec-B) | **done** | Verified live 10 Dec 2026 (`UEFI Secure Boot: Disabled`, 41-partition GPT, `VID_045E`-pinned WPinternals 3.0) |
| Full eMMC backup (32 GB) | **done** | Step 4, 15 Dec 2026: raw `mmcblk1` + boot0/1 over Linux RNDIS, SHA-256 matched on phone, stream and readback; ACPI + W10M firmware extracted (`docs/board.md`) |
| Hardware bus audit | **done** | Step 7 ([#7](https://github.com/a7ex-turcan/relumia-950xl/issues/7)): SPMI map (216 PMIC peripherals), I2C/SPI brought up in PIO mode; BLSP BAM probe failure traced to a wrong `compatible` (v1.7 vs v1.4 layout), 9 upstream DT problems listed in `docs/board.md` |
| Second-stage bootloader / fastboot | in progress | Dual-boot `EFIESP` flashed (default W10M verified live; Vol Up BootShim/`lk2nd`, Vol Down Developer Menu) |
| Mainline Linux (`arm64`) + USB RNDIS shell | **done** | Step 6, verified live 15 Dec 2026: 6.12 RAM-only boot from `EFIESP` (BootShim), efifb console, 8 CPUs; RNDIS at **SuperSpeed** (USB 2.0 D+/D- path dead on this unit) via MSM8994 QMP USB3 PHY + HD3SS460 lane switch (`172.16.43.1/24`, 56 MB/s) |
| Display (1440×2560 AMOLED, MDP5/DSI) | **works (Linux, modules)** | Mainline `msm` DRM drives the whole panel, verified live 16 Dec by a quadrant test pattern, fbcon across both halves and brightness levels. The panel is a dual-DSI command-mode AMOLED ("Sergej"/"Duke", per the UEFI firmware), one half per DSI link. Needed: the 20nm DSI PLL mainline never had (patch 0020); a panel driver (0021) with the firmware's init sequence and DCS brightness; MDP5 split display for bonded command-mode DSI, which mainline dropped (0022); display nodes (`cityman-display.dtsi`). Load with `tools/display-up.sh` after `tools/session-up.sh`. msm's runtime power management works: the display block really powers down when the screen blanks (verified over 15 blank/unblank cycles). That needed two fixes found on the phone: TrustZone must restore its access configuration for the display registers after every power-up, or the next register access hangs the phone (patch 0024, as the downstream kernel does); and the display PLL needs ~0.8 ms to restart, four times the kernel's wait (patch 0023). Not yet: built-in at boot, the panel ID read, the GPU |
| Touch | **done (Linux)** | Synaptics S3708AR, `rmi4_i2c` (F01/F12), verified 15 Dec by a corner-tap and swipe test: correct axes, 1440×2560. Android HAL side pending (#10) |
| Keys & vibration | keys **done**, vibration **works (Linux)** | All five keys verified live by a press test (overlay `cityman-keys.dtsi` fixes a stuck volume-up, the focus keycode, the missing volume down and the inverted hall sensors); vibration motor: PMI8994 haptics block (ERM) driven as an input force-feedback device by patch 0202 (`qcom-pmi8994-haptics`, `cityman-haptics.dtsi`), verified live 16 Dec by the phone's own accelerometer (`tools/phone/vibrate`, `tools/phone/imu-shake`). Not yet: Android vibrator HAL |
| GPU (Adreno 430, Freedreno/Mesa) | **works (Linux, modules; #9 open)** | Mainline `msm` + Mesa `freedreno` render on the Adreno 430, verified live 16 Dec: Mesa reports `FD430`, OpenGL 3.1 / OpenGL ES 3.1; a read-back test draws correctly through GMEM at 120 frames/s (3 full-screen blended 1440×2560 layers), and `kmscube` spins on the panel at 60 frames/s. Needed:
- OCMEM support and the 1.5 MB GMEM in it (patches 0025–0028, `cityman-gpu.dtsi`).
- The GPU runs behind its own SMMU (since 16 Dec, kernel #76), through mainline's `qcom_iommu` with patch 0035. Since kernel #79 the display does too (MMU0), so msm needs no VRAM carveout. That SMMU keeps privileged and unprivileged accesses apart by the page's AP[1] bit, and the MDP's fetches are privileged: patch 0036 maps display buffers privileged, except the DSI command buffers. TrustZone owns that SMMU: it gets a secure page-table pool and restores the SMMU's secure config at every power-up, as Windows' and downstream's drivers do. The context banks are reprogrammed after every power collapse, and SCTLR.AFFD is set, since these SMMUs fault on every page with the access flag set. The pool goes to TrustZone at the GPU's bind: given at boot, the display's first power-up reset the phone in most boots.
- The OCMEM lock call must be a SiP call (patch 0033), or GMEM reads back black.
- msm's register dump must skip the SMMU, VMIDMT and XPU (0030).
- An RPM clock rate fix (0032).
- The multimedia NoC's DDR port clock must stay on (0034), or the display reads black once the GPU first goes idle.

- The kernel votes the GPU's rail (VDD_GFX, the RPM's corner domain) whenever the GPU's power domain is on, through a regulator on that domain. Patch 0037 keeps the RPM's interrupt on through suspend, so those votes also work while the phone suspends and resumes.

- **GPU clock scaling:** msm's devfreq runs the GPU from 27 to 628 MHz, using Windows' clock plan for this chip (MSM8994 v2.1, speed bin 0). The RPM raises the GPU's voltage with the clock by itself. The GPU throttles at 80 °C (gpu-thermal zone). gltest: 121 fps at 148 MHz, 449 at 628, and 402 sustained over 3 minutes (throttled to 508 MHz at 78 °C).

Run `tools/gpu-up.sh` after `tools/display-up.sh`. |
| Video decode (Qualcomm Venus, MSM8994) | **works (Linux + LineageOS, #42)** | Mainline `qcom-venus` (`venus-core`/`venus-dec`/`venus-enc`) with unmodified W10M `qcvss8994.mbn`, patches `0600`–`0602` (`msm8994` res/OPP/clocks, `MMU4` DMA+`IOMMU_PRIV` deferred behind `msm`, upstream `mmcc-msm8994` missing `VCODEC0_CLK_SRC` & `BRANCH_HALT_SKIP` fixes), and Android `v4l2_codec2` (`c2.v4l2.{avc,hevc,vp8}.decoder`, patches `0001`–`0002`). Verified live 21 Dec: 1080p60 H.264, 1080p60 HEVC, and 720p30 VP8 decode in hardware (`media.swcodec` **0.0 %** CPU vs 230–364 % software; `c2-service-v4l2` 13–22 % CPU), pixel-perfect NV12, runtime PM suspends cleanly when idle. |
| Wi-Fi & Bluetooth | **Wi-Fi and Bluetooth work (Linux)** | QCA6174. BT on UART8, verified live 16 Dec: `hci_uart` (QCA) over serdev loads the W10M rampatch/NVM (ROM 3.2), LE scan and BR/EDR inquiry find nearby devices. Needs a BD address (the NVM's is a placeholder). Wi-Fi on PCIe1, verified live 16 Dec: our MSM8994 QMP PCIe PHY driver and `pcie-qcom` support (patches 0100/0101) train a Gen1 x1 link from the phone's ACPI sequence, `ath10k_pci` runs linux-firmware `firmware-6.bin` with W10M's board data (`bdwlan30.bin`), and a scan finds 2.4 and 5 GHz networks. **Joins a WPA2 network** (16 Dec, `tools/phone/wifi-connect.sh`: `wpa_supplicant` + `udhcpc`): 5 GHz, DHCP, internet, ≈108 Mbit/s HTTP download |
| USB-C & charging (PMI8994) | **state readable (Linux)**; charging itself untouched | The firmware leaves the charger on (fast charge, 2 A, 4.35 V float) with the USB input capped at **500 mA** on the PC's CDP port, so idle Linux roughly breaks even and load drains the battery. Patch 0203 reports it read-only (battery status/health, `usb` online/type/input limit). With the owner's OK, sessions raise the input limit to **1200 mA** (`tools/phone/kmod/chg_icl` + governor `tools/phone/chg-watch.sh`, started by `tools/session-up.sh`). That is the most this PC port holds under full load: the phone charges at idle (+0.3 A) and full CPU load drains only 0.2–0.5 A instead of 1.1–1.35 A. The governor backs off at 45 °C; the firmware's float voltage, charge current and temperature limits are untouched. **Safety gate:** no charger writes without owner OK |
| Fuel gauge / battery level | **works, read-only (Linux)** | PMI8994 FG as a `power_supply` battery (patch 0203, `cityman-battery.dtsi`): charge, voltage, OCV, current and temperature, verified live 16 Dec against the BCL registers and a CPU load, plus the charger's status, health and limits read-only (`tools/phone/battery.sh`). It writes only the FG memory interface's access/address registers (owner-approved), never the gauge's settings or the charger. Not yet: Android health HAL |
| Audio (ADSP / TAS2553 / SLIMbus WCD9330) | **works (Linux + LineageOS, #14)** | Rear loudspeaker (TI TAS2553 on `QUAT_MI2S_RX`, `MultiMedia1`), earpiece (`EAR`), 3.5 mm headphones (`HPHL`/`HPHR`, `MultiMedia2`), internal HAAC digital MEMS mics (`DMIC1..4`, `MultiMedia3`), and 3.5 mm headset mic (`ADC2`) via ADSP QDSP6 + SLIMbus register access mode (patch `0400`), custom WCD9330 TomTom codec driver (patch `0407`), PM8994 clock-divider fix (`0408`), and MSM8994 sound card (`0401`). Native LineageOS 24.0 ALSA UCM2 profile (`ucm2/{Lumia_950_XL,HiFi}.conf`) with `latency_ms=40` (`period=960, buffer=3840`, `xruns=0`), `Lumia 950 XL Headset Jack` input switch (`config_useDevInputEventForAudioJack=true`, UCM2 `JackControl`), verified live 22 Dec with simultaneous speaker playback, HAAC stereo mic capture (Recorder & Aperture video), and earpiece/headphone routing. Pending: physical 3.5 mm MBHC plug polarity calibration and TAS2553 I/V speaker protection. |
| Sensors (IMU, mag, ALS/prox, barometer) | **works (Linux + LineageOS, #13)** | All 6 sensors live in LineageOS via mainline IIO Sensors HAL (`sensors.conf`, `backends=iio`, `proximity_near_level=400`): ICM-20630 (`inv_icm20x4x`, patch `0200` with DT mount-matrix + writable per-axis offsets), AK09912 magnetometer (DT `mount-matrix = -1,0,0;0,1,0;0,0,-1` from ACPI `MROT`), ZPA2326 barometer (polled), and QPDS-T900 / APDS-9930 prox/ALS (patch `0205` fixes 32-bit lux overflow & dark-room 0-lux freeze; DT applies Lumia 950 XL cover-glass `GA=11.2003`, `ATIME=238` + rescaled Adaptive Brightness curve). |
| NFC | **controller works (Linux)** | PN547 (NCI, ACPI `NFC1`) on I2C6 `0x28`, verified live 16 Dec: `nxp-nci` plus the PMIC's pin-controlled BB_CLK2 the chip requests (patch 0201, `cityman-nfc.dtsi`); NCI init succeeds (`tools/phone/nfcup`). Not yet: reading a tag, Android NFC HAL |
| Cameras (20 MP PureView + OIS/AF + triple-LED flash) | **rear 20 MP + OIS/AF + video + flash work (Linux + LineageOS, #16)** | Rear 20 MP Sony IMX230 (`ccs` on CCI1 `0x10`) + ROHM `BU242xx` OIS/AF MCU/DSP (`rohm-bu242xx`, patch `0806`, CCI1 `0x3e`, internal ROM, no FW upload needed) through mainline `qcom-camss` (`0800`–`0806`, `cityman-camss.dtsi`, PCB data-lanes `<3 2 4 0>`). **In Android (LineageOS 24.0, super `3befe5ef…`):** AIDL `ICameraProvider/internal/0` streams 2×2 binned live preview/video via AArch64 NEON SIMD 4-way parallel ISP (~18.5 ms/frame), exact factory Lumia 950 XL D65 CCM (`0AEACA05.dcc`), 4× digital zoom, tap-to-expose, `BU242xx` CDAF + manual focus + hardware OIS, EXIF APP1 metadata, Hill flash/torch, and on-demand **native 20 MP (`5344×4016` → `4008×5344`) PureView JPEG stills**. Verified live 23 Dec across 3 consecutive Aperture sessions (21.42 MP EXIF JPEG + H.264/HAAC MP4 video, 0 SMMU faults, 0 xruns). Front 5 MP sensor fails in stock W10M too (hardware fault). |
| Modem & GPS (MSM8994 MSS) | **boots + QMI/GNSS live (Linux shell, #18)** | MSS boots RAM-only with unmodified W10M `qcdsp28994.mbn` + `mba.b00` (`0505`, `modem-up.sh`, RAM copies of `MODEM_FS*`). QMI DMS/NAS/UIM/DPM (`DATA5_CNTL` → `/dev/wwan0qmi0`) and **`QMI_LOC` v2 GNSS (`service 16`, port `36`)** answer over both QRTR and QMUX (verified live 23 Dec, no SIM required for `QMI_LOC`). Android RIL/GNSS HAL pending. |
| CPU frequency scaling & thermal | **done (Linux)** | A53 384–1555.2 MHz (9 steps), A57 384–1958.4 MHz (13 steps), the downstream plan for this speed bin, with schedutil. Our cluster clock driver (patch 0010) relocks each cluster PLL and votes VDD_MX above a 1593.6 MHz VCO. TSENS throttling (MSM8994 added to mainline TSENS, patch 0011), with passive trips at 80 and 90 °C: full 8-core load holds about 80 °C, with a single peak of 92 °C from a cold start. CPU idle: core retention + core power collapse through the hypervisor's PSCI. |
| Suspend (`s2idle`) | **works (Linux)** | Verified live 16 Dec: patch 0504 keeps the USB30 GDSC on; the PM8994 RTC alarm and the power key wake it, USB back in 1 s (`tools/phone/suspend-test.sh`, `pwrkey-wake-test.sh`). The A57 power collapse is off (it hangs the phone under load), so the A57 cluster sleeps in retention. Not yet: power draw, sleeps longer than the PMIC watchdog's 60 s, Android |

---

## The Route

Each step is verified on the real phone before building on top of it:

1. **Know the phone (read-only).** Identify exact variant (`RM-1085` Single-SIM vs `RM-1116` Dual-SIM), product code, Windows 10 Mobile build, firmware revision, and battery level via MTP/USB before writing a single byte.
2. **Secure stock recovery files.** Download & verify the exact stock FFU and emergency loaders (`.ede`/`.edp`) for this unit's variant into `firmware/` (gitignored).
3. **Unlock the Spec-B bootloader** with WPinternals.
4. **Full raw eMMC backup** (~32 GB) + standalone device-unique partitions (`DPP`, `MODEM_FS*`, `PLAT`, GPT) into `backups/` (gitignored), verified by streaming + readback SHA-256. Extract ACPI tables (`DSDT`/`SSDT`) and Windows 10 Mobile driver/registry inventory into `dumps/` (gitignored) to populate [docs/board.md](docs/board.md).
5. **Second-stage boot + `fastboot` / RAM-only boot loop** (BootShim + UEFI / `lk2nd` on `EFIESP`, leaving stock Windows 10 Mobile bootable for recovery and safe charging).
6. **Mainline Linux (`arm64`) with USB networking (`172.16.43.1`)** booted purely from RAM — the fast feedback loop for hardware probing and driver development.
7. **LineageOS (`arm64`)** on our mainline kernel up to home screen + touch + GPU (`freedreno`).
8. **Subsystem bring-up, one piece at a time** (often in parallel git worktrees): display/brightness, Wi-Fi/BT, sensors, audio, haptics, NFC, battery gauge & charging, cameras & flash, modem, suspend.

---

## Repository Map

| Path | Purpose |
|---|---|
| [CLAUDE.md](CLAUDE.md) | Primary agent instructions, safety gates, privacy rules, multi-agent coordination, and live-state snapshot |
| [AGENTS.md](AGENTS.md) | Universal agent entry point (points any coding agent to `CLAUDE.md` and the Day-1 runbook) |
| [docs/findings.md](docs/findings.md) | Pre-arrival hardware research, mainline `msm8994` / `cityman` pointers, and lessons carried over from Lumia 830 |
| [docs/day1-bringup.md](docs/day1-bringup.md) | Step-by-step Day-1 bring-up checklist once the Lumia 950 XL arrives |
| [docs/board.md](docs/board.md) | Hardware matrix: buses, pins, regulators, Windows drivers, Linux drivers, upstream DT, and live readings |
| [docs/phone.md](docs/phone.md) | What this specific unit has reported about itself (non-identifying metadata + partition layout) |
| [docs/performance.md](docs/performance.md) | Android speed: current fps, what is in place, what was tried and rejected, what limits the shade, open leads |
| [docs/aod.md](docs/aod.md) | Always-on display (#49): what Android needs, and Windows' Glance sequence for this Samsung AMOLED (low-power mode, partial rows, display supply) |
| [docs/log.md](docs/log.md) | Chronological log of everything done to the phone (tools, files, hashes, outcomes) |
| [docs/recovery-ffu.md](docs/recovery-ffu.md) | Stock FFU and Emergency Download (EDL) soft-brick recovery runbook |
| [docs/wpinternals-3.0-from-source.md](docs/wpinternals-3.0-from-source.md) | Prebuilt patched WPinternals 3.0 (`3.0-preview4.1`) location, 5 source patches, and safe CLI usage |
| [docs/multi-agent.md](docs/multi-agent.md) | Multi-agent worktree isolation, patch/DT numbering, RAM limits, and live-phone window handoff rules |
| [tools/README.md](tools/README.md) | Reusable host helpers (`mtp_info.py`, `cam.py`, `shell.py`, `push.py`, `pull.py`, Windows hive/MainOS extractors) |
