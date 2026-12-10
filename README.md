# relumia-950xl

Mainline Linux + LineageOS (`arm64`) on a **Microsoft Lumia 950 XL** (`cityman`, Qualcomm MSM8994 / Snapdragon 810).

The Lumia 950 XL shipped in late 2015 with Windows 10 Mobile and never had official Android. This repository is the attempt to bring up **mainline Linux (`arm64`)** and **LineageOS** on it from scratch — reading the phone's own ACPI tables and Windows 10 Mobile driver/firmware dumps as ground truth, writing or fixing whatever kernel drivers, device-tree nodes, and Android HALs are missing.

Sibling to our Lumia 830 (`tesla`, 32-bit MSM8926) bring-up, kept in its own repository because the 950 XL is a completely different 64-bit platform (MSM8994 + PM8994 + PMI8994, 3 GB RAM, 32 GB eMMC, USB-C, 1440×2560 AMOLED, Adreno 430) and keeping one repo per physical phone prevents cross-device mistakes.

> **Repository visibility:** This repository is **public**. Never commit serial numbers, IMEIs, Wi-Fi/Bluetooth MAC addresses, USB instance IDs, root key hashes, flash backups, partition images, webcam frames, or proprietary Windows/Qualcomm/OEM binaries.

---

## Where It Stands

**Status (10 Dec 2026): Repository initialized — waiting for the Lumia 950 XL to arrive on the desk.** Track progress and claim work via the pinned Route & Milestone Tracker ([#21](https://github.com/a7ex-turcan/relumia-950xl/issues/21)).

Nothing has been read from or written to the phone yet. All hardware claims in [docs/findings.md](docs/findings.md) are pre-arrival reading only and must be verified against the actual unit's MTP/UEFI/ACPI/Windows 10 Mobile dump on Day 1 ([docs/day1-bringup.md](docs/day1-bringup.md)).

### Hardware status under mainline Linux / LineageOS

| Subsystem | Status | Notes |
|---|---|---|
| Bootloader unlock (Spec-B) | not started | Step 2 — WPinternals |
| Full eMMC backup (32 GB) | not started | Step 3 — mandatory before any write |
| Second-stage bootloader / fastboot | not started | Step 4 — BootShim / LumiaWOA UEFI / lk2nd |
| Mainline Linux (`arm64`) + USB RNDIS shell | not started | Step 5 — `qcom/msm8994-microsoft-cityman` |
| Display (1440×2560 AMOLED, MDP5/DSI) | not started | `simpledrm` first, real DSI/AMOLED later |
| Touch | not started | Verify IC & startup delay from ACPI/W10M |
| Keys & vibration | not started | Power, Vol Up/Down, two-stage camera key, haptics |
| GPU (Adreno 430, Freedreno/Mesa) | not started | 64-bit `arm64`, 3 GB RAM |
| Wi-Fi & Bluetooth | not started | Verify chip (QCA6174 / WCN) from ACPI/W10M |
| USB-C & charging (PMI8994) | not started | **Safety gate:** no charger writes without owner OK |
| Fuel gauge / battery level | not started | Read-only BMS / FG first |
| Audio (SLIMbus / WCD9330) | not started | Verify codec & routing from ACPI/W10M |
| Sensors (IMU, mag, ALS/prox, barometer) | not started | Verify buses/IDs from ACPI/W10M |
| NFC | not started | Verify chip/bus from ACPI/W10M |
| Cameras (20 MP PureView + front + triple-LED flash) | not started | CCI / CAMSS / flash controller |
| Modem & GPS (MSM8994 MSS) | not started | Verify firmware/MBN from MainOS |
| Suspend (`s2idle`) | not started | Test under plain Linux first, then Android |

---

## The Route

Each step is verified on the real phone before building on top of it:

1. **Know the phone (read-only).** Identify exact variant (`RM-1085` Single-SIM vs `RM-1116` Dual-SIM), product code, Windows 10 Mobile build, firmware revision, and battery level via MTP/USB before writing a single byte.
2. **Secure stock recovery files.** Download & verify the exact stock FFU and emergency loaders (`.ede`/`.edp`) for this unit's variant into `firmware/` (gitignored).
3. **Unlock the Spec-B bootloader** with WPinternals.
4. **Full raw eMMC backup** (~32 GB) + standalone device-unique partitions (`DPP`, `MODEM_FS*`, `PLAT`, GPT) into `backups/` (gitignored), verified by streaming + readback SHA-256. Extract ACPI tables (`DSDT`/`SSDT`) and Windows 10 Mobile driver/registry inventory into `dumps/` (gitignored) to populate [docs/board.md](docs/board.md).
5. **Second-stage boot + `fastboot` / RAM-only boot loop** (BootShim + UEFI / `lk2nd` on `EFIESP`, leaving stock Windows 10 Mobile bootable for recovery and safe charging).
6. **Mainline Linux (`arm64`) with USB networking (`172.16.42.1`)** booted purely from RAM — the fast feedback loop for hardware probing and driver development.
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
| [docs/log.md](docs/log.md) | Chronological log of everything done to the phone (tools, files, hashes, outcomes) |
| [docs/recovery-ffu.md](docs/recovery-ffu.md) | Stock FFU and Emergency Download (EDL) soft-brick recovery runbook |
| [docs/wpinternals-3.0-from-source.md](docs/wpinternals-3.0-from-source.md) | Prebuilt patched WPinternals 3.0 (`3.0-preview4.1`) location, 5 source patches, and safe CLI usage |
| [docs/multi-agent.md](docs/multi-agent.md) | Multi-agent worktree isolation, patch/DT numbering, RAM limits, and live-phone window handoff rules |
| [tools/README.md](tools/README.md) | Reusable host helpers (`mtp_info.py`, `cam.py`, `shell.py`, `push.py`, `pull.py`, Windows hive/MainOS extractors) |
