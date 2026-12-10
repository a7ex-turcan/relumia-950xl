# Day-1 Bring-Up Runbook: Lumia 950 XL (`cityman`)

Execute these steps **in order** once the phone arrives. Log every step (timestamp, tool, file SHA-256, observation) in [docs/log.md](log.md). **Do not write anything to the phone's storage until Step 2 is complete, and do not modify partitions until Step 4's full backup is SHA-256 verified.**

---

## Step 0 — Host Prep (No Phone Writes)

1. Create the local Python venv (if not already present):
   ```powershell
   python -m venv .venv
   .venv\Scripts\python -m pip install comtypes opencv-python-headless
   ```
2. Point the desk webcam at the phone and take one sanity frame:
   ```powershell
   .venv\Scripts\python tools\cam.py day1-desk-check
   ```
   Verify framing and focus (`captures/day1-desk-check.jpg`, gitignored).
3. Copy our already-built patched **WPinternals 3.0** (`../relumia/vendor/wpinternals-3.0-build/` → `vendor/wpinternals-3.0-build/`, see [docs/wpinternals-3.0-from-source.md](wpinternals-3.0-from-source.md)) and portable `platform-tools` (`../relumia/vendor/platform-tools/` → `vendor/platform-tools/`) into `vendor/` (gitignored) so you don't have to rebuild or redownload them.
4. Verify free disk space on `D:` (need at least ~45 GB free for the 32 GB raw eMMC dump + stock FFU + extracted dumps; ~200+ GB later for LineageOS `arm64`).

---

## Step 1 — Read-Only Phone Identification (Zero Writes)

1. Boot the phone into stock Windows 10 Mobile and connect it to a **rear motherboard USB port** with a reliable data cable (USB-C).
2. Read MTP properties (no admin prompt, never reads serial):
   ```powershell
   .venv\Scripts\python tools\mtp_info.py
   ```
   Record model, OS/firmware version, and battery level in [docs/phone.md](phone.md) and [docs/log.md](log.md).
3. Check USB enumeration (strip serial/instance ID in the command itself so it never hits a file):
   ```powershell
   Get-PnpDevice -PresentOnly | Where-Object { $_.FriendlyName -match 'Lumia|Windows Phone|WinUSB' } | Select-Object Class, Status, FriendlyName
   ```
4. Read exact variant (`RM-1085` or `RM-1116`), product code, firmware revision, SecureBoot status, and GPT layout using WPinternals (`-ShowPhoneInfo`, `-ReadGPT`, `-BackupGPT` — read-only; ask owner before UAC elevation).
   - Keep raw outputs in `dumps/wpinternals/` (gitignored).
   - Record non-identifying metadata (RM variant, product code, firmware version, partition table) in [docs/phone.md](phone.md) — **omit IMEI, serial number, root key hash, and USB instance ID**.

---

## Step 2 — Secure Stock Recovery Files

Before any unlock attempt:
1. Download the exact **stock FFU** matching this phone's `RM` variant and product code into `firmware/` (gitignored). Verify file size and SHA-256.
2. Download the matching MSM8994 **emergency loaders** (`.ede` / `.edp`) into `firmware/emergency/` (gitignored).
3. Register the FFU in WPinternals (`-AddFFU`) and confirm [docs/recovery-ffu.md](recovery-ffu.md) has the exact file names and SHA-256 prefixes ready if anything ever soft-bricks.

---

## Step 3 — Unlock the Spec-B Bootloader

1. Check battery level first (prefer ≥ 50% charged before unlocking).
2. Unlock with our **patched WPinternals 3.0** (`vendor/wpinternals-3.0-build/WPinternals.exe`, see [docs/wpinternals-3.0-from-source.md](wpinternals-3.0-from-source.md) — elevated via `Start-Process -Verb RunAs -Wait` with owner approval; read progress from `C:\ProgramData\WPInternals\WPInternals.log`; never auto-kill an active flash/unlock write). Do not waste time on WPinternals 2.9.2 for Spec-B unlock.
3. Verify via `-ShowPhoneInfo` that UEFI Secure Boot is disabled and Mass Storage Mode works.
4. Confirm stock Windows 10 Mobile still boots cleanly.

---

