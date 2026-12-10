# The Phone's Log

Chronological record of everything read from or done to the Lumia 950 XL, newest last. One entry per action: date/time, exact tool/version, file name and SHA-256 prefix, screen/console observation, and outcome.

**Never in here:** IMEI, serial number, Wi-Fi/Bluetooth MAC addresses, USB instance ID, or root key hash. Where one was seen, write `"read, kept out"`.

---

## 10 Dec 2026

### Repository initialized (pre-arrival)

- Created dedicated repository `relumia-950xl` (`D:\Projects\relumia-950xl`, public remote `a7ex-turcan/relumia-950xl`) targeting mainline Linux (`arm64`) + LineageOS on a Microsoft Lumia 950 XL (`cityman`, MSM8994).
- Added agent instructions (`CLAUDE.md`, `AGENTS.md`), starter docs (`README.md`, `docs/findings.md`, `docs/day1-bringup.md`, `docs/board.md`, `docs/phone.md`, `docs/recovery-ffu.md`, `docs/multi-agent.md`), strict `.gitignore`, and reusable host/dump helpers (`tools/`).
- **Phone state:** not yet on the desk; zero reads or writes to hardware.

### 16:04–16:06 Step 0 host prep & Step 1 read-only MTP / USB inspection

- Created local `.venv` (`comtypes`, `opencv-python-headless`) and staged `vendor/platform-tools/`, `vendor/google-usb-driver/`, and `vendor/wpinternals-3.0-build/`. Verified ~106.8 GiB free on `D:`.
- USB PnP (non-identifying): `VID_045E&PID_0A00` — **Lumia 950 XL Dual SIM (`RM-1116`)** (1 MTP + 3 WinUSB interfaces, all OK). Instance ID: read, kept out.
- `tools/mtp_info.py` (read-only, no elevation):
  - Manufacturer `Microsoft`, Model `Lumia 950 XL Dual SIM`, Protocol `MTP: 1.00`.
  - Windows 10 Mobile build (`firmware version`): **`10.0.15254.0`**.
  - Battery: **`91%`**, power source `0` (battery). Serial number: not read.

### 16:09–16:17 Dual-Lumia coexistence catch & `VID_045E`-pinned WPinternals read-only inspection

- First elevated run of unpinned WPinternals 3.0 `-ShowPhoneInfo` cleanly read the 950 XL (`VID_045E&PID_0A02`, `01078.00053.16236.35000`, Flash app `2.75`, protocol `2.41`, SecureBoot Enabled, JTAG Disabled; root key hash read, kept out). When `-BackupGPT` rebooted the 950 XL out of Flash mode, WPinternals latched onto the co-attached Nokia Lumia 830 (`VID_0421&PID_0714`) and read the 830's GPT instead (read-only; zero writes to either phone; wrong-device `gpt.xml` deleted immediately).
- Built an isolated `relumia-950xl` WPinternals 3.0 (`vendor/wpinternals-src` → `vendor/wpinternals-3.0-build`, version `3.0.9840.29249`) strictly pinned to Microsoft **`VID_045E`** (ignoring `VID_0421` on arrival/removal), guarding Mass Storage to `> 20 GB`, using separate `WPInternals-950xl.log` / `WPInternals-950xl.config`, and logging non-identifying Normal + FlashApp fields (see [docs/wpinternals-3.0-from-source.md](wpinternals-3.0-from-source.md)).
- Re-ran `-ShowPhoneInfo` + `-BackupGPT` elevated with owner approval (`dumps/wpinternals/step1-950xl.log`, `dumps/wpinternals/gpt.xml`, gitignored). Every USB handoff stayed strictly on `VID_045E` (`0A00` → `0A02` FlashApp → `0A02` BootManager):
  - Normal NCSd: Operator `000-MD`, Model `RM-1116_15169`, Product Code **`059X523`**, SW Version **`01078.00053.16236.35018`**, HW Version `4031`.
  - FlashApp: Platform ID **`Microsoft.MSM8994.P6211.2.1`**, Firmware `01078.00053.16236.35000`, Flash app `2.75`, Flash protocol `2.41`, SecureBoot **Enabled** (Platform + UEFI), Flash app security **Enabled** (`RDC: Not found`, `Authenticated: False`), JTAG Disabled, root key hash read & kept out.
  - Storage: eMMC **`61,071,360` sectors** (`31,268,536,320` bytes / 29.12 GiB); microSD slot populated (`62,945,280` sectors / 30.01 GiB).
  - GPT: **38 stock partitions** saved to `dumps/wpinternals/gpt.xml` (`PLAT` `237568..253951`, `EFIESP` `253952..319487`, `MainOS` `344064..6119423`, `Data` `6127616..61071326`). Zero writes performed.

