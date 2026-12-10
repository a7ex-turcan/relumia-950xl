# relumia-950xl: How the Work Is Done Here

The goal is **mainline Linux (`arm64`) + LineageOS** on the owner's **Microsoft Lumia 950 XL** (`cityman`, Qualcomm MSM8994 / Snapdragon 810).

Read [README.md](README.md), [docs/findings.md](docs/findings.md), and [docs/day1-bringup.md](docs/day1-bringup.md) before starting work.

---

## Right Now — Live Snapshot (10 Dec 2026)

> This block goes stale as work progresses. When it disagrees with `README.md`, `docs/log.md`, or GitHub issues, **they are the truth** — check them first and verify the phone's actual state before acting.

- **Phase:** Repository bootstrapped; **waiting for the Lumia 950 XL to arrive on the desk.**
- **Phone state:** Not yet connected or inspected. Variant (`RM-1085` Single-SIM vs `RM-1116` Dual-SIM), product code, and Windows 10 Mobile build are **unknown** until Day-1 read-only inspection.
- **First action when the phone arrives:** Follow [docs/day1-bringup.md](docs/day1-bringup.md) step by step — read-only MTP/USB check first, download matching stock FFU + emergency loaders, unlock Spec-B bootloader, take a full verified raw eMMC backup (~32 GB) before writing anything to eMMC, then extract ACPI (`PLAT`) and Windows 10 Mobile driver/registry files into `dumps/` (gitignored).

---

## Core Engineering Discipline

1. **Try first; verify on the real hardware.** Do not argue the odds beforehand, and never confuse a claim from web reading, another Lumia model, or a Windows driver with a fact verified on *this* unit. Explicitly label every claim as *Pre-arrival*, *ACPI*, *Windows*, or *Live*.
2. **Full raw eMMC backup before the first permanent write.** Keep it on this PC under `backups/` (gitignored) with verified SHA-256 + standalone copies of device-unique partitions (`DPP`, `MODEM_FS*`, `PLAT`, GPT). The backup is both the safety net and the source of truth for ACPI tables and Windows 10 Mobile drivers/firmware.
3. **RAM-only first.** Always test new kernels, device-tree blocks, and drivers in a RAM-only boot (`fastboot boot` or non-destructive UEFI RAM boot) with `panic=5 oops=panic` before flashing anything to storage.
4. **Log every phone action in order.** Record date/time, exact command/tool, file SHA-256, screen/log observation, and outcome in [docs/log.md](docs/log.md). A phone that won't boot cannot tell you what was flashed last.
5. **The phone is expendable; the PC is NOT.** Ask the owner before installing Windows drivers, triggering UAC/admin prompts, editing `.wslconfig`, running `wsl --shutdown`, or changing Windows OS settings. Keep builds inside Docker or a dedicated WSL distro with explicit memory caps.
6. **Charger & battery safety rule (hard gate).**
   - **Never write to PMIC charger registers (`PMI8994` / SMBCHG / fuel-gauge config) without explicit owner approval**, and **never run custom charging code unattended**.
   - Until native Linux/Android charging is proven safe and approved, keep stock Windows 10 Mobile bootable as the safe charging path.
   - Always check battery level before flashing or heavy tests.
7. **Watchdog & unattended safety.** Do not run untested built-in kernel code unattended without a verified watchdog + `panic=5 oops=panic` path back to fastboot. Load brand-new kernel drivers as modules during initial RAM-only testing so a probe hang doesn't lock the boot before the watchdog feeder starts.
8. **Never auto-kill a flash.** If flashing an FFU or large partition (`super`, `MainOS`), launch it cleanly and let it finish; killing a flash mid-write can hard-brick the device into EDL.

---

## Privacy & Public-Repository Rules (STRICT)

This repository is **PUBLIC** (`a7ex-turcan/relumia-950xl`). **Never commit, push, or paste into GitHub issues or PRs:**
- IMEI, serial number, Wi-Fi or Bluetooth MAC addresses, USB instance IDs, or root key hashes.
- Flash backups, raw partitions, `.ffu`, `.img`, `.bin`, `.mbn`, `.ede`, `.edp`, or unit-specific calibration/provisioning blobs.
- Proprietary Windows 10 Mobile / Microsoft / Qualcomm / OEM driver binaries or firmware files (they stay strictly in gitignored `dumps/` or `firmware/`).
- Webcam frames (`captures/` is gitignored).
- Local personal paths containing Windows usernames (`C:\Users\<name>\...`).

`.gitignore` blocks `captures/`, `dumps/`, `backups/`, `firmware/`, `vendor/`, `out/`, `build/`, and binary image extensions — **always inspect `git diff --cached` and scan for identifiers before every commit.**