## Step 4 — Full Raw eMMC Backup + ACPI & Windows 10 Mobile Extraction

**Mandatory before installing any custom bootloader or modifying partitions.**

1. Enter **UEFI Mass Storage Mode** and verify the raw physical disk appears as read-only target (`~29.1 GiB / 32 GB` eMMC).
2. Stream the entire raw eMMC to `backups/cityman-emmc-full-YYYY-MM-DD.img` (gitignored) and verify **both streaming and readback SHA-256** match bit-for-bit.
3. Validate Primary and Backup GPT CRC32 and extract standalone copies of device-unique partitions (`DPP`, `PLAT`, `MODEM_FS1`, `MODEM_FS2`, `MODEM_FSC`, `EFIESP`, primary/backup GPT) into `backups/unique-partitions/` (gitignored).
4. **Extract hardware ground truth into `dumps/` (gitignored):**
   - From `PLAT`: extract `DSDT` / `SSDT` ACPI tables and decompile with `iasl` into `dumps/acpi/`.
   - From `MainOS` (using `tools/windows/extract-mainos.ps1` with the unit's actual `MainOS` LBA & sector count from Step 1):
     - Registry hives: `Windows\System32\config\SYSTEM` and `Windows\System32\config\SOFTWARE` (inspect with `tools/windows/hive-key.py`).
     - List all driver/firmware files (`*.sys`, `*.dll`, `*.mbn`, `*.bin`, `*.dat`, `*.dfc`, `*.dcc`, `*.acdb`) into `dumps/w10m/all-driver-firmware-files.txt`.
5. Populate [docs/board.md](board.md) from the decompiled ACPI tables (`I2C`, `SPMI`, `SLIMbus`, `CCI`, `PEP0` regulator/GPIO/clock power tables) and Windows 10 Mobile driver list.

---

## Step 5 — Second-Stage Bootloader (`BootShim` / UEFI / `lk2nd`) & Fastboot

1. Back up the stock `EFIESP` `BCD` file into `backups/` before touching `EFIESP`.
2. Research and choose the cleanest `arm64` RAM-only boot path for `cityman` (`BootShim` + `lk2nd` fastboot vs LumiaWOA EDK2 UEFI + fastboot/EFI stub), keeping a boot key / menu option for:
   - Custom Linux / `fastboot`
   - Developer Menu (instant Mass Storage Mode)
   - Untouched stock Windows 10 Mobile (for safe charging & hardware reference)
3. Verify `fastboot devices` and `fastboot getvar all` live (with Google USB driver if needed — ask owner before installing any host driver).

---

## Step 6 — First RAM-Only Mainline Linux (`arm64`) Boot + USB RNDIS Shell

1. Pull or build a mainline `arm64` kernel targeting `qcom/msm8994-microsoft-cityman` (inside Docker, `--cpus=2 --memory=2g`) with:
   - `simpledrm` / `simple-framebuffer` console
   - USB gadget (`configfs` RNDIS with MS OS descriptors at `172.16.42.1/24`)
   - BusyBox `arm64` static initramfs + telnet shell (`nc -lk -p 23 -e /bin/sh`) + watchdog feeder
   - `panic=5 oops=panic` on the kernel command line
2. Boot purely from RAM (`fastboot boot`, zero eMMC writes).
3. Verify `<1 ms` ping to `172.16.42.1` and shell access via `.venv/Scripts/python tools/shell.py "uname -a"`.
4. Archive a sanitized first-boot `dmesg` in `docs/dmesg-first-boot.txt` (strip any serial/MAC/unique IDs) and begin filling the **Live** column of [docs/board.md](board.md).

---

## Step 7 — LineageOS (`arm64`) Bring-Up

1. Set up a memory-limited WSL2 build environment for LineageOS (`arm64` target, `mainline-common` + `device/microsoft/cityman`), keeping heavy builds one-at-a-time and checking host commit beforehand.
2. Partition/resize only after verifying free space & keeping `EFIESP` + W10M recovery intact (or test with a `super` partition layout).
3. Boot to home screen + touch + `adb shell`, then bring up Adreno 430 (`freedreno`), display, Wi-Fi/BT, sensors, audio, haptics, NFC, fuel gauge, cameras/flash, modem, and suspend — one verified piece at a time.