### 16:18–16:24 Step 2 recovery files secured & verified (PC-side, zero phone writes)

- Downloaded exact `RM-1116` emergency loaders from `download.lumiadb.com/RM-1116/RM-1116.zip` into `firmware/emergency/` (gitignored):
  - `RM-1116-emergency.zip`: `2,850,389` B, SHA-256 `9cc7651dcd0968816f1546db3895bf3587611ec7e34cefc36b1bb904006b1d73`.
  - `MPRG8994_fh.ede`: `283,688` B, SHA-256 `8732f78f1bec073a9290bd825e582e1692f1608ec622c0e3dadacefe441bcaca`.
  - `RM1116_fh.edp`: `4,979,200` B, SHA-256 `b09e371f84a553627050fc5dfe68ad4a3ad830e38cbc8b8a2a50c37829d65f96`.
- Downloaded exact matching `RM-1116` (`059X523` `VAR EURO A6 CV BLACK`) stock retail FFU from `download.lumiadb.com/RM-1116/RM1116_1078.0053.10586.13169.15169.034DAE_retail_prod_signed.ffu` into `firmware/` (gitignored):
  - `RM1116_1078.0053.10586.13169.15169.034DAE_retail_prod_signed.ffu`: `3,130,261,504` B (exact match to HTTP `Content-Length`), SHA-256 `8429a6db51bda5fc5cc8a4ca8b0229c28ac55e0463816e717f057a55ef313eb5`.
- Updated [docs/recovery-ffu.md](recovery-ffu.md) and [docs/phone.md](phone.md).

### 16:26–17:05 Step 3 Spec-B unlock attempts 1–2 (both cleanly rolled back; root causes isolated)

- Registered `MPRG8994_fh.ede` + `RM1116_fh.edp` (`-AddEmergency RM-1116`) and stock FFU (`-AddFFU`: `Microsoft.MSM8994.P6211`, FW `01078.00053.16236.35000`, OS `10.0.10586.318`) in isolated `WPInternals-950xl.config`.
- **Attempt 1 (16:26–16:37):**
  - `VID_045E`-pinned WPinternals 3.0 `-UnlockBootloader` succeeded on **Attempt 1 of 64** (`GapFill=0xC0000`, `AssumeImgInGap=True`, `AsyncBuf=True`) and disabled UEFI Secure Boot (`SecureBoot: Disabled`), then flashed Part 1 (`BACKUP_EFIESP` + unlocked half-`EFIESP`).
  - During Mass Storage prep, `GapFill=0xA0000` (`Attempt 4 of 64`) succeeded and cached the working profile in `WPInternals-950xl.config`, then triggered Mass Storage Mode — **blocked by Windows Device Encryption (BitLocker)** left enabled by the previous owner (ASCII BitLocker recovery screen after PCR7 change).
  - WPinternals automatically rolled back `GPT` + `UEFI_BS_NV` cleanly at `16:37:47` (`SecureBoot: Enabled`, phone booted back to stock W10M).
- **Pre-attempt-2 cleanup (16:38–17:00):**
  - Owner disabled **Device Encryption** in W10M Settings, removed the 32 GB microSD card, and moved the 950 XL to a rear motherboard USB port (`VID_045E&PID_0A00` OK, battery `83%`).
- **Attempt 2 (17:00–17:05):**
  - Cached profile disabled Secure Boot and flashed Part 1 cleanly; phone entered **Mass Storage Mode** (black screen, **no BitLocker!**) at `17:01:54` and `17:04:10`, **but** Windows reported `Unknown USB Device (Device Descriptor Request Failed)` (`VID_0000&PID_0002`) — classic AMD xHCI USB 3.x host controller issue with Lumia 950 XL UEFI Mass Storage Mode on this ASUS ProArt B650-CREATOR board.
  - WPinternals cleanly rolled back to stock locked W10M at `17:05:18` (`Custom flash succeeded!`, `SecureBoot: Enabled`). Next: move the 950 XL onto a USB 2.0 port/hub before Attempt 3. Lumia 830 remained completely untouched throughout.

### 17:45–18:03 Step 3 Spec-B bootloader unlock — **BOOTLOADER UNLOCKED** (`-UnlockBootloaderNoMSC`)

