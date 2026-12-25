# relumia-950xl

Mainline Linux + LineageOS (`arm64`) on a **Microsoft Lumia 950 XL** (`cityman`, Qualcomm MSM8994 / Snapdragon 810).

The Lumia 950 XL shipped in late 2015 with Windows 10 Mobile and never had official Android. This repository is the attempt to bring up **mainline Linux (`arm64`)** and **LineageOS** on it from scratch — reading the phone's own ACPI tables and Windows 10 Mobile driver/firmware dumps as ground truth, writing or fixing whatever kernel drivers, device-tree nodes, and Android HALs are missing.

Sibling to our Lumia 830 (`tesla`, 32-bit MSM8926) bring-up, kept in its own repository because the 950 XL is a completely different 64-bit platform (MSM8994 + PM8994 + PMI8994, 3 GB RAM, 32 GB eMMC, USB-C, 1440×2560 AMOLED, Adreno 430) and keeping one repo per physical phone prevents cross-device mistakes.

> **Repository visibility:** This repository is **public**. Never commit serial numbers, IMEIs, Wi-Fi/Bluetooth MAC addresses, USB instance IDs, root key hashes, flash backups, partition images, webcam frames, or proprietary Windows/Qualcomm/OEM binaries.

---

## Where It Stands

**Status (25 Dec 2026): Mainline Linux 6.12 + LineageOS 24.0 (Android 17, `arm64`) boot natively on `RM-1116` (`059X523`) with dual-boot stock Windows 10 Mobile preserved.** Display (1440×2560 + live 1080p switch + Glance AOD), touch + single-tap-to-wake, Adreno 430 GPU, Qualcomm Venus hardware video decode & encode, Wi-Fi, Bluetooth, NFC, ADSP/TAS2553/WCD9330 audio + HAAC mics + 3.5 mm MBHC, all 6 calibrated sensors + adaptive brightness, JEITA USB-C charging, rear 20 MP PureView VFE 4.6 HW ISP camera (zero-copy DMABUF viewfinder + pure-NEON 20 MP stills + OIS/AF + 1080p30 video + flash), **Windows Hello 850 nm NIR Iris Biometric Unlock** (`siiri-ir` + eye-safe PMI8994 IR illuminator + AIDL `IFace` V5 HAL), hardware GPS/GNSS (`IGnss` V3 over `QMI_LOC`), interconnect bus scaling, QFPROM CPR interpolated CPUfreq/thermal throttling, and `s2idle` suspend all run live on hardware. Track milestones via the pinned Route & Milestone Tracker ([#21](https://github.com/a7ex-turcan/relumia-950xl/issues/21)).

All hardware claims in [docs/findings.md](docs/findings.md) have been verified against this unit's ACPI (`PLAT`), Windows 10 Mobile (`MainOS`) driver disassemblies, and live mainline Linux / LineageOS runs ([docs/board.md](docs/board.md), [docs/log.md](docs/log.md)).

### Hardware status under mainline Linux / LineageOS

| Subsystem | Status | Notes |
|---|---|---|
| Bootloader unlock (Spec-B) | **done** | Verified live 10 Dec 2026 (`UEFI Secure Boot: Disabled`, 41-partition GPT, `VID_045E`-pinned WPinternals 3.0) |
| Full eMMC backup (32 GB) | **done** | Step 4, 15 Dec 2026: raw `mmcblk1` + boot0/1 over Linux RNDIS, SHA-256 matched on phone, stream and readback; ACPI + W10M firmware extracted (`docs/board.md`) |
| Hardware bus audit | **done** | Step 7 ([#7](https://github.com/a7ex-turcan/relumia-950xl/issues/7)): SPMI map (216 PMIC peripherals), I2C/SPI brought up in PIO mode; BLSP BAM probe failure traced to `compatible` v1.7 vs v1.4 layout |
| Dual-boot bootloader (`EFIESP` + `XBOOTLDR`) | **done** | `systemd-boot` on `EFIESP` (default LineageOS via `cityman-kexec` from `XBOOTLDR`, Vol keys select Linux shell or stock Windows 10 Mobile); PMIC watchdog guards every kexec jump (`#46`) and low-battery guard (`< 25 %`) stays in shell (`#45`) |
| Mainline Linux (`arm64`) + USB RNDIS shell | **done** | Linux 6.12 RAM-only shell (`172.16.43.1/24`, SuperSpeed via MSM8994 QMP USB3 PHY + HD3SS460 lane switch, 56 MB/s); USB 2.0 D+/D- path is dead on this unit |
| Display (1440×2560 AMOLED, MDP5/DSI) & Glance AOD | **works (Linux + LineageOS, #9, #49)** | Dual-DSI command-mode Samsung AMOLED (`1440×2560 @ 60 Hz`, 20 nm DSI PLL `0020`, panel `0021`, MDP5 split display `0022`, TZ `MDSS_GDSC` restore `0024`, `pp done` race fix `0048`). Live **Settings → Display → Screen resolution** (`1440×2560` @ 560 dpi ↔ `1080×1920` @ 420 dpi, hardware MDP5 plane scaling, `0` client composition frames). **Glance Always-On Display (`#49`)** uses W10M's exact DCS `39`/`53 26` + PMI8994 LAB/IBB Glance state (`0045`–`0046`), holding the panel lit across real `s2idle` suspend (~58 mA savings vs normal doze) |
| Touch & Single-Tap-to-Wake | **works (Linux + LineageOS, #10)** | Synaptics S3708AR (`rmi4_i2c`, F01/F12, 1440×2560). Patch `0204` adds F12 wake gestures (`single`/`double`) with wake-enabled GPIO 77 IRQ in `s2idle`, LineageOS **Tap to wake** toggle, and APDS-9930 proximity pocket guard (~23 ms block) |
| Keys & vibration (haptics) | **works (Linux + LineageOS, #10)** | All 5 keys + front/back Hall sensors (`cityman-keys.dtsi`); PMI8994 ERM haptics (`qcom-pmi8994-haptics`, `0202`, `cityman-haptics.dtsi`) wired into Android Vibrator HAL |
| GPU (Adreno 430, Freedreno/Mesa) | **works (Linux + LineageOS, #9)** | Mainline `msm` + Mesa `freedreno` (`FD430`, GLES 3.1), 1.5 MiB OCMEM GMEM (`0025`–`0028`, `0033`), isolated GPU/MDSS SMMUs (`0035`–`0036`, `0044` 250 ms SMMU autosuspend), `27–628 MHz` W10M OPP devfreq + VDD_GFX corner scaling, shmem THP, and Power HAL 388 MHz touch boost. Settings/Drawer/Recents run ~59 fps at native 1440p (`docs/performance.md`) |
| Video decode & encode (Qualcomm Venus) | **works (Linux + LineageOS, #42)** | Mainline `qcom-venus` (`0600`–`0604`) with unmodified W10M `qcvss8994.mbn` + Android `v4l2_codec2` (`0001`–`0004`, `c2.v4l2.{avc,hevc,vp8}.decoder` & `c2.v4l2.{avc,vp8}.encoder`). Decodes 1080p60 H.264/HEVC, 720p30 VP8, and live YouTube streams at `0.0 %` video SW CPU with zero overload warnings (patch `0004` fixes `ui::Size()` `-1×-1 → 4096×4096` initial clock slam and caps input CMA to 16 MiB) and encodes 1080p30 camera video & `1214×2160` screen recordings in hardware |
| Wi-Fi & Bluetooth (QCA6174) | **works (Linux + LineageOS, #12)** | Wi-Fi over PCIe1 (`0100`–`0103`, `ath10k_pci` + `bdwlan30.bin`, ~285 Mbit/s 802.11ac in Android, `cityman-wlan.sh` 30 s `WLAN_EN` cold-off guard). Bluetooth on UART8 (`hci_uart` QCA ROM 3.2 + `cityman-btaddr` stable public BD address) |
| USB-C charging & Fuel Gauge (PMI8994) | **works (Linux + LineageOS, #11, #51)** | Read-only PMI8994 FG + charger telemetry (`0203`) wired to Android Health HAL. Owner-approved `chg_icl.ko` + `cityman-chg-watch.sh` runs 1200 mA USB ICL on CDP/DCP and Microsoft's exact UEFI ChargerApp JEITA bands (`t3` 2000 mA / 4350 mV at 10–45 °C, `t4` 950 mA / 4240 mV at 45–50 °C, 2 °C hysteresis, automatic recovery from warm-reboot depressed `VFLOAT_CFG`) |
| Audio (ADSP / TAS2553 / SLIMbus WCD9330) | **works (Linux + LineageOS, #14)** | Rear loudspeaker (TI TAS2553 on `QUAT_MI2S_RX` with W10M `HPAM` battery-tracking limiter & Class-G APT `0409`, PGA gain safety-capped at `8`), earpiece (`EAR`), 3.5 mm headphones (`HPHL`/`HPHR`), internal HAAC MEMS mics (`DMIC1..4`), and 3.5 mm headset mic (`ADC2`) via ADSP QDSP6 + SLIMbus register mode (`0400`), custom WCD9330 driver (`0407`) with W10M-calibrated TLMM GPIO 72 `INTR1` NC jack + SAR ADC plug/5-button MBHC, and ALSA UCM2 (`HiFi.conf`, `xruns=0`, W10M ACDB gain calibration) |
| Sensors (IMU, mag, ALS/prox, barometer) | **works (Linux + LineageOS, #13)** | All 6 sensors live via mainline IIO Sensors HAL: ICM-20630 (`0200`, mount-matrix + writable offsets), AK09912 mag (`MROT` mount-matrix), ZPA2326 barometer, and APDS-9930 prox/ALS (`0205` 64-bit lux + Lumia 950 XL cover-glass `GA=11.2003` + calibrated Adaptive Brightness curve) |
| NFC (PN547) | **works (Linux + LineageOS, #15)** | PN547 on I2C6 `0x28` with PMIC `BB_CLK2` (`0201`), `pn54x_i2c` + AIDL `INfc` V1 wrapper around `nfc_nci_nxp` (`hardware/nxp/nfc/0001`), stock W10M clock config `A003=0x11` |
| Cameras (20 MP PureView + OIS/AF + 1080p Video + Flash) | **rear 20 MP + VFE 4.6 HW ISP + OIS/AF + 1080p30 video + flash work (Linux + LineageOS, #16, #17)** | Rear 20 MP Sony IMX230 (`ccs`, `0805`/`0807`, lanes `<3 2 4 0>`) + ROHM `BU242xx` OIS/AF (`0806`, factory 12-bit NVM range `500..1550`, video panning OIS `0x0521=0x06`, scene-gated CDAF) + Hill triple-LED flash/torch (`0300`, flash-lit 20 MP AE metering) through mainline `qcom-camss` (`0800`–`0804`) **VFE 4.6 hardware PIX ISP** (full 10-bit front-end `0x088=0x3000`, W10M `LINEARIZATION` BLC, 17×13 Carl Zeiss `MESH_ROLLOFF` LSC from `0AEACA05.dcc`, live Planckian AWB/CCM, exact W10M scaler `N/M`, W10M IEC-sRGB gamma). Streams zero-copy `V4L2_MEMORY_DMABUF` `1280×960` Photo (`31.71 fps`, `0.00 ms` copy, `7.3–8.0 %` HAL CPU) and native `1920×1080` Full HD 1080p30 Video (`31.7 fps`, HW Venus H.264 + stereo HAAC) plus on-demand native **20 MP (`5344×4016` → `4008×5344`) PureView JPEG stills** in `~1.42–1.56 s` via pure-NEON 4-thread demosaic/enhance. Front 5 MP sensor has a hardware fault (fails in stock W10M too) |
| Windows Hello Iris NIR Camera & Biometrics (`CAMT` / `FLHT`) | **works (Linux + LineageOS)** | Dedicated `siiri-ir` V4L2 driver (`0808`, model ID `0x0861` on CCI0 `0x36`, 87 MSR + 30 mode writes from W10M `0C086101.dcc`) streaming `1920×1088` `Y10P` @ 29.9 fps over CSIPHY2 2+1 combo mode (`0804`, clock lane 3, data lane 4) → CSID3 (`0802`) → ISPIF3 → `VFE1_RDI0` (zero conflict with rear IMX230 on `VFE0`). Eye-safety-hardened PMI8994 850 nm IR illuminator (`0809`, `0xD300`, `<= 287.5 mA`, `220 ms` HW safety timer, `1800 ms` kernel cutoff, `2000 ms` mandatory cooldown) + front indicator LED (`leds-qcom-lpg`). Wired into Android's **AIDL `IFace` V5 Biometric HAL** (`android.hardware.biometrics.face-service.cityman`, `FaceSensorType::IR`, `BIOMETRIC_WEAK`, live NIR enrollment preview, IR-ON/OFF anti-spoof differential check) |
| Modem & Hardware GPS/GNSS (MSM8994 MSS) | **GNSS works in LineageOS; MSS RAM-only (#18)** | Crash-loop-guarded `cityman-modem.sh` boots MSS (`0505`, `cityman-modem.dtsi` with dedicated `mss_mba_mem` at `0x0e800000`, zero Venus overlap) using strictly read-only RAM copies of `MODEM_FS*` via `cityman-rmtfs` in tmpfs `/dev/efs` and sets DMS `lowpower` (RF off, GNSS active without SIM). Standalone pure-C++ AIDL `IGnss` V3 HAL (`android.hardware.gnss-service.cityman`) talks `QMI_LOC` v2 (`service 16`) over `AF_QIPCRTR` (GPS/GLONASS/BeiDou/Galileo/QZSS/SBAS, UTC time injection). Cellular `IRadio` V4 blueprint in [docs/cellular-blueprint.md](docs/cellular-blueprint.md) |
| CPU frequency scaling, interconnect & thermal | **done (Linux + LineageOS, #19, #41)** | A53 384–1555.2 MHz / A57 384–1958.4 MHz (capped at 1536 MHz in Android for aging battery UVLO `#37`), per-chip QFPROM CPR open-loop voltages with W10M `QCpep8994.sys` per-frequency linear interpolation (`0049`: `890..1080 mV` A53, `830..1125 mV` A57), `rt_uclamp=256` / `sugov=4000 us` tuning, TSENS throttling (`0011`, 80/90 °C), EAS energy model, and `qnoc-msm8994` 6-NoC interconnect scaling (`0700`–`0702`, saves ~130–141 mA at idle) |
| Suspend (`s2idle`) | **works (Linux + LineageOS, #36, #48, #49)** | Verified live in both shell and LineageOS (`0504` USB30 GDSC, `0506` FunctionFS `ffs->mutex` deadlock fix, `0043` PMIC watchdog stop in suspend, `0046` Glance AOD hold across suspend, `cityman-usb-heal.sh` host wakelock + auto-recovery). A57 core power collapse stays disabled (A57 sleeps in retention) |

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