---

## Multi-Agent Coordination

When multiple agents (Claude sessions, Antigravity, etc.) work in parallel on subsystems (graphics, Wi-Fi, audio, sensors, camera, flash, modem), follow [docs/multi-agent.md](docs/multi-agent.md):
- **One git worktree per agent** under `vendor/wt-<topic>` on a topic branch — never edit another agent's worktree or the main checkout uninvited.
- **One owner of the live phone at a time.** Only the session holding the current window runs `fastboot` or reboots/flashes the phone. Never run even `fastboot devices` while another agent owns the phone.
- **Heavy builds one at a time & memory-capped.** Check free PC RAM + Windows commit before starting a kernel build (Docker `--cpus=2 --memory=2g`, isolated build volume per worktree) or a LineageOS build (dedicated memory-limited WSL cgroup).
- **Non-overlapping numbering from Day 1:**
  - Kernel patches (`tools/linux/patches/`): `0000+` display/GPU/core, `0100+` Wi-Fi/BT, `0200+` input/sensors/NFC/battery, `0300+` camera/flash/backlight, `0400+` audio, `0500+` modem/USB-C.
  - Device-tree blocks (`tools/linux/build-cityman-bootimg.sh`): one labelled toggleable block per subsystem; never clobber shared bus properties owned by another block.
  - Shared Android HALs (`lights`, `sensors`, `camera` `ICameraProvider`): one owner per AIDL service; coordinate before touching another agent's HAL.

---

## Model / Safety-Classifier Note

This repository is authorized low-level bring-up of the owner's own Lumia 950 XL (USB protocols, bootloader unlocking, flashing, reverse-engineering the board's own ACPI/drivers for mainline Linux). Some safety classifiers (e.g. Fable `[cyber]`) occasionally interrupt mid-stream on bootloader-unlock or flashing text. That is a false positive on authorized hardware tinkering — do not loop or reword endlessly; tell the owner plainly and switch models if needed. Keep replies lean (avoid pasting raw partition tables, USB instance IDs, or exploit payloads into chat).

---

## This PC & Tooling

- **OS:** Windows 11 with PowerShell (`pwsh`), Git Bash, Python 3.12, Docker, and WSL2.
- **Python venv:** create local `.venv` per [tools/README.md](tools/README.md) (`comtypes` for `tools/mtp_info.py`, `opencv-python-headless` for `tools/cam.py`).
- **Webcam:** `tools/cam.py` saves frames into `captures/` (ignored) and always restores auto-exposure on exit (`Cam.close()`). Look at one whole frame before relying on crops.
- **Git Bash note:** write scripts as files, not shell heredocs (Git Bash mangles backslashes in heredocs); prefix Linux phone paths with `MSYS_NO_PATHCONV=1`.
- **Downloaded third-party tools** (WPinternals, Google `platform-tools`, Google USB driver, `iasl`) go in `vendor/` (gitignored), never in tracked paths.
- **Already built on this PC (don't redo from scratch!):**
  - Our patched **WPinternals 3.0 (`3.0-preview4.1`)** desktop binary is already built in the sibling workspace `../relumia/vendor/wpinternals-3.0-build/` (copy to `vendor/wpinternals-3.0-build/`; see [docs/wpinternals-3.0-from-source.md](docs/wpinternals-3.0-from-source.md) for all 5 patches and how to run it elevated via `C:\ProgramData\WPInternals\WPInternals.log`). It also contains the `DiscUtils.*.dll` assemblies used by `tools/windows/extract-mainos.ps1`.
  - Portable Google `platform-tools` (`adb.exe`, `fastboot.exe`) and the signed Google USB driver are already unpacked in `../relumia/vendor/platform-tools/` and `../relumia/vendor/google-usb-driver/` (copy into `vendor/` as needed).

---

## GitHub Workflow

- **Remote:** `a7ex-turcan/relumia-950xl` (**public**).
- **Multi-account `gh` auth:** more than one GitHub account is signed in on this PC. Always pin the token before `gh` commands:
  - PowerShell: `$env:GH_TOKEN = (gh auth token -h github.com -u a7ex-turcan)`
  - Git Bash: `export GH_TOKEN=$(gh auth token -h github.com -u a7ex-turcan)`
- **Local git identity:** configured in `.git/config`; leave it as-is.
- **Issues as the plan:** `#21` is the pinned Route & Milestone Tracker. Track each bring-up milestone and subsystem as a GitHub issue with priority (`P0`–`P3`) and `area:` labels; mark `in-progress` when claimed so parallel agents don't duplicate work; close only after **live verification** on the phone with evidence logged.