- Confirmed live USB link on rear motherboard USB-C (`AMD USB 3.10`, `Port 4`): `VID=045E PID=0A00`, `bcdUSB=0300`, negotiated `Speed=High(USB2-480M)`, battery `100%`. Front-panel USB-C (`AMD USB 3.20`) dropped BootManager handoff on Attempt 3 (`17:51`, zero writes, clean exit).
- Added `-UnlockBootloaderNoMSC` mode to our isolated `VID_045E`-pinned WPinternals 3.0 (`vendor/wpinternals-3.0-build`, `3.0.9840.32321`): runs the exact FlashApp Spec-B unlock sequence (`BACKUP_BS_NV` + patched `UEFI_BS_NV`, splits 32 MiB `EFIESP` into 16 MiB `BACKUP_EFIESP` preserving the untouched original 1709 `EFIESP` — verified only `10.26 MiB` used in stock FFU — plus 16 MiB unlocked `EFIESP` + `IS_UNLOCKED` sector 64) without invoking Microsoft's flaky UEFI `SBMSM` Mass Storage Mode.
- Ran `-UnlockBootloaderNoMSC` elevated on rear USB-C (`18:00:23` → `18:01:01`, 42 s, exit 0, `dumps/wpinternals/step3-nomsc.log`): **`Bootloader unlocked!`**.
- Verified independently via `-ShowPhoneInfo` + `-BackupGPT dumps/wpinternals/gpt-unlocked.xml` (`18:02:50`–`18:03:00`):
  - **`SecureBoot: Disabled (Platform Secure Boot: Enabled, UEFI Secure Boot: Disabled)`**, JTAG Disabled.
  - GPT confirmed **41 partitions** (`BACKUP_BS_NV` `94208..94719`, `UEFI_BS_NV` `94720..95231`, `BACKUP_EFIESP` `253952..286719`, `EFIESP` `286720..319487`, `IS_UNLOCKED` `64..64`; `DPP`, `MODEM_FS*`, `PLAT`, `MainOS`, `Data` 100% untouched).
  - Co-attached Lumia 830 (`VID_0421` / Android `VID_18D1`) remained completely untouched throughout.

### 18:06–18:14 Custom dual-boot `EFIESP` flashed via `LumiaV3CustomFlash` & stock W10M boot verified live

- First boot immediately after `-UnlockBootloaderNoMSC` entered spinning gears because the stock FFU `EFIESP` `BCD` had `{bootsequence}` pointing to `mobilestartup.efi` (`UpdateOS.wim`).
- Staged MSM8994 second-stage bootloader components from `Android4Lumia950/installer` into gitignored `vendor/cityman-boot-installer/` (`Stage2.efi` SHA-256 `80dc6e29…`, `bootshim.efi` `108b0701…`, `developermenu.efi` `107b5c16…`, `emmc_appsboot.mbn` `62fb8b73…`, `ui/*.bmpx`).
- Built verified 16 MiB FAT16 `EFIESP` image `dumps/wpinternals/efiesp-cityman-step5.bin` (`16,777,216` B, SHA-256 `8fb4a55db37d92b3bf15a306d4656e975857ecf3958a27be62fac21f46003485`, `4.55 MB` free) using `DiscUtils.BootConfig` + Docker `alpine:3.21` `mtools` (genuine VFAT LFNs):
  - Removed `{bootsequence}` so stock W10M boots directly without gears.
  - `{default}` = Windows Loader (`winload.efi`, `nointegritychecks=True`), `displaybootmenu=True`, `timeout=5`.
  - `custom:54000001` (**Volume Up**) = Boot Shim (`\Windows\System32\BOOT\bootshim.efi` → `Stage2.efi` → `emmc_appsboot.mbn` `lk2nd`).
  - `custom:54000002` (**Volume Down**) = Developer Menu (`\Windows\System32\BOOT\developermenu.efi` + `ui/*.bmpx`).
- Flashed ONLY `EFIESP` (`286720..319487`) via `VID_045E`-pinned WPinternals 3.0 `-FlashPartition EFIESP dumps\wpinternals\efiesp-cityman-step5.bin` (`18:13:08`, **0.82 s** via `LumiaV3CustomFlash`, exit 0). `BACKUP_EFIESP`, `DPP`, `PLAT`, `MODEM_FS*`, `MainOS`, and `Data` remain 100% untouched.
- **Verified live (`18:14:25`):**
  - Desk webcam (`captures/after-efiesp-w10m-booted.jpg`, gitignored; 950 XL right, co-attached Lumia 830 left) confirmed clean stock Windows 10 Mobile boot (no gears, no BitLocker, navigation bar active).
  - `tools/mtp_info.py`: `Lumia 950 XL Dual SIM`, Windows 10 Mobile **`10.0.15254.0`**, battery **`99%`**, `VID_045E&PID_0A00` OK. Co-attached Lumia 830 untouched.
