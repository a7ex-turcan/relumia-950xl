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

### 18:40–19:16 First RAM-only Linux boot attempts off `EFIESP` (BootShim → `UEFI.elf` → `systemd-boot` → Linux 6.12) — all blocked by `bootarm.efi`

*Reconstructed on 11 Dec from the Antigravity session transcript and `WPInternals-950xl.log`; only hash prefixes were recorded for the intermediate images, and only the last one (v3) survives on disk.*

- Built (Docker `relumia-950xl-builder`, `--cpus=2 --memory=2g`) mainline `arm64` Linux `6.12.121-cityman-day1`: `vmlinuz.efi` (EFI zboot, built-in static BusyBox initramfs, RNDIS on `172.16.43.1/24`, `qcom_wdt`, `panic=5 oops=panic`, no charger/FG drivers) + upstream `msm8994-msft-lumia-octagon-cityman.dtb` + `systemd-bootaa64.efi` + WOA-Project `Lumia950XLPkg` `UEFI.elf` + LumiaWOA `BootShim.efi`. Recipe: `tools/linux/` (uncommitted at the time).
- `EFIESP` images `efiesp-cityman-linux-day1.bin`, each flashed with `VID_045E`-pinned WPinternals `-FlashPartition EFIESP` (all exit 0, `LumiaV3CustomFlash`):
  - **18:47** v0 (`e96504cd…`): BootShim entry + `nointegritychecks`/`testsigning`. To make room, the image **dropped `mobilestartup.efi`, `ffuloader.efi`, `resetphone.efi`**. Boot menu showed, but Vol Down inside the menu fired the `customactions` hotkey.
  - **18:59** v1 (`8845eaf6…`): `customactions`/`processcustomactionsfirst` removed → menu navigates. Selecting BootShim → "a file that is signed incorrectly" error.
  - **19:03** v1 + `bootarm.efi` patched with WPinternals `SecureBootHack-V1` (`cd2c92e1…`): **UEFI refused the modified `bootarm.efi` — "Press any key to shut down" loop** (Platform Secure Boot still checks `bootarm.efi`).
  - **19:16** v2 (`04f70319…`): stock signed `bootarm.efi` restored; `nointegritychecks`+`testsigning` on `{bootmgr}`, `{globalsettings}`, `{bootloadersettings}` (so **Windows Loader inherited `testsigning`**); signed + unsigned BootShim entries. Phone left overnight.

## 11 Dec 2026

### 08:18–09:24 BootShim still rejected (`0xc0000428`); Developer Menu UEFI-variable operations; Windows starts crash-looping

- 08:18–08:24: v2 boot menu → both BootShim entries → silent sad face (graphical error UX via `{inherit}`).
- ~08:31–08:37: owner ran **Developer Menu → Advanced → UEFI Variable Service → "Delete SecureBoot Policy Variable"** (no on-screen result). Rationale (disassembly of `bootarm.efi` `10.0.10573.1000`): a `CurrentPolicy` with flag `0x2000` makes `bootarm.efi` enforce signatures even with UEFI Secure Boot disabled.
- **08:40** v3 (`de54e917b4e0dd4e2bd079fe02d0dba03a5a8ba91f747da06060fd1d06d2209e`): removed `SbcpFlightPolicy.p7b` and `{inherit}` on the BootShim entries, `{globalsettings}` `250000E0=0` (text errors). BootShim (signed and unsigned) → **`File: \EFI\BOOT\BootShim.efi` `Status: 0xc0000428`**.
- ~09:10–09:24: owner ran "Dump Boottime/Runtime Variables" and scrolled "Delete Selected Variables" (result not recorded).
- **~09:24: Windows Loader → blue `:(` crash.** First Windows attempt that is known to have failed. Per `WPInternals-950xl.log`, the phone was in **`Mode: Normal` (W10M running)** when the 18:47, 18:59 and 19:02 (10 Dec) flashes and the **08:39:42 (11 Dec) flash started**. So Windows booted under v0–v2, including **after** the 08:31–08:37 policy-variable delete.

### 09:46–09:54 Restored the known-good `EFIESP` — Windows still crash-loops → cause is outside `EFIESP`

- 09:46 camera: 950 XL on the blue `:(` screen, not on USB.
- **09:51:53** flashed `efiesp-cityman-step5.bin` (SHA-256 `8fb4a55db37d92b3bf15a306d4656e975857ecf3958a27be62fac21f46003485`, the image live-verified booting W10M at 18:14 on 10 Dec), `VID_045E`-pinned WPinternals `-FlashPartition EFIESP`, exit 0; `SecureBoot: Disabled (Platform: Enabled, UEFI: Disabled)` unchanged.
- **Live (09:52–09:54):** steady boot loop, ~56 s period: `Lumia BootMgr` (`PID_0A02`) on USB ~4 s → Windows Loader → blue `:(` ~45 s later → reboot. Windows never reaches `PID_0A00`.
- Conclusion: **the `EFIESP` contents are not the cause.** Something that survives an `EFIESP` reflash changed after 18:14 on 10 Dec. Suspects: UEFI variables (Developer Menu deletes), or `MainOS`/`Data` state written by a Windows boot under the v0–v3 BCDs (`testsigning` inherited). `BACKUP_EFIESP`, `BACKUP_BS_NV`, `DPP`, `PLAT`, `MODEM_FS*`, `MainOS` and `Data` have **not been written** by any tool. Co-attached Lumia 830 untouched.

### 09:59–10:05 Developer Menu USB Mass Storage on the front-panel USB-C — fails like the rear port

- Temporarily disabled volume automount on the PC (`mountvol /N`, owner-approved; restored with `mountvol /E` at 10:05) and armed an elevated raw-backup waiter (`dumps/msc/backup-950xl.ps1` → `tools/windows/raw-backup.py`, matches only a disk of exactly `31,268,536,320` B, sets it offline + read-only, two-pass SHA-256).
- Owner moved the USB-C-to-C cable to the **front-panel USB-C (`AMD USB 3.20` chipset controller)** and entered Developer Menu → USB Mass Storage Mode (phone screen: "USB Mass Storage").
- **Live:** `Unknown USB Device (Device Descriptor Request Failed)` (`VID_0000&PID_0002`) on `AMD USB 3.20`, same as the rear `AMD USB 3.10` port on 10 Dec. Owner confirms USB-A-to-C cables never enumerate the 950 XL on this PC in any mode; only USB-C-to-C works.
- Conclusion: **UEFI USB Mass Storage is not usable on this PC**, on either AMD xHCI controller. Zero writes to the phone in this step.

### 10:08–10:12 Reset `UEFI_BS_NV` to the WPinternals unlock image — Windows still fails; failure timed at ~5 s after hand-off

- WPinternals source confirms the Spec-B `SB` NV image "normally leads to endless-loops when the NV-variables are enumerated" and carries a loop-breaker hack. The Developer Menu variable dump at 09:10 never ended, so a broken `UEFI_BS_NV` was suspected.
- **10:09:10** flashed `UEFI_BS_NV` (`94720..95231`) with `dumps/wpinternals/sb-decompressed.bin`: byte-identical to the decompressed `WPinternals.SB` resource, SHA-256 `e0cd3600a9e1d4a014e0211797e3481e144f7183abe25eb6d13464869c8e10a2`, the same bytes the 18:00 unlock wrote. `VID_045E`-pinned `-FlashPartition UEFI_BS_NV`, owner-approved, rear USB-C, `Custom flash succeeded!`, exit 0. UEFI rebooted cleanly to BootMgr at 10:09:18.
- **Live:** unchanged ~57 s loop. Camera burst (blue-screen detector) + USB timeline: BootMgr on USB 10:11:13 → hand-off 10:11:21 → **blue `:(` at 10:11:26 (~5 s after hand-off)** → held until 10:12:00 → reset → BootMgr 10:12:10. The failure is early: either `winload.efi` refusing to load something, or an early kernel stop. It is not a late crash.
- `UEFI_BS_NV` is ruled out as the cause (it now holds exactly the image Windows booted from at 18:03/18:14 on 10 Dec).

### 10:14–10:16 Text error UX on the known-good `EFIESP` — no error text, still blue `:(` → Windows kernel stop, not a boot-manager refusal

- **10:14:58** flashed `efiesp-cityman-step5-texterr.bin` (SHA-256 `fba3901e28b31716bb0911338b2aeff2c059bba105013c019a02c67f0d0538dc`): `step5` with only `{globalsettings}` `250000E0` 1 → 0 (text boot errors, as v3 had for BootShim). Exit 0.
- **Live:** hand-off ~10:15:16 → blue `:(` at 10:15:21 → held to 10:15:55 → reset. **No `File:`/`Status:` text** → `bootarm.efi`/`winload.efi` report no error. This is an early **Windows kernel stop** (~5 s after hand-off; ~35 s on screen, presumably writing a dump).
- Evidence table (Windows result vs Windows Loader inheriting `testsigning`/`nointegritychecks` vs `SbcpFlightPolicy.p7b` present): v2 yes/present → **running 08:39:42 (after the policy delete)**; v3 yes/**removed** → `:(`; `step5` (+text) **no**/present → `:(`. Working hypothesis: Windows re-created the Secure Boot policy variable on its ~08:38 boot, and under that policy it needs both.

### 10:19–10:21 v2 boot configuration rebuilt → **Windows 10 Mobile boots again** (verified live)

- Built `efiesp-cityman-v2rebuild.bin` (SHA-256 `0a25d21c2aa66facf1f06fd9b80ab758ede203c0f9bd9a9f11c55f75e07b5a22`) from v3 (`de54e917…`) + stock `SbcpFlightPolicy.p7b` restored to `\EFI\Microsoft\boot\policies\` (SHA-256 `2ddaecc0…`, identical to the FFU copy) + `{globalsettings}` `250000E0` back to 1. So Windows Loader again inherits `testsigning=True`/`nointegritychecks=True` from `{bootloadersettings}`/`{globalsettings}`, as under v2.
- **10:19:48** flashed it (`VID_045E`-pinned `-FlashPartition EFIESP`, exit 0; owner pre-approved EFIESP-only flashes for this recovery).
- **Live:** BootMgr 10:19:57 → hand-off 10:20:04 → **no blue `:(`** (camera burst) → **`VID_045E&PID_0A00` (W10M, MI_00–03 OK) at 10:20:53**. `tools/mtp_info.py`: `Lumia 950 XL Dual SIM`, Windows 10 Mobile **`10.0.15254.0`**, battery **`98%`**. Camera: normal W10M UI (no-SIM notice). Safe charging path restored.
- **Hard rule for every future `EFIESP` image (until the cause is understood):** keep `testsigning`+`nointegritychecks` inheritable by Windows Loader **and** keep `SbcpFlightPolicy.p7b`. Each config missing either one kernel-stopped today.
- **Never** use Developer Menu → UEFI Variable Service delete options on this unit again: the 08:31–08:37 "Delete SecureBoot Policy Variable" is the only event that preceded the change in what Windows needs.
- Current `EFIESP` boot menu (10 s): `Windows Loader` (default), `Linux 6.12 (BootShim Signed)`, `Linux 6.12 (BootShim Unsigned)` (both still `0xc0000428`), `Developer Menu`. `BACKUP_EFIESP`, `BACKUP_BS_NV`, `DPP`, `PLAT`, `MODEM_FS*`, `MainOS`, `Data` never written. `UEFI_BS_NV` rewritten once (10:09) with the same bytes the unlock wrote. Co-attached Lumia 830 untouched.

### 10:30–10:48 Offline investigation + FFU extraction (NO phone contact)

**BootShim `0xc0000428` mechanism (confirmed in `dumps/wpinternals/bootarm-stock.efi`, offline):**
- `bootarm.efi` reads `CurrentPolicy` (GUID `77fa9abd-0359-4d32-bd60-28f4e78f784b`): UTF-16 name at `0x3edc`, GUID xref at `0x3f14`, with `SecureBoot`/`NOINTEGRITYCHECKS` strings adjacent. When the variable is present with data, policy is enforced **even with SecureBoot=0** → `nointegritychecks` ignored → unsigned/testsigned BootShim rejected (`STATUS_INVALID_IMAGE_HASH`). Per the agent's AML/asm trace, data size ≤ 1 byte makes the loader treat it as not-found and skip enforcement.
- `dumps/wpinternals/sb-decompressed.bin` (the SB image now in `UEFI_BS_NV`) contains **no `CurrentPolicy`** (only SecureBoot/Heathcliff74/CopyOfDeviceID, dual VSS bank at +0x10000). So resetting `UEFI_BS_NV` does not place one there; if the enforcing copy is in RPMB, the firmware falls through to RPMB and BootShim stays blocked.
- The 08:31–08:37 Developer Menu "Delete SecureBoot Policy Variable" returned **security violations** → `CurrentPolicy` is in protected/RPMB (authenticated) storage, not plain BS_NV. **Conclusion: the "reset `UEFI_BS_NV` then boot BootShim" idea would very likely fail; the ≤1-byte BS_NV shadow is also uncertain against an authenticated variable.** The Linux-boot gate is therefore a risky, test-cycle-expensive fight — deprioritized vs. offline progress.

**Mass storage is fully exhausted on this PC:** C-to-A gives charge-only/no-enum (phone-side USB-C), and the keyboard's USB-2 hub was already tried for UEFI Mass Storage with no effect. The eventual full raw backup must come from an EDL/Firehose read or a booted Linux — not mass storage. WPinternals' own Backup requires Mass Storage mode (`BackupViewModel` → `Lumia_MassStorage` + `ReadSectors`), and its `QualcommFirehose` only does the unlock handshake + `SendEdPayload` (no generic raw read) — an EDL dump would need a WPinternals read extension or an external EDL tool handling the Lumia signed-payload flow.

**Step-4 reframed into two sub-goals with different urgency:** (A) full raw backup = safety-net needed only before the first *permanent* write (all near-term work is RAM-only, so not blocking); (B) ACPI + W10M drivers for bring-up = **obtainable offline from the stock FFU now**.

**FFU extraction (offline, `vendor/wpinternals-3.0-build/WPinternals.exe -DumpFFU`, one UAC, no phone):** from `firmware/RM1116_1078.0053.10586…FFU` into gitignored `dumps/ffu-extract/`:
- `PLAT.bin` 8388608 B — ACPI partition. Carved `acpi/DSDT.aml` (184851 B, OEM QCOMM/MSM8994, checksum-valid) + `acpi/SSDT.aml` (4736 B, MMO/MSM8994, valid). Raw scan shows the Qualcomm `QCOM24xx` ACPI HID set; full device/GPIO/regulator map needs `iasl` (not yet in `vendor/`).
- `UEFI.bin` 2097152 B — stock UEFI firmware (variable driver here can settle the BS_NV-vs-RPMB storage/read-order question for `CurrentPolicy`, offline).
- `MainOS.bin` 2956984320 B — W10M system partition (driver/firmware blobs for Linux bring-up). This is build 10586 (1511); the live phone runs 15254 (1709), so it's a reference set, not the exact live drivers.
- Note: `-DumpFFU` fails if WPinternals' stdout is piped (`OpenConsole()`→`Console.WindowWidth` throws); invoke via `Start-Process -Wait -PassThru` with no redirection, like the flash scripts.

### 11:09–11:22 Clean BootShim test (BS_NV reset, policy removed) — NEGATIVE, Windows recovered

Approved bounded test of whether removing `CurrentPolicy` from `UEFI_BS_NV` lets BootShim load (basis: `CurrentPolicy` attrs=3 = NV+BootService, non-authenticated → *should* live in the ordinary BS_NV store, not RPMB; and the clean "reset then boot BootShim before Windows" sequence had never actually been run). EFIESP-only + BS_NV writes, no permanent-storage writes, auto-recoverable.

- **11:10:22** flashed `efiesp-cityman-linuxtest.bin` (SHA-256 `3a04ad09982a67b718feea5841b2c5b721789c7d679328d3468acfc818770e11`): = `v2rebuild` with BCD `{bootmgr}` default → BootShim Unsigned `{5533c826…}`, timeout 5 (Windows still in displayorder). Linux chain verified present (UEFI.elf, EFI/cityman/vmlinuz.efi+cityman.dtb, EFI/BOOT/BootShimU.efi, BOOTAA64.EFI). exit 0.
- Phone auto-booted BootShim with `CurrentPolicy` still present → **halted on a dense blue-text diagnostic dump** (steady 60 s, not the sad-face, not looping; no USB). Expected pre-reset failure.
- **11:16:05** flashed `UEFI_BS_NV` = `sb-decompressed.bin` (owner force-rebooted so WPinternals caught BootMgr; exit 0). Removes any `CurrentPolicy` from BS_NV.
- Phone auto-booted BootShim again → **same dense-text halt** (steady 90 s, **no `VID_1D6B` RNDIS, no USB at all**). **NEGATIVE: BS_NV reset did not unblock BootShim.**
- **11:21:31** recovered: re-flashed `efiesp-cityman-v2rebuild.bin` (Windows default). **W10M up 11:22:36** (`VID_045E&PID_0A00`), battery 99%. Safe charging path restored.

**Interpretation (uncertain — screen text unreadable from the desk camera):** either (a) the enforcing `CurrentPolicy` is in RPMB (read *after* BS_NV, so a BS_NV *absence* falls through to it), or (b) the dense dump is a different failure in the BootShim→UEFI.elf→Linux chain, not the `0xc0000428` hash block. **The reset test does NOT rule out the agent's ≤1-byte "shadow" idea** (a decoy `CurrentPolicy` of size ≤1 *present* in BS_NV, which — if BS_NV is read first — short-circuits before RPMB). Next: a **text-error diagnostic** EFIESP (`{globalsettings}` `250000E0`=0 + BootShim default) to read the exact failure before deciding between the shadow attempt and a chain fix.

### 11:25–11:27 BREAKTHROUGH — Linux actually BOOTS; the "dense dumps" were the Linux boot log, not errors

Owner photographed the screen clearly (desk cam couldn't resolve it). The dense blue text is **our mainline Linux boot log + `tools/linux/initramfs/init` output**, running. Readable lines:
- `SHELL: telnetd listening on 172.16.43.1:23`
- `READY! Connect: tools/shell.py (172.16.43.1:23)`
- `configfs-gadget cityman_gadget`, gadget MAC `02:95:0a:00:43:…`
- the init status loop at `~32.8 s` uptime, steady.

**So the entire "BootShim 0xc0000428 / CurrentPolicy" framing was wrong for the current EFIESP.** BootShim Unsigned → UEFI.elf → `vmlinuz.efi` + `cityman.dtb` → initramfs ALL work. Correcting the three earlier "halt/failure" observations today (pre-BS_NV-reset 11:11, post-reset 11:16, text-err 11:26): **all three were Linux booting**, misread as crash dumps because the desk camera couldn't resolve the text and no USB link appeared.

**Why it boots now when the agent logged `0xc0000428` on 10–11 Dec:** today's Windows recovery **restored `SbcpFlightPolicy.p7b`** (v3 had removed it). That flight-signing policy is evidently what lets the testsigned/unsigned BootShim load too — so fixing Windows also fixed the Linux loader. The `CurrentPolicy`/`UEFI_BS_NV` reset was a red herring; it was never the blocker. (Keep `SbcpFlightPolicy.p7b` in every EFIESP — already a hard rule.)

**The real and only blocker now: USB-C data link.** Init status line reads `udc … speed=UNKNOWN carrier=0` → the RNDIS gadget bound to dwc3 but the host never enumerated it (that's why no `VID_1D6B` ever appeared). dwc3 is correctly `dr_mode="peripheral"`, `maximum-speed="high-speed"` (base `msm8994.dtsi`), so the device side is fine. The gap is the **UC120** (Lattice iCE40 USB-C PD/mux FPGA, `uc120: ice5lp2k@0` in octagon.dtsi, "USB Face Up"): it must drive CC/connection detect + orientation + the USB data mux, and if unconfigured the data lines never reach the Type-C connector. Two `Failed to create device` lines in the log are likely the UC120/typec probe. **Next: UC120 USB-C bring-up** (check mainline 6.12 uc120/typec support vs the mainline4lumia driver; the device side needs no changes).

This also means a booted-Linux path to the eventual full eMMC backup is now realistic once USB (or SD) I/O works.

### 11:30–11:42 Read the full Linux boot log (camera focus=30) — root cause of the USB block found; Windows recovered

Owner readjusted the desk cam; added manual focus to `tools/cam.py` (`--focus 0..255`, autofocus off + restore on close). Focus **30** resolves the 950 XL screen sharply (scratchpad `focus-sweep.py` Laplacian sweep; peak 731 vs ~270 next). Full boot log transcribed (`captures/linux-log-f30.png`, rotated `log-ccw.png`):

**Confirmed GOOD:**
- `Kernel: 6.12.121-cityman-day1 aarch64`, watchdog feeder running.
- **eMMC fully enumerated as `/dev/mmcblk1`**: `HBG4a2 29.1 GiB`, `sectors=61071360` (= 31,268,536,320 B = the whole 32 GB), partitions **p1…p40**, plus `mmcblk1boot0/boot1/rpmb`. (SDHCI `mmc1` on `f9824900`, HS200, ADMA 64-bit.) The init script mislabels it "SD" because it expected eMMC at mmcblk0; the only block device present IS the eMMC. → **the Step-4 full raw backup is feasible from Linux once I/O works.**
- **microSD slot present and probing**: `mmc2` on `f98a4900`, card-detect GPIO ("Got CD GPIO"), no card inserted → a potential **USB-free backup sink** (dd eMMC → inserted microSD).

**The blocker — USB-C data link (`udc=not attached speed=UNKNOWN carrier=0`):** root cause is that mainline cityman USB-C is an explicit upstream TODO (octagon.dtsi):
- UC120 (Lattice iCE40 USB-C PD PHY): only a bare `lattice,ice40-fpga-mgr`, no PD driver.
- TI **HD3SS460** Type-C mux: no driver → orientation **hardcoded to "USB Face Up"** via pmi8994 gpio8/9/10 (POL low / AMSEL high / EN high).
- **`TODO: add VBUS GPIO 5`** — VBUS detection not wired.
dwc3 is `dr_mode="peripheral"`, no `phys`, no extcon/vbus. Gadget binds + pullup asserts, but with orientation fixed and no VBUS sense the host never enumerates.

**Secondary (not today's blocker):** `qcom_rpm_smd_regulator … devm_regulator_register() failed, ret=-517` (EPROBE_DEFER; driver present, likely a deferred supply) and `i2c_qup … tx channel not available` on 6 QUP controllers (BAM DMA present =y but channels unavailable → I2C likely falls back to PIO). Revisit for touch/sensors/charger later.

**Fix path:** (a) cheap hardware test first — **flip the USB-C plug 180°** at the phone during a Linux boot (orientation is hardcoded, so only one physical orientation may route data); (b) proper fix — wire VBUS (pmi8994 gpio5) via extcon-usb-gpio to dwc3 (and/or usb-role-switch forced device), rebuild DTB. USB 2.0 high-speed only (`maximum-speed="high-speed"`).

**Windows recovery:** first v2rebuild flash hit a WPinternals `NullReferenceException` in `GetFlashAppType()` (USB-arrival race) — killed the stuck instance, relaunched; caught BootMgr 11:39:47, flash exit 0, **W10M up 11:40:51 (MI_00–03)**. Safe charging path restored.

### 11:56–12:02 Diagnostic Linux boot (camera console) — USB-C blocker pinned to VBUS/session; orientation ruled out

Added a USB-C diagnostic dump + storage-ID fix to `tools/linux/initramfs/init`; rebuilt `vmlinuz.efi` incrementally in the Docker builder (`tools/linux/docker-build.sh`, committed — reconstructs the invocation and installs `hexdump`/bsdextrautils, which the image was missing → the EFI zboot `truncate` step had failed). Repacked a copy of the known-good Linux EFIESP with only `::/EFI/cityman/vmlinuz.efi` swapped (`dumps/wpinternals/efiesp-cityman-linuxdiag.bin`, sha `f7afef8f…`, `flash-linuxdiag.ps1`). Flashed from Windows (WPinternals self-reboots to flash — no force-reboot), phone auto-booted Linux. Read the screen at camera focus=30.

**Diagnostics (Live):**
- `udc=f9200000.usb state=not attached spd=UNKNOWN soft=Y` — soft_connect exists.
- `extcon:[] role:[] phy:[]` — **no extcon, no usb-role-switch, no USB PHY driver bound.**
- `dwc3 bound:[f9200000.usb] mode:[]`.
- `regs=90 reg_fail=0` — **90 regulators up, zero failures: the earlier `-517` was transient EPROBE_DEFER, NOT a blocker.**
- `after: state=not attached` — unbind/rebind UDC + soft_connect toggle did NOT make it attach.
- Storage line now correct: `mmcblk1: eMMC … parts=40`.
- **Plug-flip test (owner flipped the Type-C plug 180°): no enumeration, no change → orientation is NOT the issue** (USB-2 D+/D- aren't orientation-muxed; confirmed empirically).

**Conclusion:** dwc3 is bound but has no VBUS/session source → never enumerates. Matches the octagon.dtsi `TODO: add VBUS GPIO 5`. `dwc3/drd.c:336` shows the extcon path runs only when `dr_mode="otg"`, and `core.c:1949` reads an `extcon` phandle. Candidate fix: `extcon-usb-gpio` on pmi8994 gpio5 + `dr_mode="otg"` + `CONFIG_EXTCON_USB_GPIO`. Competing hypothesis: the HS PHY (`qcom,usb-hs-phy`, driver `phy-qcom-usb-hs.c`) isn't Linux-initialized (no DT phy node) — may also be needed. USB-2-only (`maximum-speed="high-speed"`).

**Backup paths now confirmed open (don't require USB-C):** eMMC readable at `/dev/mmcblk1` (full 31 GB, 40 parts) + working microSD slot (`mmc2`) → a RAM-Linux `dd eMMC→microSD` clone clears the mandatory Step-4 gate without USB; EDL (firehose) is the other no-USB-C route. Windows recovered after the diagnostic boot.

### 13:00–14:20 USB-C root cause = missing MSM8994 QUSB2 PHY (DT-only fix built) — then the USB *data link* to the phone died

**Correction to 11:56:** the "no VBUS/extcon → add pmi8994 gpio5 + `dr_mode=otg`" hypothesis was WRONG, and so was the "flip the plug" idea. Deep research (mainline source + linux-arm-msm list + Lumia downstream `Mainline4Lumia/msm-3.10` + this unit's ACPI) shows the real gap: **mainline 6.12 has no USB PHY for MSM8994 at all.** dwc3 binds but never drives the D+ pull-up because nothing powers the HS port. Confirmed unsolved upstream (Dybcio 2020 added dwc3 "without PHYs"; Vorel 2024 "none of msm899[24] has working USB"; Kozlowski 2026 "MSM8994 has QUSB2 PHY").

**Fix is device-tree-only** (`CONFIG_PHY_QCOM_QUSB2=y` already built):
- HS PHY = **QUSB2 @ `0xf9b39000`** (len 0x180), cross-confirmed vs downstream `qusb_phy_base` + ACPI DSDT. Compatible `qcom,msm8996-qusb2-phy` (no msm8994 entry upstream; 8996 cfg is correct per Kozlowski). Clocks `cfg_ahb`=GCC_USB_PHY_CFG_AHB2PHY_CLK + `ref`=`xo_board`; reset QUSB2_PHY_RESET (idx 0, off 0x04b8); supplies `vreg_l28a_1p0`/`vreg_l6a_1p8`/`vreg_l24a_3p075`. All verified in gcc-msm8994.c + phy-qcom-qusb2.c. `dr_mode` stays `peripheral`.
- New `tools/linux/dts/cityman-usb-hsphy.dtsi` (0500+ overlay); `build-day1-efi.sh` now injects any `tools/linux/dts/*.dtsi` into the cityman .dts (idempotent). DTB rebuilt clean (no DTC warnings): `phy@f9b39000` present, dwc3 `usb@f9200000` gets `phys=<&hsusb_phy> phy-names="usb2-phy"`. `cityman.dtb` sha `4cd70903…`.
- Packed `dumps/wpinternals/efiesp-cityman-usbphy.bin` (sha `74832a2e…`) = linuxdiag + new DTB only; `flash-usbphy.ps1` (hash-guarded). **Built + DTB-verified; NOT yet flashed/tested — blocked below.**

**microSD backup path is OUT** — owner has no card (corrects the 11:56 "dd→microSD" plan). No-USB-C backup = EDL only (loaders in `firmware/emergency/`).

**USB-C data link to the 950 is now dead (blocks the flash + PHY test).** Last confirmed 950 USB enum was the ~12:02 diag flash (from Windows). After ~2 h in diag Linux the link is dead in every mode:
- W10M booted + unlocked via **Windows Loader** at the boot menu (`SbcpFlightPolicy.p7b` present under `::/Windows/` in linuxdiag EFIESP → Windows boots safe): **no `0A00`, no MTP.**
- BootMgr menu **held open** (camera-confirmed, focus 30): **no `0A02`.** Force-reboot-catch-from-Linux never caught across ~6 tries; the 11:39 success only worked because W10M was crash-looping (many BootMgr windows) — a clean boot gives one ~5 s window.
- **Battery pull** (full USB-C PD/mux hardware reset): no change → rules out stuck phone-side state.
- **Two PC ports** (rear AMD 3.10 + front AMD 3.20): both log **zero USB connection events** (System log, 90 min) on plug — ports don't even register the connection. All 4 AMD xHCI = Status OK; **Lumia 830 stays enumerated (`VID_18D1&PID_4EE7`) throughout → PC USB fine, 830 untouched.**
- USB-2 isn't orientation-muxed, so plug-flips can't matter (confirmed again). **Narrowed to the cable's data/CC line or the phone's own USB-C connector** (possibly disturbed in the battery pull). Awaiting owner: charging status (power-only vs fully dead) + different-cable test. **No non-USB path exists** (EDL also needs USB) — if the connector is dead, all flashing/testing is blocked until fixed.

**Reliable-flash finding (keep):** every working EFIESP flash this session was **from Windows** (WPinternals self-reboots — no catch race). Force-reboot-catch-from-Linux is unreliable. Keep W10M bootable (Windows Loader is selectable in the linuxdiag menu) as the flash entry point.

### 15:33–15:48 QUSB2 PHY flashed & boots — PHY BINDS, but PLL won't lock (next DT target)

**USB link intermittency (root-caused + worked around):** the link degraded over the day's plug cycles — held in steady-state but **dropped at every USB mode re-enumeration**, exactly what a WPinternals flash needs (Normal→Flash). Two attempts failed at the switch: 15:07 (stale WPinternals, 79 min idle — "Failed to open WinUSB handle"), 15:19 ("Rebooting to Flash mode" → "Error on USB port! I/O aborted" → .NET crash, **no write**). A **cable reseat + move to another port restored a solid link**; the 3rd attempt (15:34:49) went clean: Normal→none→**0A02 held** (15:35:11)→LumiaV3CustomFlash write→reboot, exit 0, no errors. **efiesp-cityman-usbphy.bin (sha 74832a2e) is now live.** (Aside: the desk camera had a bad USB connection all afternoon — "DSHOW can't capture by index" — fixed by the owner moving the cam to another port; it was never an app lock.)

**Result — the overlay WORKS, the PHY probes.** Phone auto-booted Linux (6.12.121-cityman-day1); screen read via camera (focus 30). The QUSB2 node bound as **`phy-f9b39000.phy.0`** (our node). But PHY init fails:

```
phy phy-f9b39000.phy.0: QUSB2PHY pll lock failed: status reg = 0
phy phy-f9b39000.phy.0: phy init failed --> -16
USB: NO UDC found in /sys/class/udc!
```

PLL status reads **all-zero** (block looks unpowered/unclocked, not merely unlocked) → init `-16` (EBUSY) → dwc3 registers no UDC → no gadget → no RNDIS (PC sees nothing). **Milestone: "no USB PHY exists for MSM8994" → "PHY binds; analog bring-up fails."**

**Next (still DT-only):** fix the PHY's power/clock. Prime suspects in the overlay: **vdda-pll = `vreg_l6a_1p8` likely wrong** (mainline msm8996 qusb2 uses pm8994 **l12** for vdda-pll, not l6); and/or the **"ref" clock** — I used `&xo_board`, but MSM8994 may need a specific clkref (8996 uses GCC_RX1_USB2_CLKREF_CLK). Research agent pinning exact rails/clocks vs. downstream msm-3.10 + mainline 8996, then rebuild DTB → repack → reflash.

**Reflash-loop logistics:** flashing needs a solid link through re-enumeration. Phone is in RAM-Linux now (non-destructive; battery was 100%). To reflash the next fix: owner reboots → **pick Windows Loader at the boot menu** → W10M Normal (0A00) → reliable flash → reboot → auto-boots Linux with the fix → read screen.

### 16:21–17:05 L12 reflash changed nothing → the QUSB2 was the WRONG PHY (this unit's ACPI proves it); new DT fix powers the real one

**L12 flash (16:21:24–16:22:01):** `flash-usbphy.ps1` from W10M Normal: Normal → Flash (`0A02` 16:22:00) → `Target-partition found at sector 0x00046000` → `LumiaV3CustomFlash` → reboot, exit 0, no errors. `efiesp-cityman-usbphy.bin` sha `90266521…` (DTB `14600951…`, vdda-pll = L12) live.
**Live (16:24, camera focus 30):** identical failure: `QUSB2PHY pll lock failed` → `phy init failed --> -16` → `NO UDC found`, `udc=none`. L12 changed nothing.

**Root cause, evidence chain:**
1. *Downstream:* Qualcomm's msm8994.dtsi (msm-3.10, OnePlus 2 tree) wires dwc3 `ssusb@f9200000` to `usb-phy = <&hsphy0>, <&ssphy0>`. `hsphy0` = `qcom,usb-hsphy` @ `0xf92f8800` (QSCRATCH) + `phy_csr` @ `0xf9b3a000`: the Synopsys 28 nm femto PHY, `vdda18` = L6, `vdda33` = L24. **The QUSB2 @ `0xf9b39000` belongs to `ehci@f9a55000`, the second (ChipIdea) controller.**
2. *ACPI (this unit, `dumps/ffu-extract/acpi/`):* `\_SB.URS0.UFN0.PHYC` is a single write, `0x00D191A7 → 0xF92F8814` (QSCRATCH `PARAMETER_OVERRIDE_X`, femto PHY tuning). **DSDT and SSDT never reference `0xF9B39xxx`.** `UFN1` (2nd controller) uses `0xF9A55xxx`.
3. *ACPI, PEP `\_SB.URS0.UFN0` D0:* LDO24 3.075 V / 5.8 mA, LDO6 1.8 V / 41.1 mA, LDO28 1.0 V / 26 mA, footswitch `VDD_USB_30`, `HSUSBResetSequence`, clocks `gcc_usb30_{master,sleep,mock_utmi}_clk`, `gcc_sys_noc_usb3_axi_clk`, `gcc_usb3_phy_aux_clk`, `gcc_usb2_hs_phy_sleep_clk`; `URS0` D0 adds PM8994 `DIV_CLK_3`. OTG VBUS (`PMICUSBOTG`) is host-mode only.
4. *Mainline 6.12.121 source:* octagon has L28 always-on, but **L6 and L24 are not always-on and have no consumer in any msm8994/8992 DT**, so nothing ever enables them; nothing consumes `gcc_usb2_hs_phy_sleep_clk`. dwc3-qcom enables every clock in its node (by index) and already forces VBUS-valid (QSCRATCH `HS_PHY_CTRL`) in peripheral mode. `CONFIG_FPGA` is off, so the UC120 is never touched.

**Conclusion:** the QUSB2 overlay wired the wrong PHY. Its dead PLL is irrelevant, and the overlay cost us the UDC. The original 11:56 symptom (`udc not attached`, host sees nothing) is most likely **the femto PHY's analog rails L6/L24 never being powered**.

**Corrections:** (a) the 13:00 entry's "QUSB2 cross-confirmed vs ACPI DSDT" was wrong: the ACPI never references it. (b) the research's "L12" was wrong: downstream `vdda18` is L6 for both PHYs. (c) the research's second theory (QUSB2 ref clock `ln_bb_clk` gated off) does not survive the source: `rpm_smd_clk_probe()` hand-off votes every RPM clock ON and we boot with `clk_ignore_unused`. Moot anyway. (d) `SbcpFlightPolicy.p7b` lives at `::/EFI/Microsoft/boot/policies/`, not `::/Windows/` as written at 13:00.

**Fix (DT-only):** `tools/linux/dts/cityman-usb-hsphy.dtsi` rewritten in place. The file name is kept because the persisted kernel volume's cityman.dts permanently `#include`s it; a renamed file would leave the stale QUSB2 copy included.
- QUSB2 node and dwc3 `phys` removed.
- `&vreg_l6a_1p8 { regulator-always-on; regulator-system-load = <41100>; }` and `&vreg_l24a_3p075 { regulator-always-on; }`, matching the Windows PEP votes.
- `&usb3` clocks: the 4 originals + `GCC_USB2_HS_PHY_SLEEP_CLK` (appended).
- Not done yet: the `PARAMETER_OVERRIDE_X` tuning write (power-on defaults used) and the HS PHY reset sequence.

**Build + image:**
- Incremental build (21 GB free RAM): exit 0, no DTC warnings. `cityman.dtb` sha `06a4c75f…` (31 242 B).
- Decompiled check: no QUSB2 node, no `usb2-phy`; L6 1.8 V always-on (load 41100); L24 3.075 V always-on (5800); L28 unchanged; usb3 clocks = 4 originals + `0x89` (`GCC_USB2_HS_PHY_SLEEP_CLK`). The one remaining "qusb2" string is the wrapper's own `"qusb2_phy"` interrupt name.
- New `tools/linux/repack-efiesp.sh` (mtools, in-container): base `efiesp-cityman-linuxdiag.bin` (`f7afef8f…`) + new DTB → `dumps/wpinternals/efiesp-cityman-hsphypwr.bin` sha `10cc2774…`. DTB read back identical; **153 other entries (hidden included) byte-identical to base**; policy present. (Its first run refused on a wrong policy path, then on a directory entry. Both were fixed in the checker; the image was never in doubt.)
- `flash-hsphypwr.ps1` hash-guarded.

**Next:** owner boots W10M (Windows Loader) → flash from `0A00` → auto-boot Linux → success = PC sees `VID_1D6B&PID_0104` (RNDIS, 172.16.43.1).

### 17:02–17:12 femto-PHY power flashed: UDC back, gadget + usb0 up, host still sees nothing

- 17:02:49 owner rebooted → BootMgr menu → picked Windows Loader → W10M `0A00` with `MI_00..03` at 17:03:41. Pre-flight: battery **58%** (MTP; ~100% at 15:10, the Linux stints don't charge), no WPinternals running, image sha `10cc2774…`.
- **Flash attempt 1 (17:04): failed closed, no write.** I launched `flash-hsphypwr.ps1` through Git Bash's `powershell.exe` (Windows PowerShell 5.1). In this session's environment it cannot load `Get-FileHash`, so the hash came back empty, the guard reported a mismatch, and the script exited before starting WPinternals (no WPinternals log lines; phone stayed `0A00`). **Run flash scripts under pwsh 7**, as the earlier flashes were.
- **Flash attempt 2 (17:04:34–17:05:11, pwsh 7):** Normal → Flash → `Target-partition found at sector 0x00046000` → `LumiaV3CustomFlash` → reboot, exit 0, no errors in the run. `efiesp-cityman-hsphypwr.bin` (`10cc2774…`) live.
- **Live (≈17:08, camera `femto-1`):**
  - `Found UDC=f9200000.usb`; configfs RNDIS gadget bound (host/dev MACs are our fixed locally administered ones); **`usb0` UP at 172.16.43.1/24**; udhcpd serving; telnetd listening; eMMC ~29 GiB, 40 parts.
  - DIAG: `udc=f9200000.usb state=not attached spd=UNKNOWN soft=Y`; extcon/role/phy empty; dwc3 bound; `reg_fail=0`.
  - Forced pull-up (UDC rebind + `soft_connect` toggle): still `not attached`. Live line stays `not attached carrier=0`.
  - Two `…: disabling` lines at ≈30 s (regulator late cleanup; names off-screen; after the state was already `not attached`).
  - PC: nothing (no `VID_1D6B`).

**Reading:** removing the QUSB2 restored the original state (UDC + gadget), so that regression is fixed. Powering L6/L24 and the PHY sleep clock is **not sufficient**: the femto PHY has power but is not presenting on D+. Likely missing: PHY-level VBUS-valid (the board does VBUS detection in the PMIC; downstream DT says `qcom,ext-vbus-id` + `qcom,vbus-valid-override`), and/or a low-power state (SIDDQ/retention) left over from UEFI, and/or ref-clock select. Researching downstream `phy-msm-hsusb.c` + `dwc3-msm.c` for the exact sequence.

**Diagnostics available for the next boot:** `CONFIG_DEVMEM` is off (no `devmem`), but dwc3 debugfs is built (`/sys/kernel/debug/usb/f9200000.usb/{regdump,link_state}`). QSCRATCH/PHY register state therefore has to come from a kernel patch (`dev_info` dumps) or from enabling devmem.

**Next:** owner force-restarts to the boot menu → Windows Loader, so the phone charges in W10M while the next build (femto-PHY init + VBUS-valid override, as a kernel patch) is prepared.

### 17:12–17:31 Kernel patch 0500: femto HS PHY init + PHY-side VBUS-valid override

- 17:21 owner force-restarted → BootMgr (`0A02` at 17:21:05 and 17:21:44) → Windows Loader → W10M `0A00` at 17:22:32.
- **Downstream source (Qualcomm msm-3.10 `drivers/usb/phy/phy-msm-hsusb.c`, the `qcom,usb-hsphy` driver the msm8994 dwc3 uses; not yet verified live):**
  - The femto PHY gates its device-mode **D+ pull-up** on VBUS-valid. With `qcom,vbus-valid-override` (msm8994 SoC dtsi), `msm_hsphy_notify_connect()` sets `VBUSVLDEXTSEL0` (QSCRATCH `HS_PHY_CTRL_COMMON` 0xEC bit 12 on core ≥ 1.20, else `HS_PHY_CTRL` bit 14), then `VBUSVLDEXT0` (`HS_PHY_CTRL` 0x10 bit 13, source comment: "Enable D+ pull-up resistor"). **Mainline dwc3-qcom sets only the controller-side `UTMI_OTG_VBUS_VALID | SW_SESSVLD_SEL`**, so the controller thinks a session is up while the PHY keeps D+ released. This is the leading candidate.
  - `msm_hsphy_init()`: `HS_PHY_CTRL |= USB2_UTMI_CLK_EN | CLAMP_MPM_DPSE_DMSE_EN_N | RETENABLEN`; COMMON `|= OTGDISABLE0 | OTGTUNE0=4 | COMMONONN | FSEL | RETENABLEN`, with set-pllbtune `|= PLLBTUNE | CLKCORE`, FSEL=0; `PARAMETER_OVERRIDE_X` = init value (generic msm8994 `0x00D191A4`; this unit's ACPI `0x00D191A7`).
  - Device-mode resume, which runs before a connect, clears `USB2_SUSPEND_N_SEL` (bit 23, SW-forced suspend) and `OTGDISABLE0`. On core 1.20 with set-pllbtune, retention is controlled by COMMON `PLLITUNE[1]` (bit 18, 1 = retention on), not RETENABLEN. The `phy_csr` window @ `0xf9b3a000` holds PWRDN_B / ref-clock buffer / retention / suspend overrides (`OVERRIDE_EN`). Firmware could have left any of these set.
  - Downstream also resets the PHY via a clock-local reset on `gcc_usb2_hs_phy_sleep_clk`; mainline `gcc-msm8994` exposes no such reset, so it is skipped.
- **Build plumbing:** `build-day1-efi.sh` step 1b now applies `tools/linux/patches/*.patch`. The source volume is persistent, so each touched file is rebuilt from a saved pristine copy plus all patches in a scratch tree, copied back only when it changed (no needless recompiles), and restored once no patch touches it.
- **`tools/linux/patches/0500-usb-dwc3-qcom-msm8994-femto-hsphy.patch`** (dwc3-qcom; opt-in by DT `qcom,hsphy-init`): downstream exit-from-retention (CSR window + `PLLITUNE[1]`=0), `msm_hsphy_init()`, the resume state (`SUSPEND_N_SEL`=0, `OTGDISABLE0`=0), `PARAMETER_OVERRIDE_X`; the VBUS override now also drives the PHY (`VBUSVLDEXTSEL0` + `VBUSVLDEXT0`). Diagnostics: `hsphy uefi|init|vbus` register dumps (`uefi` = as firmware left it) and sysfs `hsphy_regs` (ro) / `hsphy_poke` (wo).
- **`cityman-usb-hsphy.dtsi`:** `usb3` gets the CSR window as a second `reg`, `GCC_USB_PHY_CFG_AHB2PHY_CLK` (CSR bus clock), `qcom,hsphy-init = <0x00d191a7>`, `qcom,hsphy-set-pllbtune`, `qcom,hsphy-vbus-valid-override`.
- **initramfs `init`:** DIAG shows the hsphy dumps, live PHY registers, and the dwc3 debugfs `link_state` + `GCTL/GSTS/GUSB2PHYCFG/DCTL/DSTS`; the console loglevel drops to 4 during DIAG so the block stays on screen. If the UDC is still `not attached`, a **PHY ladder** runs one hypothesis per 8 s: L1 `VBUSVLDEXT0` edge · L2 PHY senses VBUS itself (EXTSEL0=0) · L3 `OTGDISABLE0`=1 · L4 old-core EXTSEL bit · L5 `PLLITUNE[1]` flipped. It prints uptime so the PC-side `1D6B` timestamp can be matched to a step.
- **Build 17:27–17:30:** exit 0; `~ updated drivers/usb/dwc3/dwc3-qcom.c`, no compiler warnings. `vmlinuz.efi` `a9cd5f1f0f2eec3a1bc806a4ebf0bec376e9b48b4f1f9935a2d1e41824242dd3` (4 428 288 B), `cityman.dtb` `22968ac6116cf173b2a840744604017fc180d38bae7f4f473b0667c3eac076d0` (31 381 B). Checked: decompiled DTB `usb3` has 2 `reg` entries, 6 clocks (incl. `0x89` PHY sleep, `0x8c` AHB2PHY) and the 3 hsphy properties; L6/L24 always-on; no QUSB2 node. `vmlinux` contains the hsphy strings; the initramfs `init` has the ladder.
- **Repack:** `efiesp-cityman-linuxdiag.bin` (`f7afef8f…`) + kernel + DTB → `dumps/wpinternals/efiesp-cityman-femto.bin` **`852bba29da8212c34274fbbcf975bfbab4eaf8e6be33cf29a67253ae6d5df4ca`**. Both files read back OK; the 152 other entries are byte-identical; policy file present. (`repack-efiesp.sh` now filters the FAT volume serial out of its listing.)
- **Pre-flight 17:31:08:** `0A00` + `MI_00..03`, no WPinternals process, image hash OK, battery **56%** (MTP). MTP reports "power source: battery" in W10M even on the cable, as at 17:03.
- **Flash attempts 1–2 (17:31:32, 17:35:49): the phone ignored WPinternals' reboot-to-flash command.** Both runs logged `Mode: Normal` → `Rebooting phone to Flash mode` and then nothing. `0A00` + all MIs stayed up, and the camera (17:37) showed the W10M lock (glance) screen. I stopped each stuck WPinternals (17:35:42, 17:37:58); neither reached flash mode and **nothing was written** (EFIESP is still `hsphypwr`). The two flashes that worked today ran about 1 min after W10M booted; this time W10M had been idle for 9+ min. Hypothesis: W10M must be awake/unlocked to act on the command. Next: owner unlocks the phone, then I relaunch.
- **Attempt 3 (17:43:28, phone unlocked): the phone took the command, but WPinternals crashed.** At 17:43:28.989 `Rebooting phone to Flash mode`; at 17:43:33 `Error on USB port!` (`Asynchronous write to pipe has failed` / `I/O operation has been aborted`; last bytes written were the start of the JSON-RPC request); then `Lumia disconnected`. WPinternals exited with `0xE0434352` (unhandled .NET exception). USB: `MI_00` only at 17:43:36, `none` from 17:43:40. Relaunched at 17:44:25 → `Waiting for phone to connect...`; the phone did not reappear on USB. The camera could not see the 950 XL screen (the 830 lay on top of it in the frame).
- 17:47 a watcher (`flash-femto-when-ready.ps1`, gitignored) replaced the waiting WPinternals. It starts the flash 45 s after W10M is fully enumerated (the timing that worked at 17:04), or at once if `0A02` is held > 8 s (flash mode).
- **17:48 the 950 XL's W10M USB is wedged.** The owner reports W10M unlocked on the start screen, but the PC shows only **"Unknown USB Device (Device Descriptor Request Failed)"** (`VID_0000&PID_0002`, problem code 43) under a USB 3.0 root hub. It arrived at **17:43:40**, the moment the 950 XL's `0A00` vanished (17:43:37); the 830 is enumerated normally. So the crashed reboot-to-flash request left the phone's USB function unable to enumerate (Windows-side reading: no descriptor). The phone apparently never rebooted. Next: owner force-restarts → Windows Loader; the watcher flashes once W10M is up.
- **17:51–17:53 the USB link itself is unstable.** Owner force-restarted (BootMgr `0A02` 17:51:43) → Windows Loader → W10M `0A00` + `MI_00..03` at 17:52:36. It dropped at 17:52:40, came back at 17:52:44, dropped at 17:52:48, and from 17:52:50 the PC again showed only "Device Descriptor Request Failed". **No WPinternals was involved this time**, so the link is the problem, not the crashed request. Suspect: physical seating (the phones were moved/stacked around 17:44). The watcher correctly refused to flash (`W10M dropped during settle`, 17:53:22). I stopped it and re-armed it to require 45 s of *continuous* enumeration before starting a flash. Next: owner re-seats the USB-C plug at the phone end.
- **17:59 re-seat at the phone end → W10M re-enumerated** (17:59:28, one flap, stable from 17:59:32). **Attempt 4 (18:00:26, 45 s of stable link): same failure.** `Rebooting phone to Flash mode` → the request write sat for 107 s → 18:02:13 `Error on USB port!` / `A device attached to the system is not functioning` → WPinternals crashed (`0xE0434352`). Nothing written. **The link stayed enumerated the whole time** (monitor: no change 17:59:32 → 18:03), so the cable is fine now; the phone side is not reading WPinternals' request pipe.
- **Pattern (Windows-side reading).** In the two successful flashes (16:21, 17:04) the phone acted within seconds (`Rebooting…` → `Mode: Flash` in ~34 s), and the 17:03 W10M session enumerated once and stayed up. Every failing session (17:22, 17:52) had full USB drops right after boot. Hypothesis: after a USB drop, the W10M-side service behind WPinternals' interface stops answering for the rest of that boot.
- 18:04 watcher v3 armed (`flash-femto-when-ready.ps1`): waits for the current W10M session to end, then flashes only if the fresh boot's first enumeration stays up 45 s with no drop (otherwise gives up for that boot). If the phone ignores the request for 75 s with no flash-mode connection, it stops WPinternals (nothing can have been written). Once `Mode: Flash` is seen it never touches WPinternals.
- 18:04–19:58 waiting for the owner's restart; the phone stayed in that W10M session on the cable. Battery **85%** at 18:27 (MTP), up from 56% at 17:31, so W10M does charge on this port even though MTP keeps reporting "power source: battery". The watcher timed out at 19:57 (90 min) and was re-armed at 19:58 with a 6 h window.
- 12 Dec 01:58: still no restart (same W10M session since 17:59, on the cable, enumerated). Watcher timed out again and was re-armed at 01:58 with a 12 h window (until ~13:58). `efiesp-cityman-femto.bin` is **still unflashed**; the phone's EFIESP is `hsphypwr`.
- 12 Dec 13:58: the 12 h watcher timed out; no restart happened. The phone is still in that W10M session (~20 h, enumerated). ~~battery 100% (MTP, 13:59)~~ **Correction (14 Dec):** that run listed two portable devices; the 100% was most likely the co-attached **Lumia 830** (now visible over MTP too), and the 950 XL reported "not given". `tools/mtp_info.py` is now pinned to `VID_045E`. The watcher was not re-armed; it will be armed when the owner is back, right before the restart.

## 14 Dec 2026

### Root cause of the USB flakiness: the phone's own USB-C socket

- **Owner (Live):** with an iPhone USB-C cable in the PC's front port, Windows showed "Unknown USB Device" until slight vertical pressure was put on the plug at the phone; with pressure, the phone enumerates. So the **950 XL's USB-C receptacle is mechanically flaky** (worn contacts or debris), not the PC's controllers or the cables.
- This plausibly explains: the `Device Descriptor Request Failed` devices (11 Dec 17:43, 17:52); the W10M USB drops right after boot (17:22, 17:52), after which the phone ignored WPinternals' reboot-to-flash request for the rest of that boot; the earlier C-to-A "charging only, no enumeration" result; and possibly the UEFI Mass Storage failures of 10–11 Dec (unverified; worth one retry once the socket is stable, as it would give the Step-4 raw eMMC backup).
- Consequence for testing: a Linux `not attached` result only counts with a solid seating (W10M enumerated stably right before on the same seating). The femto-PHY image (`efiesp-cityman-femto.bin`, `852bba29…`) is still unflashed.

### Flash attempt 5 (femto image): skipped by the watcher, USB lost ~1 min into a fresh W10M boot

- 09:23 pre-flight (Live): 950 XL in W10M on the re-seated plug (owner scraped the socket; `0A00` + `MI_00`–`MI_03` all OK), WPinternals not running, the 830 untouched. `tools/mtp_info.py` pinned to `VID_045E` (its first run had also opened the 830 read-only).
- 09:24:50 watcher v3 armed (40 min). 09:26:12–16 owner force-restart: phone left W10M. 09:27:38 fresh W10M enumerated (`0A00` + `MI_00`–`MI_03`).
- 09:28:37 **all `VID_045E` interfaces gone at once**; watcher: "0A00 dropped after 43 s … NOT flashing" (exit 3). WPinternals was never launched; **nothing written**. Through 09:30:56 nothing came back: no `0A00`, no BootMgr `0A02`, no `VID_0000` unknown device, no `1D6B`.
- 09:34:45 W10M back on USB (all four interfaces; owner action not yet known), with brief full re-enumerations at ~09:34:58 and ~09:35:47 (each back within ~4 s); steady from 09:35:51.
- Watcher updated to **v4 "plug in last"** (not armed): owner restarts with the cable out, unlocks W10M, then plugs in and stops touching it; the watcher requires **20 s** (wall clock; v3 counted 45 loop passes, ~59 s) of continuous enumeration before launching WPinternals. Other safety logic unchanged. No button combination for direct flash-mode entry on the 950 XL could be confirmed (web search), so none is used.

### Flash attempt 6 (femto image): from the current W10M session, owner's call

- Owner: "it's in windows rn, can't you just flash rn?" Fair: the clean-session rule rests on the 11 Dec theory, which predates the socket finding, and a failed request writes nothing. Watcher gained `-Now` (skip the wait-for-reboot; 10 s stability re-check).
- 09:41:16 pre-flight (Live): W10M `0A00` + `MI_00`–`MI_03` OK, steady since 09:35:51; battery **100%** (pinned MTP, 950 XL); image SHA-256 `852bba29…` verified; WPinternals not running; the 830 enumerated and untouched.
- 09:41:28 `flash-femto-when-ready.ps1 -Now` (pwsh 7). 09:41:40 `VID_045E`-pinned WPinternals `-FlashPartition EFIESP efiesp-cityman-femto.bin`: `Mode: Normal` → `Rebooting phone to Flash mode` (09:41:40.623).
- **09:41:40–09:42:56 ignored, nothing written.** After `Rebooting phone to Flash mode`, no further log lines; `0A00` + `MI_00`–`MI_03` stayed up throughout. At 75 s the watcher stopped WPinternals (exit 4). Same signature as 11 Dec attempts 1–2 and 4. The phone stays in W10M, link up.
- Reading (Windows-side): two explanations fit every attempt so far. **H1:** once a W10M session has had a USB drop, the phone-side service WPinternals talks to stops answering until Windows restarts (this session dropped at 09:28:37 and twice at ~09:35). **H2:** the phone must be unlocked with its screen on (11 Dec attempts 1–2 and probably 4 were locked; attempt 3, unlocked, got its write through before a USB error). Both successful 11 Dec flashes (16:21, 17:04) were fresh sessions that enumerated once and stayed up; their lock state was not recorded.

### Flash attempt 7 (femto image): same session, phone unlocked: ignored again

- Owner: the phone was **locked** at attempt 6. At 09:55:07–12 the link dropped once more (re-seat/unlock), then the owner unlocked the phone (screen on) and said go.
- 09:55:41 `flash-femto-when-ready.ps1 -Now` (5 s re-check). 09:55:48.339 `Rebooting phone to Flash mode`: the request write (`{"jsonrpc":"2.0"…`) **sat unread for 23.5 s**, then 09:56:11.857 `Error on USB port!` / `Asynchronous write to pipe has failed` / `A device attached to the system is not functioning` → `Lumia disconnected` → WPinternals crashed (`0xE0434352`). `flashModeSeen=False`: **nothing written**. W10M re-enumerated at 09:56:19 (all interfaces OK).
- **H2 (lock state) is out.** H1 fits all 7 attempts: every W10M session that had a USB drop ignored the request (11 Dec 1–4, 14 Dec 6–7); both successes (11 Dec 16:21, 17:04) were sessions whose one connection never dropped. Next: a **fresh restart** whose first connection is made once, after all handling ("plug in last"). Watcher now also ignores a W10M return within 60 s of leaving (a re-seat of the same session).

### Flash attempt 8 (femto image): plug-in-last session with an early drop: ignored

- 09:59:17 owner unplugged; restart → Windows Loader → W10M with the cable out. 10:02:08 first plug-in: `VID_0000&PID_0002` (Device Descriptor Request Failed); 10:02:50 unplugged. Plug flipped 180°: **10:11:21 W10M enumerated cleanly**, but `0A00` was gone 1 s later (watcher v4: not clean, exit 3) and the device's last arrival reads 10:11:48 (a ~26 s disconnect, likely while the plug was being supported).
- 10:13:24 `-Now` retry anyway (an early drop might precede the phone-side service): 10:13:30.276 `Rebooting phone to Flash mode` → **ignored for 75 s**, stopped at 10:14:46, nothing written.
- MTP keeps working in these dead sessions (battery read at 09:41:16), so the link carries bulk data; it is the phone-side service behind WPinternals' interface that stops answering. Next: a fresh restart with the cable **left in** (flipped orientation, stable since 10:11:48), Windows Loader picked, then **no touching at all** (no unlock); watcher: W10M gone ≥ 60 s, then 45 s of continuous enumeration (11 Dec 17:04 worked ~53 s after enumeration).
- 10:16:17 watcher armed (fresh untouched session, 45 s). 10:18:40 owner force-restarted with the cable in. **No W10M enumeration followed**: only `VID_0000&PID_0002` (Device Descriptor Request Failed) for a few seconds each at 10:25:12, 10:25:55 and 10:26:13 (the 830 stayed enumerated throughout). Owner: "this USB is unstable"; going to clean the socket with isopropyl alcohol. Watcher and USB monitor stopped at ~10:28 (watcher was only waiting; WPinternals never ran). Still **nothing written**; the phone's EFIESP remains `hsphypwr`.

## 15 Dec 2026

### Flash attempt 9: **femto image flashed**

- Owner cleaned the phone's USB-C socket with isopropyl alcohol (14 Dec), then booted W10M and plugged in: `0A00` + `MI_00`–`MI_03` arrived 10:36:02 and stayed. Pre-flight 10:38:50: battery **76%** (pinned MTP), image SHA-256 `852bba29…` verified, WPinternals not running. (The 830 was not enumerated at that moment; it was not touched.)
- 10:39:13 `flash-femto-when-ready.ps1 -Now`. 10:39:18.852 `Rebooting phone to Flash mode` → 10:39:27 phone disconnected (no USB error) → 10:39:37 `Mode: Flash` (`0A02` 10:39:38) → `Target-partition found at sector: 0x00046000 - 0x0004DFFF` → write → 10:39:39.344 `Rebooting phone` (`LumiaV3CustomFlash`); exit 0, `flashModeSeen=True`, no errors. **`efiesp-cityman-femto.bin` (`852bba29…`) is live.** The request was answered ~9 s after it was sent, the first time since 11 Dec 17:04, in a session whose one connection never dropped.

### Femto image, first Linux boot: PC sees nothing from the 950

- ~10:40 phone auto-booted Linux (menu default). Owner: "phone is in linux". **No `1D6B`, no unknown device on the 950's port** (W10M + flash mode both enumerated on `Port_#0001.Hub_#0004` minutes earlier, so the seating was solid: this result counts). `ping 172.16.43.1` times out (10:43).
- `VID_0000&PID_0002` devices at 10:43:57, 10:44:59 and 10:57:31 were all on **`Port_#0006.Hub_#0004`**, a different PC socket from the 950's (the 830 is not enumerated today); not ours, not touched. USB monitor narrowed to `VID_045E|1D6B|05C6`.
- Waiting for owner photos of the Linux screen (hsphy dumps, dwc3 link/regs, PHY ladder result). Battery was 76% before the flash; Linux does not charge.
- 11:06:31 W10M back (`0A00` + `MI_00`–`MI_03`): **W10M boots via Windows Loader with the femto EFIESP** (policy and inheritable settings intact). Phone charging in W10M.

### Femto Linux screen decoded (owner photo, ~11:18; Live)

- `udc=f9200000.usb state=not attached spd=UNKNOWN`; `extcon:[] role:[] phy:[]`; `regs=90 reg_fail=0`. usb0 UP 172.16.43.1/24, udhcpd + telnetd up.
- hsphy (patch 0500), decoded with the downstream `phy-msm-hsusb.c` bit map:
  - `uefi: ver=10060001 ctrl=0c200200 common=0071dc88 povr=00d191a4 gcfg=00000079 irq=0000100a` → firmware hands over with HS_PHY_CTRL `RETENABLEN`=0 (**retention on**), `USB2_UTMI_CLK_EN`, `CLAMP_MPM_DPSE_DMSE_EN_N`, `FREECLK_DIS_WHEN_SUSP`; COMMON already `VBUSVLDEXTSEL0`, `PLLBTUNE`, `CLKCORE`, `COMMONONN`, `RETENABLEN`, `OTGDISABLE0`=1; FSEL=0. Core version `0x10060001` (≥ 1.20, ≠ 1.20: PLLITUNE untouched).
  - CSR window reads byte registers replicated across the word: `78=88 90=20 c4=00 e8=05 ec=01` already in the exit-retention state at handover.
  - `init: ctrl=0c200202 common=0071d488 povr=00d191a7` (RETENABLEN set, OTGDISABLE0 cleared, OTGTUNE0=4); `vbus: ctrl=1c302202` (+`VBUSVLDEXT0`, `UTMI_OTG_VBUS_VALID`, `SW_SESSVLD_SEL`). All writes landed as intended.
- dwc3: `link=Suspend GCTL=00112000` (device) `GSTS=3e800000 GUSB2PHYCFG=00002400` (UTMI 8-bit, SUSPHY=0) `DCTL=80f00000` (**RUN_STOP=1**) `DSTS=008e0001` (USBLNKST=3 = L2, not halted). Unchanged after the forced UDC rebind; ladder L1 (`VBUSVLDEXT0` edge) not attached. The controller runs with the pull-up requested and the line idle (J → L2 after 3 ms); no host reset ever arrives. The PC saw nothing.
- **Windows does more at D0** (DSDT PEP entry for `\_SB.URS0.UFN0`): sleep clocks on, then reset assert/deassert on `gcc_usb30_sleep_clk` and **`gcc_usb2_hs_phy_sleep_clk`** (`0x09,0x08` / `0x09,0x0C`), LDO24 3.075 V/LDO6 1.8 V/LDO28 1.0 V, GDSC `VDD_USB_30`, `EXECUTE_FUNCTION "HSUSBResetSequence"`, clocks, `CXO_BUFFERS_LNBBCLK1` on. Downstream `msm_hsphy_init` likewise starts with that sleep-clock reset (`qcom,sleep-clk-reset`). The reset register is `USB2_HS_PHY_ONLY_BCR` = **GCC + 0x04B0** (downstream `clock-gcc-8994.c`); mainline 6.12 `gcc-msm8994` has no such reset (only USB3_PHY/USB3PHY_PHY/QUSB2_PHY/PCIE/MSS). LN_BB_CLK is not the gap: `clk-smd-rpm` votes it on at handoff and has no `is_enabled`, so `clk_disable_unused` leaves it on. `CONFIG_FPGA` is off, so the UC120 iCE40 reset GPIO is never touched by Linux.

### Next test image: PHY reset before init (built 11:31)

- Patch **0501** (`clk: qcom: gcc-msm8994`): adds `USB30_RESET` (`USB_30_BCR` 0x3c0) and `USB2_HS_PHY_RESET` (`USB2_HS_PHY_ONLY_BCR` 0x4b0). Patch **0500** gains `qcom,hsphy-reset`: after the `uefi` dump, assert the node's resets for 1 ms with all clocks on, release, wait 1 ms, dump `reset`, then the usual init. `hsphy_init` now runs before `select_utmi_clk` so the USB30 block reset cannot undo the UTMI clock select. Overlay: `resets = <&gcc USB30_RESET>, <&gcc USB2_HS_PHY_RESET>; qcom,hsphy-reset;`. Both patches dry-run clean on pristine 6.12.121; the build is clean with no warnings.
- `vmlinuz.efi` `daa6872e43a168dd08a17f4f7058a07c586d0777776b829ac545fa920cf2f1e5`, `cityman.dtb` `f2a1b04b43c5b0eb793a8abeaafcf7ca5892468febd3a5e5145c3eb5816dbbc9` → `dumps/wpinternals/efiesp-cityman-femto-reset.bin` `fefb4f511d4d8f5e7fa9d046d10dd953c52a5bd5e2daa4510591742e6c20b391` (repacked from the live femto image; 152 other entries byte-identical, `SbcpFlightPolicy.p7b` present).
- 11:32 watcher armed (`flash-femto-when-ready.ps1`, now `-Image`/`-Sha256` parameters, default = this image): flashes on the next fresh W10M session after 45 s of stable enumeration.

### Flash attempt 10/11: femto-reset image

- 11:32–11:34 owner restarts, picks Windows Loader; W10M up 11:34:29; watcher clean 45 s, `-FlashPartition` 11:35:15 → `Rebooting phone to Flash mode`. 11:35:40 `Lumia disconnected`, but no `0A02` ever appeared: the PC showed **"Unknown USB Device (Device Descriptor Request Failed)" on `Port_#0006.Hub_#0004`** (owner saw the popup). Owner re-seated; W10M back on `Port_#0001` at 11:40:18 with no restart in between → the socket dropped while the request was pending. The watcher stopped WPinternals in Normal mode at 11:40:18 (75 s rule), nothing written.
- **Port finding:** the 950's USB-C socket appears to this PC as two root-hub ports: `Port_#0001` (where W10M enumerates) and `Port_#0006` (the fallback re-enumeration after a drop). So the `VID_0000` failures on `Port_#0006` during the 14 and 15 Dec Linux boots were very likely **the 950 in Linux**: the host saw the D+ pull-up and failed at GET_DESCRIPTOR, rather than seeing nothing. That fits the photo: UDC still "not attached" (dwc3 never saw the bus reset), link idle into L2 after the host disabled the port. Next to confirm on a Linux boot: which port, and whether dwc3 logs any reset/conndone event.
- 11:41 owner restarted into Windows Loader again (fresh session); battery 79% (MTP, VID_045E-pinned). `-Now` flash: request 11:41:5x → `0A02` 11:42:15 → `Mode: Flash` → write → `Rebooting phone` 11:42:16, exit 0. **EFIESP = `efiesp-cityman-femto-reset.bin` `fefb4f51…`.**

### Femto-reset image, first Linux boot (~11:43; Live, owner photo)

- The PC sees nothing at all from the 950: no `1D6B`, no `VID_0000` on `Port_#0006` (last one 11:35:52 = the W10M drop), and no ping reply from 172.16.43.1.
- The screen shows only the live loop, `udc=not attached speed=UNKNOWN carrier=0 link=Suspend` from up=50 s to up=219 s. The diagnostic block (hsphy `uefi`/`reset`/`init`/`vbus`, the ladder) scrolled off: the live line (~70 chars with trailing spaces) is wider than the console (~67 columns), so every `\r` refresh wraps onto a new row. So the PHY reset did not fix enumeration on its own; its register effect is unknown.

- 11:47 owner re-plugged the phone end in Linux: still nothing on the PC (no `1D6B`, no `VID_0000`). **Correction:** flash mode `0A02` (USB 2.0 only) enumerated on **`Port_#0001`** at 11:42:14, the same port as W10M. So `Port_#0006` is not the USB 2.0 side of the 950's socket. It is more likely the SuperSpeed side, flickering while W10M dropped, and the port-6 failures during earlier Linux boots do not show Linux was seen.

### Diag v6 image (built 11:53)

- init: screen cleared before the USB-C block, and every line stays under 64 columns (console ~67×60). One row per hsphy dump (`uefi`/`reset`/`init`/`vbus`: ctrl, common, irq_stat, CSR low bytes); dwc3 GCTL/DCTL/DSTS; USB IRQ counts. **New read-only probes:** PMI8994 (SPMI USID 2) registers via regmap debugfs (`dd bs=9 skip=R`): USB_CHGPTH 0x1300–0x131f (RT_STS 0x1310 b2 `USBIN_SRC_DET` = VBUS present), MISC 0x1600–0x161f, CHGR 0x1000–0x100f on screen, and more in `/tmp/diag.txt`. GPIO debugfs: tlmm gpio95 (UC120 CDONE), pmi8994 gpio4 (UC120 reset), gpio5 ("VBUS" TODO), gpio8/9/10 (HD3SS460). One-row ladder steps. The live line refreshes in place, with a new row only when the state, link or IRQ counts change. Optional SD-card log copy is behind `SDLOG=1` (off). Parsing tested with sample data under busybox; `sh -n` clean.
- `vmlinuz.efi` `00a50577904c00b8c67ef2fb46c7b94f525adda65cd1cf0ed1368bcffdb16be7` (patch 0500 comment-only change), `cityman.dtb` unchanged `f2a1b04b…` → `dumps/wpinternals/efiesp-cityman-diag6.bin` `b73352899fd96d48fbb9ef6e6f32d4c5c3000a446849266c5f67e21dea33f758` (repacked from femto-reset; 152 entries identical, `SbcpFlightPolicy.p7b` present). 11:54 watcher armed with `-Image efiesp-cityman-diag6.bin`.

### Flash attempt 12: diag v6 + SD log

- 11:58:23 W10M up (owner restart). Owner: microSD card is in the phone, and OK to write a `relumia/` log folder. Watcher stopped during its 45 s window (WPinternals never started) and the image rebuilt with `SDLOG=1`: after the ladder, init mounts the first partition of the removable mmc device (vfat/exfat), writes `relumia/diag-<date>-up<s>.txt` (diag + dmesg), syncs, unmounts. `vmlinuz.efi` `52557e1dcbdad9791c5ca08f5f69a5ecd1e3c0ca083f9c906ceb237bdc43edfe` → `efiesp-cityman-diag6sd.bin` `5abd5046eb766bb1314e3babe4e357034a957a902264542bc63b467f571cc6d6` (from femto-reset; 152 entries identical, policy present).
- Battery **72%**, MTP power source = battery (it was 79% at 11:41, also on battery): **the PC port does not appear to charge the 950**. Wall charger in W10M recommended to the owner.
- `-Now` flash: request 12:00:05 → W10M left 12:00:47 (41 s, slow but answered) → `0A02` on `Port_#0001` 12:00:58 → `Mode: Flash` → write → `Rebooting phone` 12:00:59, exit 0. **EFIESP = `efiesp-cityman-diag6sd.bin`.**

### ACPI: the Type-C parts as Windows wires them (SSDT; ACPI)

- `\_SB.LICE` `MSHW1006` = the UC120 (Lattice iCE40): SPI on `SP10` (5 MHz, mode 0, CS0), **GpioInt tlmm 95** (edge, active low, wake; mainline octagon.dtsi calls gpio95 `cdone-gpios`), GpioInt tlmm 22 (shared, active low), and two PMI8994 interrupts (`PM02` pins 0x1001/0x1002, edge both, vendor data `20/21 01 02 1A`, likely USBIN status IRQs). **No reset GPIO and no PEP power actions** (its PEP entry has empty D-states), so Windows never resets or powers the FPGA. Its configuration must come from firmware/NVCM and stay alive across the handover.
- `\_SB.CPSW` `MSHW1009` ("cross-point switch"): four PMI8994 GpioIo pins `0x620` = **gpio5**, `0x638/0x640/0x648` = gpio8/9/10 (pin = 0x600 + 8×(n−1); gpio8/9/10 = the HD3SS460 POL/AMSEL/EN that octagon.dtsi hard-codes). **gpio5 is also owned by the switch driver** and is untouched in mainline (the dtsi TODO "add VBUS GPIO 5"). If it gates a USB 2.0 path, a wrong level would give exactly our symptom: the PHY sees only its own pull-up (idle J → L2) and the host sees nothing. Diag v6 prints its state.
- `\_SB.HDDP` `MSHW1007` = the DisplayPort bridge on I2C `IC11` (0x38/0x39/0x3d/0x3f/0x40), irq tlmm 41, PMI8994 gpio7 (`0x630`).

### Diag v6 first Linux boot (~12:01; Live, owner photo 12:05)

- The whole block fits one screen now. DIAG at t=4.19 s: `udc not attached/UNKNOWN`, usb0 down at that moment. hsphy rows: `uefi c=1f2259b2 m=0071dc88 i=00000000 | 88 20 00 05 01`, **`reset` identical to `uefi`**, `init`/`vbus`/`now c=1f3279b2 m=0071d488`. The firmware hand-over state differs from the 15 Dec 11:18 boot (`0c200200`), probably because this boot came straight from flash mode. dwc3 `Suspend GCTL=00102000 DCTL=80f00000 DSTS=008e0001`; IRQs `dwc3=2`, then `=4` after the UDC rebind only; ss_phy/qusb2 0. Ladder L1–L5: NA/Suspend throughout. Live line at 126 s unchanged.
- PMI8994 rows, tlmm gpio95 and pmi gpio4/5/8/9/10 were printed but are not reliably readable from the rotated photo. **`SD: wrote relumia/diag-19700101-000047-up47.txt`**: the exact values come from the card (RTC unset → 1970 date).

### SD log decoded (`dumps/sd-logs/diag-19700101-000047-up47.txt`, pulled over MTP 13:3x after W10M asked to scan/fix the card; Live)

- **VBUS present in Linux:** USB_CHGPTH RT_STS `0x1310=04` (USBIN_SRC_DET, no UV/OV), INPUT_STS `0x130d=08` (USBIN_LV = 5 V), ICL_STS_2 `0x1309=22` (USBIN active power source, not suspended), type/subtype `02/04`. MISC IDEV_STS `0x1608=10` → **APSD = SDP** (PC port). CHGR_STS `0x100e=89` (charge hold-off). The PC supplies power and the Type-C side works.
- UC120: tlmm gpio95 in/high/pull-up (its IRQ line, idle); pmi gpio4 out **high** (reset released). pmi gpio5 out low; HD3SS460 gpio8 out low, **gpio9/10 out low** (the dtsi "high" states set only pull-ups, so EN/AMSEL stay at the firmware's low = mux disabled; this matters only for the SuperSpeed lanes).
- hsphy: `reset` = `uefi` exactly, and no "reset pulse failed": the BCR pulses (0x3c0/0x4b0) leave the QSCRATCH registers untouched. The firmware hand-over after flash mode: `ctrl=1f2259b2 common=0071dc88 povr=00de07a4 gcfg=70` (UEFI's own tuning `00de07a4` ≠ Windows' `00d191a7`). dwc3 `GSTS=3e800000 U2PHY=00002400 GEVNTCOUNT=0 DEVTEN=257`. Ladder pokes all logged; nothing reached the controller.

### Root cause candidate: the phone runs SuperSpeed everywhere except Linux (Live, 13:4x)

- Root hub `IOCTL_USB_GET_PORT_CONNECTOR_PROPERTIES` / `..._INFORMATION_EX_V2` (read-only; `scratchpad/hubports.ps1`): the 950 in W10M sits on **port 1 = USB3, flag OPERATING-AT-SUPERSPEED**, Type-C, **companion = port 6 (USB 1.1/2.0)**. Flash mode `0A02` also enumerated on port 1, so the UEFI flash app runs SuperSpeed too.
- So every working connection so far (W10M MTP, WPinternals, BootMgr) used the SuperSpeed lanes and never the D+/D- pins. Every failure was on port 6, the USB 2.0 side: the Linux-era `VID_0000` "Device Descriptor Request Failed" entries, and **11:35:52 today, when W10M itself lost its SS link, fell back to USB 2.0 and failed the descriptor request**. W10M's USB stack is known good, so the D+/D- contacts of the worn socket (or plug) are the prime suspect. Our Linux gadget is HS-only (`maximum-speed = "high-speed"`, no SS PHY), so it depends entirely on those pins.
- Next: in Linux, flip the plug 180° at the phone end (a C-to-C plug carries one D+/D- pair, so flipping moves it to the receptacle's other row, A6/A7 ↔ B6/B7) and try gentle pressure, watching port 6. Longer term: SuperSpeed in Linux (MSM8994 QMP SS PHY + HD3SS460 EN/AMSEL/POL + orientation from the UC120) avoids the D+/D- pins entirely.

### Owner decision: SuperSpeed route, no more plug handling (~13:45)

- Owner: "we go through the alternative route, that port is too finiky for me to touch anything". No flips, presses or re-plugs from now on. The USB 2.0 pins are written off; Linux has to use the SuperSpeed lanes the way W10M and UEFI do.
- 13:46:39 phone restarted (`0A02` blip at UEFI start, as at every boot) → 13:47:28 W10M MTP `0A00` on `Port_#0001`. Battery **50%** at 13:50 (MTP, power source battery): Linux drains it fast and this PC port does not charge it.

### SuperSpeed image v7 (built 13:5x)

- **HD3SS460 truth table** (TI SLLSEM7D Table 1, read from the datasheet PDF): `EN=L` → every port HighZ (standby). That is exactly the Linux state in the SD log (gpio8/9/10 `out low`): **the SS lanes were disconnected in every Linux boot so far.** `EN=H`: `AMSEL=L` → 2 ch USB SS + 2 ch alt mode, `AMSEL=M` → USB SS only, `AMSEL=H` → **4-lane DP, no USB**. `EN=M`: `AMSEL=L` → USB SS + AM from alternate GPU, `M` → USB SS + AM, `H` reserved. AMSEL/EN are 3-level inputs (V_IH = Vcc−0.4 V), POL is 2-level (V_IH 1.7 V). So **EN high + AMSEL low gives USB SS whether the PMIC GPIOs (vin-2) drive 1.8 V or 3.3 V**; POL selects the plug orientation.
- **Patch 0502** (new `drivers/phy/qualcomm/phy-qcom-qmp-usb-msm8994.c`, `CONFIG_PHY_QCOM_QMP_USB_MSM8994=y`): generic PHY for the first-generation MSM8994 QMP, ported from the vendor msm-3.10 `phy-msm-ssusb-qmp.c`. L28 1.0 V + L6 1.8 V (23 mA), SS PHY LDO gate, aux (1.2 MHz) + cfg_ahb clocks, `USB3_PHY`/`USB3PHY_PHY` BCR pulse, TCSR `0xfd4ab000` = 1 (vendor dwc3-msm "enable USB3 on the primary port"; old value logged), AHB2PHY one wait state, rev0/rev1 table by PCS revision ID (tables checked identical to the vendor ones: 48/47 entries; MSM8994 uses no misc/PLL-override set), SW reset release, SERDES+PCS start, pipe clock on, wait for PHYSTATUS. All in `.init`, so the PIPE clock runs before dwc3's soft reset. Bring-up gate: `phy_qcom_qmp_usb_msm8994.armed` (init returns -EPROBE_DEFER until set), sysfs `qmp_regs` / `qmp_poke`. `build-day1-efi.sh` now handles a patch that creates a file (`<file>.relumia-new` marker).
- **DT** `tools/linux/dts/cityman-usb-ss.dtsi`: QMP node `phy@f9b38000` (vendor `ssphy0` resources); `&usb3` drops `qcom,select-utmi-as-pipe-clk`; dwc3 `maximum-speed = "super-speed"`, `phys = <&usb3_qmpphy>`, `dis_u3_susphy`, no U1/U2 entry, `ref-clock-period-ns = 52`; HD3SS460 pinctrl `EN` output-high, `AMSEL` output-low (pull-up removed), `POL` output-low. Decompiled DTB checked.
- **init v7**: snapshot + SD log `pre` → arm the PHY + re-probe `f9200000.usb` → snapshot + SD log `arm` → RNDIS gadget → POL ladder L/H/L/H via gpio sysfs (pmi8994 gpio8), 12 s each with a UDC re-bind → SD log `post` → live loop that keeps alternating POL every 30 s while not attached. PMIC writes: gpio8 only (lane orientation). No eMMC, no charger register.
- `vmlinuz.efi` `90527c3d1cc2ec73cdffebf2229fcaf7422b3362aa08d6758c7c395c0d53b033`, `cityman.dtb` `2914e58818af3749bc354b4608a5fc7976e680b73ad42e67279f26087462ec72` → **`dumps/wpinternals/efiesp-cityman-ss7.bin` `04c021d81853184074ecddaea763e8625b4bbc46291acd5d048629304b1a280a`** (repacked from the live diag6sd image; 152 other entries byte-identical, `SbcpFlightPolicy.p7b` present).

### Flash attempt 13: SuperSpeed v7

- W10M session up since 13:47:28 with no drop. Watcher `-Now -Image efiesp-cityman-ss7.bin -Sha256 04c021d8…` started.
- 13:51:44 `-Now` → reboot request honoured: W10M left 13:52:10 (~20 s) → `0A02` on `Port_#0001` 13:52:20 → `Mode: Flash` → EFIESP target found → write → `Rebooting phone` 13:52:22, watcher exit 0. **EFIESP = `efiesp-cityman-ss7.bin`.** Owner asked to pick the Linux entry and photograph the screen after ~2 min.

### SS v7 first boot: kernel Oops → boot loop (13:53–13:56; Live, owner photos)

- The boot menu defaults to Linux, and every boot crashed and restarted: `0A02` UEFI blips at 13:53:04, 13:53:43, 13:54:22, 13:55:03, 13:55:44 (39 s cycle). Owner photo of the panic: **`Oops` in `qcom_find_src_index+0x38/0x64` ← `_freq_tbl_determine_rate` ← `clk_rcg2_determine_rate` ← `clk_core_round_rate_nolock` ← `clk_round_rate` ← `qmp_msm8994_init+0xa4` ← `phy_init` ← `dwc3_core_init` ← `dwc3_probe` ← `drivers_probe_store`** (the init's arm step), at t≈4.43 s, then `Kernel panic - not syncing: Oops: Fatal exception`, `Rebooting in 5 seconds`.
- Cause: **a mainline bug**. `gcc-msm8994.c` `usb3_phy_aux_clk_src` has a frequency table but no `parent_map`, so any rate request on it dereferences NULL. No PHY register had been touched yet (the rate request is the driver's first hardware-related call after the regulators). 13:56:34 owner picked Windows Loader on the menu → W10M `0A00`, loop broken.

### SS v7b (built ~13:58)

- **Patch 0503**: `usb3_phy_aux_clk_src.parent_map = gcc_xo_gpll0_map` (its only parent is XO = source 0). Also unfixed in mainline but unused by us: `pcie_0/1_aux_clk_src`, `pcie_0/1_pipe_clk_src`, `tsif_ref_clk_src` (same missing map).
- Patch 0502: one `dev_info` per init step (regulators, clocks, aux rate + BCR pulse, TCSR read/value, AHB2PHY, revid, tables, start + pipe clock); init raises printk to 7 while arming, so a crash photo shows the last step.
- init: **crash-loop breaker**. `relumia/arm-pending` is written on the SD card before arming and removed once arming returns. A boot that finds it renames it `arm-crashed-up<s>` and skips arming (SAFE MODE line on screen), so a crash costs one reboot, not a loop.
- `vmlinuz.efi` `0466b38fde0650c2ca0a72d9959fc8a3343edc2e9ea313b7ecb51db9d0e4348b`, `cityman.dtb` unchanged `2914e588…` → **`dumps/wpinternals/efiesp-cityman-ss7b.bin` `4e76b0b05249e23a8cc02b6c708651232c450df29467f1db81321f999c454434`** (from ss7; 152 other entries byte-identical, policy present).
- v7 SD log `ss-19700101-000003-up3-pre.txt` (pulled 14:02; the RTC is unset, so every loop wrote the same name): the SD card is mounted by t≈3 s, so the breaker works. QMP registered and deferred as designed (`init held until armed`, `-517`). **HD3SS460 pins came up `open-drain`** (gpio8 `out low pull-down open-drain`, gpio9 `out low no-pull open-drain`, gpio10 `out high pull-up 30uA open-drain`; v6 showed push-pull). The pinctrl keeps the firmware's buffer type, and the UEFI USB stack (the `0A02` blip at every boot) presumably sets it. Open-drain POL "high" would just float against its 10 µA pull-down, so the flip could never take effect.

### SS v7c (built 14:03)

- DT: `drive-push-pull` on POL/AMSEL/EN. init: SD log names carry the boot id (`ss-<boot_id[0:8]>-up<s>-<phase>.txt`), raw PMI8994 GPIO rows `0xC340/C440/C740/C840/C940` (gpio4/5/8/9/10 MODE/VIN/PULL/OUT_CTL/EN) in the log.
- `vmlinuz.efi` `98bae6080d9bd44f3f27d6419519eb1c846c6f491628ccc3a0bcdccccc85c5ea`, `cityman.dtb` `f6c6fc7ec1eed3342381b0a82a83eb0bb159074446875f36d8a8fa5fe268b63b` → **`dumps/wpinternals/efiesp-cityman-ss7c.bin` `36402b05ef95a3921c565f81673a9853a13dfa9cf6fd4f23c6edd3355b048718`** (from ss7b; 152 other entries byte-identical, policy present). ss7b never flashed.

### Flash attempt 14: SS v7c

- W10M up since 13:56:34, no drop seen; battery 54% (14:03, on battery). Watcher `-Now -Image efiesp-cityman-ss7c.bin` started 14:04.
- 14:04:03 W10M left (reboot request honoured) → `0A02` on `Port_#0001` 14:04:12 → `Mode: Flash` → EFIESP written → `Rebooting phone`, watcher exit 0. **EFIESP = `efiesp-cityman-ss7c.bin`.**

### SS v7c first Linux boot: **USB works, at SuperSpeed** (14:04–14:06; Live)

- **14:04:58 `VID_1D6B&PID_0104` on `Port_#0001` [OK]**: the RNDIS gadget enumerated, the first time any Linux USB device has been seen from this phone. Root-hub IOCTL: port 1 `OPERATING-AT-SUPERSPEED`, device SS-capable. `ping 172.16.43.1` 3/3 (<1 ms); the PC got `172.16.43.3` from the phone's udhcpd (the 830's 172.16.42.0/24 untouched). `tools/shell.py` telnet works.
- PHY init, every step logged: regulators → clocks → aux 1200000 Hz + BCR pulse → **TCSR `0xfd4ab000` read `00000000`, wrote 1** (the firmware leaves USB3 deselected; the vendor dwc3-msm write is required) → AHB2PHY → **revid `10000001` (rev1 table)** → start + pipe clock → `pcs_status=a6a6a6a6` (PHYSTATUS clear), no timeout. dwc3 `GSNPSID=5533250a` (2.50a), `GUCTL=0d008010`, `GFLADJ=0c8000a0`.
- **Orientation:** POL low → LTSSM stuck in `Compliance` (`GDBGLTSSM=02800042`) for 12 s. **POL high → `configured`, `U0`, `super-speed` within 1 s** (`GDBGLTSSM=00000042`, PCS `84848484`). The init logged `*** ATTACHED configured super pol=high ***`. So for this plug orientation, gpio8 (POL) must be high. The UC120 (CC) driver will have to set it in the future.
- Lane-switch pins in push-pull now: gpio8 out low→high (ladder), gpio9 out low (AMSEL), gpio10 out high (EN). SD logs `ss-df40dcb2-up3-pre`, `-up4-arm`, `-up20-post`.
- **Confirms the root cause:** the 950's USB 2.0 D+/D- path is bad. W10M, UEFI and now Linux all work over the SuperSpeed lanes.
- **Bulk data test (14:1x):** 128 MiB of `/dev/urandom` from tmpfs, served by busybox `httpd` on 172.16.43.1:8080 and fetched with `curl`: **134217728 bytes in 2.40 s = 56 MB/s (~450 Mbit/s), SHA-256 identical on both ends** (`8fb24efa…`). That is beyond what USB 2.0 manages in practice, so the data really goes over SuperSpeed, and nothing was corrupted. httpd stopped and the file deleted afterwards.
- **Screen read over USB (14:09):** `/dev/fb0` (efifb 1080×1920, 32 bpp, stride 4320) copied with `dd` in the background (a plain `cat` over telnet stalls on the uncached framebuffer), served by busybox httpd, fetched in 0.17 s and converted to PNG (scratchpad only). It shows `*** ATTACHED configured super pol=high ***` and the live line `[ 275s] configured U0 p=h0 c=1`. Photos aren't needed for Linux diagnostics any more. Noise to fix: every probe of i2c_qup f9923000/f9924000/f9927000/f9928000/f9963000/f9967000 logs "tx channel not available" at error level (no BAM DMA), which crowds the console.
- **Host tools (14:1x):** `tools/shell.py` `run_command()` stopped reading as soon as the shell's echo of the command line arrived, because that echo contains the end marker too. Any output slower than a few ms was lost: `push.py`'s md5 check always saw `''`, and some diag reads came back empty. Fixed: the end marker now counts only alone on its own line. Verified: a 4 MiB file through `push.py` (md5 ok) and back through `pull.py`, SHA-256 identical. 8 CPUs online (`0-7`). Sanitized boot log archived as `docs/dmesg-first-boot.txt` (SD card RCA redacted).

### Step 4 from Linux: raw eMMC backup over SuperSpeed RNDIS (14:17–; Live)

- New `tools/dump_block.py`: it refuses if any partition is mounted, runs `blockdev --setro` on the device, then streams `dd if=<dev> bs=4M | tee <fifo> | nc -l -p 26` with `sha256sum` reading the fifo on the phone. The PC hashes what it receives and keeps the file only if both SHA-256 values agree. No eMMC writes; RPMB not touched.
- Layout (Live): `mmcblk1` = 61071360 sectors (31,268,536,320 bytes), 40 GPT partitions; nothing mounted.
- 14:17 `mmcblk1boot0` and `mmcblk1boot1` (4 MiB each, `force_ro=1`): both OK, phone and PC hashes identical. Copies in `backups/950xl-2026-12-15-linux/` (gitignored).
- 14:18 full `mmcblk1` dump started.
- 14:17:47–14:50:19 full `mmcblk1`: **31,268,536,320 bytes in 1969 s (15.9 MB/s), phone SHA-256 = PC SHA-256 = `99a8b6f6…`**, 7455 × 4 MiB records. The bottleneck was the phone-side `sha256sum`, running on one core with no cpufreq (other cores ~75% idle), not USB. No mmc/I/O errors in dmesg; nothing mounted. Image: `backups/950xl-2026-12-15-linux/mmcblk1-full.img` (+ `.sha256`).
- 14:50:44 `sync; reboot -f` from the telnet shell → link down. The owner picks Windows Loader to charge in W10M. In parallel the PC re-hashes the saved image from disk (readback pass).
- 14:52 W10M back up (`0A00` on port 1, the owner picked Windows Loader). Battery **42%** (MTP; source reported as battery: the slow charge seen on this port). Phone left to charge; everything below is PC-only, working on the image.
- **Readback pass:** `sha256sum -c` of the image and both boot partitions from the PC disk: all OK (14:50:56–14:52:06). **Step 4 verification satisfied:** phone read hash = streamed hash = readback hash.
- **GPT** (`tools/windows/split-gpt.py`, new, read-only): primary header CRC and entry-array CRC OK; backup header at the last LBA, CRC OK, entries identical to primary. 40 partitions, each hashed. Standalone copies of all but `MainOS`/`Data` (which stay in the full image) + `gpt-primary.bin`/`gpt-backup.bin` in `backups/950xl-2026-12-15-linux/partitions/` with `SHA256SUMS`. **Live `EFIESP` hash = the flashed `efiesp-cityman-ss7c.bin` (`36402b05…`)**, a cross-check of the flash path.
- **UEFI** partition is byte-identical to the stock FFU (`RM1116_1078.0053.10586…`).
- **PLAT** differs from the FFU, but only in Windows runtime data (registry hives, BCD, a servicing session/manifest cache). **All 12 ACPI tables (`ACPI/*.acp`, `dsdt.aml`, `ssdt.aml`) are byte-identical to the FFU's**, so `docs/cityman-hardware-map.md` (built from the FFU DSDT/SSDT) holds for this unit (Live). All 12 tables decompiled with `iasl` → `dumps/acpi/` (gitignored), with `PROVISION/BATTERY.PROVISION` (battery profile, for #11), `UEFI_CFG.TXT` and `pconf.bin`.
- **MainOS** (LBA 344064, 5775360 sectors; build 10.0.15254, newer than the FFU's 10586): `extract-mainos.ps1` gained `-ListTo`, and its default DiscUtils path now points to `vendor/wpinternals-3.0-build`. Results:
  - 16549 files listed → `dumps/w10m/mainos-all-files.txt`; 2989 driver/firmware-type files → `all-driver-firmware-files.txt`.
  - Hives `SYSTEM`, `SOFTWARE`, `DRIVERS` → `dumps/w10m/files/`.
  - 20 firmware/calibration files → `dumps/w10m/firmware/` (+ `firmware-SHA256SUMS`):
    - subsystem images, all single-file 32-bit QDSP6 ELF `.mbn` (mainline `qcom_mdt_loader` takes them whole): `qcadsp8994.mbn` (ADSP, 10.1 MB), `qcdsp28994.mbn` (modem, 56.3 MB), `qcdsp1v28994.mbn` (MBA, 372 KB), `qcvss8994.mbn` (Venus, 1.0 MB), `qccpe8994.mbn` (WCD9330 CPE, 447 KB)
    - Wi-Fi: `Drivers/qwlan30.bin` (1.07 MB, `QCAWPM` header) + `bdwlan30.bin` (board data)
    - BT: `rampatch_tlv_3.0/3.2.tlv` + `nvm_tlv_3.0/3.2.bin` (QCA6174 3.x)
    - display: `ColorData.bin`
    - audio: 9 × `*_cal_8994.acdb`
  - Not found in MainOS: Adreno 430 PM4/PFP microcode (mainline uses linux-firmware's `a420_pm4.fw`/`a420_pfp.fw` for A430).
- **Stock BCD archived** from the never-written `BACKUP_EFIESP` → `backups/950xl-2026-12-15-linux/stock-bcd/` (+ SHA256SUMS). Only a `Windows Loader` entry; no testsigning/nointegritychecks elements, no custom entries. Its FAT timestamp is 10 Dec 18:00, so W10M itself may have rewritten the hive since the factory, but nothing custom is in it.
- **`docs/board.md` populated** with the ACPI and Windows columns. Findings, all from live ACPI or MainOS:
  - Wi-Fi is QCA6174 **on PCIe** (`PCI0` @ `0xF8A00000`); BT is on `UAR8`.
  - The sensor bus (BLSP1 QUP5 `0xF9927000`) is **not in ACPI**: Windows reaches the sensors through `SEN1`.
  - SLIMbus is at `0xFE12F000`/`0xFE1AF000`.
  - A second, HS-only USB controller `UFN1` sits at `0xF9A55000`.
  - The UC120 is a Lattice iCE5LP (`ice5lp_2k.sys`), and the HD3SS460 has a Windows `typecmux.sys`.
  - The Step 4 tasks are complete, with closing evidence in #4.

## 15 Dec 2026 (afternoon): Step 7, live hardware bus audit (#7)

- ~16:05 owner restarted the phone from W10M (battery **83%**, charged on the PC port 14:52–16:00); the boot menu defaulted to Linux. Shell up at `172.16.43.1`, uptime 40 s. The PC got `172.16.43.3` on the RNDIS link ("Ethernet 5").
- Busybox already has `i2cdetect`/`i2cget`/`i2ctransfer`/`devmem`/`hexdump`, so no extra helper binaries are needed. New `tools/phone/audit.sh` (passive: sysfs/procfs/debugfs reads, no I2C transfers, no writes) pushed with `tools/push.py`.
- **First run reset the phone** (telnet connection reset; `panic=5` brought it back into Linux by itself, ~45 s). Re-run section by section: system, probe, i2c, irq, classes, dmesg, regulators all fine; **SPMI section reset it again**.
- New `tools/phone/spmi-ids.sh` streams `T <sid> <peripheral>` before each read: **the reset is a read of SID 0 peripheral `0x00`** (offset `0x0000`-`0x0005` through the `0-00` regmap debugfs), on the very first read. Not a real peripheral (REVID is `0x01`). With `0x00` skipped, all 4 SIDs (`0x01`-`0xFF`) read cleanly: **216 peripherals**. Some PPIDs in SID 2 (`0xF9`/`0xFA`) answer `transaction denied (0x5)` (logged, no reset). `audit.sh` now starts at `0x01`.
- `clk_summary` and the full TLMM `/sys/kernel/debug/gpio` dump (146 pins, no `gpio-reserved-ranges` in the cityman DT) read fine: **no reserved-pin trap on this unit**.
- Raw output in `dumps/audit/` (gitignored): `safe/`, `full/`, `spmi-ids.txt`, `clk.tar`.
- **Finding: no I2C or SPI bus is actually up.** `devices_deferred` lists all six QUP I2C controllers and the SPI controller. Both BLSP BAM DMA engines fail with `-22` (`f9904000`, `f9944000`): `msm8994.dtsi` gives them `bam_clk`, so `bam_dma` ignores `qcom,num-ees = <4>` and reads `NUM_EES` from `BAM_REVISION` (offset `0x1000`), which yields 0 → `bam_init()` returns `-EINVAL`. `i2c-qup`/`spi-qup` then get `-EPROBE_DEFER` for their `dmas` forever; every retry prints `tx channel not available` (90 by 52 s uptime). `board.md`'s earlier "probed" for the I2C rows was wrong.
- Also in `msm8994.dtsi`: `blsp1_i2c5` points its `dmas` at `blsp2_dma` 20/21 (BLSP1 QUP5 belongs to `blsp1_dma`).
- **Fix (overlay `tools/linux/dts/cityman-blsp-pio.dtsi`):** drop `dmas`/`dma-names` from `blsp1_i2c1/2/6`, `blsp2_i2c1/5`, `blsp2_spi4` (FIFO/PIO mode). Keep `blsp1_i2c5` (sensor bus) **disabled**: it is the one QUP Windows does not own (sensors go through `SEN1`), so an apps access could hit a DSP-owned XPU at boot and crash-loop. Keep `vreg_lpddr_1p1` (FAN53526 at IC11 `0x6c`, **LPDDR 1.1 V**) **disabled**: `CONFIG_REGULATOR_FAN53555=y` would otherwise bind and apply constraints on the RAM rail. Config: `CONFIG_DEVMEM=y` (busybox `devmem` for read-only register peeks).
- Build: `vmlinuz.efi` `19985c24c4f4fd3804b77922c5f19a88ac87c1671b6e9a94bb090d3354dcf1cf`, `cityman.dtb` `82c3c9cca4bb42c561caf1c29a94deddb49bbca3642fc3c62d8d82cb0b979fb0` → `dumps/wpinternals/efiesp-cityman-pio.bin` **`3d46d9512fc6d02a5562296d62e8f18d2489b4ac4bd9909ca2e3dbd34d738300`** (from ss7c; 152 other entries byte-identical, `SbcpFlightPolicy.p7b` present).
- **New deploy route: write EFIESP from Linux** (`tools/write_efiesp.py`). It refuses unless the image is exactly 16 MiB, exactly one partition is `PARTNAME=EFIESP` at start 286720 / 32768 sectors (Step 4 GPT), it is unmounted, and its live SHA-256 equals the expected current image. Then: push + on-phone hash check, `dd conv=fsync`, drop caches, re-read and compare. It never reboots. The full eMMC backup (Step 4) and the W10M/WPinternals path stay as the recovery route.
- 16:30:31 first `write_efiesp.py` run **refused**: live EFIESP `f74af4ca…` ≠ ss7c `36402b05…`. Dumped it (`dump_block.py`, phone = PC hash) and diffed with mtools: only `EFI/Microsoft/boot/BCD` changed, plus new `bcd.LOG` and `FveEnableSvc.log`. That is the W10M boot at 14:52 (Boot Manager rewrites the BCD each boot). Repacked from the **live** image instead, so W10M's current BCD is kept: `efiesp-cityman-pio.bin` `69fbdac66f881a66e6ac611da1374bad322b96074ad7691b62bb23aa8bafff07` (154 other entries identical, policy present).
- 16:30:58 second run: `dd` got `EPERM` (0 records out, read-back = old hash, **nothing written**). `dump_block.py` had left the partition `--setro`, and busybox `blockdev` takes one device per call, so the combined `--setrw` was ignored. Fixed in `write_efiesp.py` (separate calls + `--getro` check).
- 16:31:11 third run: **EFIESP written from Linux and verified** (read-back `69fbdac6…`). 16:31:16 `reboot -f` → 16:32:17 shell up on kernel #16.
- **I2C/SPI live on #16:** `devices_deferred` empty; `i2c-0`…`i2c-4` = I2C1 `f9923000`, I2C2 `f9924000`, I2C6 `f9928000`, I2C7 `f9963000`, IC11 `f9967000`; SPI `spi0.0` (UC120, no driver). `tx channel not available` now once per bus at probe instead of a retry loop.
- New `tools/phone/i2c-id.sh` (ID-register reads + `i2cdetect -r`, no register writes):
  - I2C1 `0x4b` **Synaptics RMI4 answers**: page 0, PDT top entry function `0x34` (F34), query base `0x2f`, control `0x0d`, `0xed` = `0x41`. `i2cdetect`: only `0x4b`.
  - I2C2: nothing answers (`0x40` TAS255x NAK). SDA/SCL (TLMM 6/7) both read **low**: pull-up rail unpowered.
  - I2C6: nothing answers (`0x28` PN547 NAK; needs VEN). Lines idle high.
  - I2C7: every transfer **times out**. SDA/SCL (TLMM 43/44) both read **low**: pull-up rail unpowered. The scan was stopped.
  - IC11: **`0x60` answers; `0x6c` does not**. Lines idle high. `0x11` Si4705 NAK (reset TLMM93 held low).
- **IC11 `0x60` = Fairchild FAN53526**: ID1 `0x81` (vendor Fairchild, die 01), ID2 `0x08` (rev 08), MONITOR `0x85` (PGOOD). VSEL0 = VSEL1 = `0xd9` → enabled, NSEL 89 → **1.15625 V**. CONTROL `0x82`. The upstream octagon DT describes this regulator as `fan53526a@6c`, "LPDDR 1.1 V", fixed 1.100 V: **wrong address**, and a constraint 56 mV below what the firmware runs. A driver bound at the right address would lower the RAM rail at boot. The node stays disabled here.
- ACPI `EGP0` (`MSHW1008`) is the `0x6c` client: an I2C resource plus ~16 PMIC/TLMM GPIOs (the same pins as the keys and hall sensors). Purpose unknown; it does not answer on Linux.
- `s2: disabling` at ~32 s every boot: regulator late cleanup switches off **PMI8994 S2** (SPMI `pmic@3`, `regulator.17`, GFX rail). Harmless while the GPU is unused; `clk_ignore_unused`/`pd_ignore_unused` don't cover regulators.
- **Keys (ACPI `BTNS`, ACPI0011):** power = PON KPDPWR, vol− = PON RESIN, vol+ = PM8994 GPIO3, camera shutter = GPIO4, camera focus = GPIO5, all three GPIOs with pull-ups (Windows pin `0x600 + 8·(n−1)`). Hall sensors (`HALL`, `MSHW1015`): TLMM 42/75 with **pull-ups** in ACPI; the DT has them `GPIO_ACTIVE_HIGH`, no pull.
- **Live on #16 (before the fix):** opening `/dev/input/event1` showed **`KEY_VOLUMEUP` held from boot and auto-repeating every 40 ms**. PM8994 GPIO5 had a 10 µA pull-down and read low: the active-low "Camera Focus" key, which the DT maps to `KEY_VOLUMEUP`. `pm8994_resin` was `status = "disabled"` in the live DT, so there was no volume-down device. Both hall switches report closed (`SW_LID`=1, `SW_MACHINE_COVER`=1).
- **Fix (overlay `cityman-keys.dtsi`):** pinctrl for PM8994 GPIO3/4/5 (input, 30 µA pull-up, S4 domain), camera focus → `KEY_CAMERA_FOCUS`, `pm8994_resin` okay. Build `cityman.dtb` `6e0645b2ef392462a3402b0264a88cb2a12927010f27cb4b4692edaf7ad17b60`, `vmlinuz.efi` `b6899b2ff890f69323bc5961cbe3f00cc8b33b516a66036524b4a2629b296d86` → `efiesp-cityman-keys.bin` `c1f96f2e8e3c06b85aca318b6e079541b6339c3455ad9a8b6f6ae170955ae2b0` (from the live pio image; 154 entries identical, policy present). 16:41:10 written from Linux and verified; 16:41:15 reboot → 16:42:12 up.
- **Live after the fix:** `pm8941_resin` input device present (`KEY_VOLUMEDOWN`); `gpio-keys` advertises `KEY_CAMERA_FOCUS`; GPIO3/4/5 all `in high, pull-up 30uA, vin-2`; **no key events while idle** (stuck key gone).
- **I2C7 pull-up rail:** the ACPI PEP package of the I2C7 controller itself votes `PPP_RESOURCE_ID_LVS2_A` (+ `SMPS4_A`), and so does `APS1`. LVS1 is voted only by the cameras (`CAMP/CAMS/CAMF/CAMT`); I2C1/2/6/IC11 vote no rail. In Linux both `lvs2` instances (RPM and SPMI) were off. Overlay: `&vreg_lvs2a_1p8 { regulator-always-on; }`. `efiesp-cityman-lvs2.bin` `c4fa05faf3d3e6a61328dc10dd66c63e5823ce4ff70017fec8bfbf17210fb0d5` (dtb `5c8851f0…`), 16:46:21 written from Linux and verified, 16:47:17 up.
- **Live with LVS2 on:** I2C7 SDA/SCL idle high; **APDS-9930 at `0x39` answers, ID register (`0x92`) = `0x39`** (APDS-9930). `i2cdetect -r`: only `0x39`; `0x2c` (AD7147 in the DT, not in ACPI) does not answer.
- **Sensor bus (BLSP1 QUP5) checked before enabling it:** pins TLMM 23/24 were plain GPIOs (no other master had muxed them). With the BLSP1 AHB clock kept awake by an I2C1 transfer, `devmem` read QUP5 `QUP_STATE` = `0x1C` (same as QUP1), then a same-value write of `QUP_CONFIG` (`0x0`) went through, with no XPU fault and no reset. So the apps CPU can drive it, and the overlay enables it in PIO mode. `efiesp-cityman-sens.bin` `6815a99e777483765128b460aa70d4ad16a73acceff37d3523ad34ffed931665` (dtb `807982ae…`), 16:48:53 written from Linux and verified, 16:49:49 up. Bus numbers shift: sensor bus = `i2c-2`.
- **Live sensor IDs:** AK09912 at `0x0c`: WIA1/WIA2 = `0x48`/`0x04` (AK09912). ZPA2326 at `0x5c`: `0x0f` = `0xb9` (ZPA2326). `0x68` answers, but `WHO_AM_I` (`0x75`) = `0x00` (an MPU6500 returns `0x70`, even asleep); reg `0x00` = `0xab`, every other register read 0. **The IMU's identity is unverified** (the DT's `invensense,mpu6500` is not confirmed). Windows drives sensors through the ADSP (`qcSensors8994.dll`, `SscAlgorithmBridge8994.dll`); no chip list in MainOS.
- Battery from Linux (read-only): PMI8994 FG `MONOTONIC_SOC` (`0x4009`) = `0xcc` → **≈80%** at 16:51 (83% at 16:05 in W10M).
- Key press test: capture armed on every boot since 16:42; no presses yet (owner busy).
- **BAM root cause (16:51, `devmem`, BLSP1 AHB awake):** BLSP1 BAM `BAM_REVISION` at the v1.4 offset `0x0004` = `0x0083A417` (NUM_EES = 4), `NUM_PIPES` at `0x003C` = `0x070C0018` (24 pipes), `CTRL` = `0x00020002`. The v1.7 offsets `0x1000`/`0x1008` and the v1.3 offsets `0xF84`/`0xFBC` read 0. So `msm8994.dtsi`'s `qcom,bam-v1.7.0` is the wrong layout for the BLSP BAMs. Overlay: both set to `qcom,bam-v1.4.0`. `efiesp-cityman-bam14.bin` `dbacb23c851d8c3119891cab7452a69138a7e11db18e573b56048f923d327705` (dtb `06e25fcd…`), 16:52:56 written from Linux and verified, 16:53:52 up: **both BAMs probe** (`bam-dma-engine` bound, `dma0chan*` registered, IRQ SPI 238/239), no errors. The QUPs stay in PIO until DMA transfers are tested.
- 16:55–16:56 **key press test** (owner, on kernel with `cityman-keys.dtsi`; events in uptime seconds): vol+ `KEY_VOLUMEUP` 199.83 → 200.10 (gpio-keys); vol− `KEY_VOLUMEDOWN` 201.98 → 202.20 (`pm8941_resin`); camera half press `KEY_CAMERA_FOCUS` 204.18 → 205.77; full press: focus 206.25, `KEY_CAMERA` 206.36 → 207.25, focus released 207.32 (two-stage order correct); power `KEY_POWER` 210.37 → 210.63 (`pm8941_pwrkey`). **All five keys verified live.** Note: `gpio-keys` has `autorepeat`, so held camera keys repeat every 40 ms.
- Owner: **no cover on the phone**. So both hall switches reporting closed = inverted polarity. Overlay (`cityman-keys.dtsi`): TLMM 42/75 `bias-pull-up` (as ACPI `HALL`) and `GPIO_ACTIVE_LOW`. `efiesp-cityman-hall.bin` `5ffbfc81cf96171e049d71e0cdb0b91b75c92c68bcd49a9ebbd577534e0bb545` (dtb `41ae5024…`), 16:57:59 written from Linux and verified, 16:58:55 up. Live: both pins `in high, pull up`; opening the hall input device now reports no switch events (both 0 = open), where it reported `SW_LID`=1 and `SW_MACHINE_COVER`=1 before. The closed state (magnet) is not tested yet.

## 15 Dec 2026 (evening): touch (#10)

- Config: `CONFIG_RMI4_CORE/I2C/F11/F12=y`; **F34 (firmware flashing) and F54 left out on purpose**. `vmlinuz.efi` `ccb4f74a7c1cee1614b1ce9b32f823d0d90d6cda2349a38f7af742ca557428e3` (dtb unchanged `41ae5024…`) → `efiesp-cityman-touch.bin` `5a638bff84ca229a4b46956335ac6884d6fca503084be9925b5133e124d8a7e9` (from the live hall image; 154 entries identical, policy present). 17:03:10 written from Linux and verified, 17:04:06 up.
- **Live:** `rmi4_f01: found RMI device, manufacturer: Synaptics, product: S3708AR, fw id: 2097354` → input "Synaptics S3708AR" (`event0`), IRQ TLMM77 (edge falling), F01 + F12. `vdd`/`vio` supplies are not in the DT (dummy regulators); the controller runs on what UEFI left on (ACPI `TSC1` votes LDO22 3.0 V, reset TLMM38 high).
- **Owner touch test (17:06, uptime seconds):** taps top-left (106,141), top-right (1315,86), bottom-right (1306,2442), bottom-left (75,2471); a swipe from y 2559 to 1058 (62 reports in 0.85 s). Five contacts with tracking IDs 0–4, `BTN_TOUCH` down/up, plus pressure, touch major/minor and orientation. **Axes match the portrait panel (0–1440 × 0–2560, origin top-left); no swap or inversion needed.** Raw events in `dumps/audit/touch-1706.txt` (gitignored).

## 15 Dec 2026 (evening): CPU clocks and voltages (#19)

All register access is `devmem` from the Linux shell; register maps from the downstream angler 3.10 kernel (`clock-cpu-8994.c`, `msm8994-regulator.dtsi`, `msm8974-tsens.c`, AOSP `kernel/msm`, kept in gitignored `vendor/ref-msm8994/`).

- **UEFI hand-off (Live, read-only, `tools/phone/cpuclk-read.sh`):**
  - The PLL0s are locked with L = 80, giving a VCO of 1536 MHz. The CCI PLL has L = 28.
  - **A53** cluster: L2CCC mux `0xf900d054` = `0x80000004` (hf mux to lf mux, lf mux to PLL0 post-divider), `USER_CTL` post-div ÷2. That is **768 MHz**, with **S8 = 1.000 V**.
  - **A57** cluster: same mux setting, post-div ÷4. That is **384 MHz**, with **S11 = 0.900 V**.
  - Both voltages equal the downstream per-corner ceiling for that frequency: A53 768 MHz is corner 7 (1.000 V), A57 384 MHz is corner 5 (0.900 V). So UEFI runs open loop at the ceiling. All 8 cores are up through PSCI 1.0.
- **TSENS (Live, `tools/phone/tsens.sh`, read-only):** 16 sensors with this unit's 2-point fuse calibration. Idle reads 49–54 °C at 768/384 MHz (no cpuidle, so WFI only).
- **Post-divider test (17:17):** run pinned to CPU4: A53 lf mux to XO, `USER_CTL` ÷2 to ÷4, lf mux back. A53 halved (shell loop 2.41 s to 4.85 s per 100k), then restored. No crash.
- **Kernel with `cityman-cpufreq.dtsi`** (S8/S11 constraints, `regulator-virtual-consumer` test handles): vmlinuz `007a6b12…`, dtb `ba846e3a…`, `efiesp-cityman-vreg.bin` `b592e9da78d93c1b9e01adfc6df71711e293bdbe9a1a0b0f2cb84c1d80700358`. Written from Linux 17:19:45, up 17:20:40. Rails unchanged at boot (S8 1.000 V, S11 0.900 V).
- **A53 to 1536 MHz (17:21):**
  - S8 set to 1.100 V, then 1.180 V (read back from the PMIC). The A53 hf mux set to PLL0 direct (`0x8000001C`).
  - The shell loop took exactly half the time.
  - 4-core stress (`stress.sh`: 4 rounds of SHA-256 of 32 MB per core) passed, all hashes identical. **TSENS max reached 76 °C within seconds.**
- **A57 to 768 MHz (17:22):** S11 set to 1.000 V, post-div ÷4 to ÷2. 4-core stress passed.
- **A57 to 1536 MHz (17:22):** S11 set to 1.100 V, then 1.160 V, hf mux to PLL0 direct. A single-core run passed; TSENS max 73 °C.
- **Measured clocks (`tools/phone/src/mhz.c`**, a dependent-add chain timed with the arch timer): A53 1534 MHz on all four cores, A57 1491–1529 MHz. **Both clusters ran at 1536 MHz on Linux.**
- **17:23 restored to 768 MHz on both clusters** (frequency first, then S8 = S11 = 1.000 V). Measured 767 MHz on CPU0 and CPU4. TSENS max 58 °C.
- **Conclusions:**
  - HLOS can write S8 and S11 directly over SPMI.
  - The mux and post-divider semantics match downstream.
  - The A57 mem-acc registers read 0 from non-secure (downstream writes them with `scm_io_write`), so their real state is unknown; the stress tests passed anyway.
  - **No thermal throttling exists yet, so nothing may run at 1.5 GHz unattended** until TSENS and a cooling device are in place.
- **cpufreq kernel** (patch 0010 `clk-cpu-8994`, a mux/post-divider-only cluster clock driver; `cityman-cpufreq.dtsi` clock node + OPP tables + `cpu-supply`; `CONFIG_MODULES=y` with `CPUFREQ_DT=m` and `QCOM_CLK_CPU_8994=m`, default governor userspace, `EFIVAR_FS` pinned `=y`): vmlinuz `6468d540…`, dtb `486b4141…`, modules `clk-cpu-8994.ko` `e4b29b4b…`, `cpufreq-dt.ko` `a1a08d69…`. `efiesp-cityman-cpufreq.bin` `f03ac508295616244b047ff4625a9d1fd66b889dd01154c633e33da02a36854f`, written from Linux 17:32:08 and verified, up 17:33:04 (boots fine without the modules).
- 17:33:10 `insmod clk-cpu-8994.ko`: `a53_cluster: PLL0 VCO 1536 MHz, running 768 MHz`, `a57_cluster: … running 384 MHz`. 17:33:14 `insmod cpufreq-dt.ko`: `policy0` (CPU0-3) and `policy4` (CPU4-7), each offering 384000 768000 1536000 kHz, governor userspace, boot rates kept.
- **17:33:25 every transition verified** (`tools/phone/cpufreq-test.sh`: what cpufreq reports, the rail read back from the PMIC, the clock measured by `mhz`):
  - A57: 768 MHz at S11 1.000 V (measured 767), 1536 at 1.160 V (measured 1534), 384 at 0.900 V (measured 383).
  - A53: 1536 MHz at S8 1.180 V (measured 1534), 384 at 1.000 V (measured 383), 768 at 1.000 V (measured 767).
- **17:33:57 DVFS under load** (`tools/phone/dvfs-torture.sh`): SHA-256 stress on all 8 CPUs while both policies hopped 384/1536/768/1536/384/768 every 0.2 s. **All 32 hashes correct.** TSENS max went 70 → 76 → **95 °C** within about 2 s; the 80 °C guard pinned both policies to 384 MHz, and the max was 61 °C three seconds later. **All 8 cores at 1536 MHz overheat in seconds: thermal throttling (TSENS driver + cooling maps) must come before any governor other than userspace.** For reference, the ACPI thermal zones' `_PSV` values are 65–95 °C, and `_CRT` reaches 105–115 °C on the die-level zones.
- **Thermal kernel** (patch 0011 adds `qcom,msm8994-tsens` to mainline `tsens-v1.c`: 16 sensors, SENSOR_EN bits 3..18, two-point calibration with unshifted bases; `cityman-thermal.dtsi` adds a QFPROM nvmem node and cells, the TSENS node with no uplow IRQ (polled), and 8 CPU zones on s7..s10 and s13, s14, s15, s6 (passive 80 °C cooling the cluster's cpufreq device, critical 110 °C) plus GPU s12 and memory s2 critical-only zones; `QCOM_TSENS=m`, `NVMEM_QCOM_QFPROM=m`): vmlinuz `af6a20d2…`, dtb `df748982…`. `efiesp-cityman-thermal.bin` `c21212ae421954dcbb6ae2827c056fb61d0fa25140385341e1dcc5ba91ee99ed`, written from Linux 17:40:12 and verified, up 17:41:08.
- 17:41:16 `insmod nvmem_qfprom.ko qcom_tsens.ko`: 11 zones register, with temperatures equal to `tsens.sh` (e.g. cpu0 = s7 = 51 °C, mem = s2 = 49 °C). There is a harmless `IRQ uplow not found`. Then `insmod clk-cpu-8994.ko cpufreq-dt.ko`: `cpufreq-cpu0` and `cpufreq-cpu4` cooling devices (states 0–2), bound to the 4 zones of their cluster.
- 17:41:36 first throttling run (`thermal-test.sh`, performance governor). The script died with my telnet session after 15 s (fixed by starting it under `setsid`), but its log already showed throttling.
- **17:45:24 throttling test, 60 s, all 8 CPUs under SHA-256 stress, performance governor:**
  - The CPU zones' max went 63 → 88 °C within the first second (the 250 ms idle polling interval), then held at **80–86 °C** for the whole minute.
  - The A57 dropped to 384/768 MHz first, then both clusters settled at 768 MHz (cooling state 1/1).
  - **284 hashes, all correct.** The 95 °C backstop never fired.
  - Next steps: 100 ms idle polling (or the uplow IRQ) against the first-second overshoot; build the drivers in; default governor schedutil.
- **Built in** (`CPUFREQ_DT`, `QCOM_CLK_CPU_8994`, `QCOM_TSENS`, `NVMEM_QCOM_QFPROM` = y; default governor schedutil; the `regulator-virtual-consumer` test handles removed, so cpufreq-dt is the only user of S8/S11; idle polling 100 ms): vmlinuz `ef9c1a84…`, dtb `b6c234a2…`. `efiesp-cityman-dvfs.bin` `595ef650e6b447abefe2066497a616b2aa3b736b5db37d55d8a49a0b784d2d75`, written from Linux 17:48:05 and verified (battery register `0xd0`, about 81 %), up 17:49:01.
  - At boot: `clk-cpu-8994` probes at 0.43 s, TSENS at 0.66 s, and both policies come up under schedutil.
  - In the first ~55 s both clusters spent 94 % of the time at 384 MHz. `mhz` under load: CPU0 1534 MHz, CPU4 1534 MHz.
- **17:49:46 schedutil + throttling, 60 s, all 8 CPUs under SHA-256 stress:** 65 → 75 → 80 → 87 °C in the first 3 s, then 80–85 °C (A57 mostly 384 MHz, A53 768–1536 MHz). **281 hashes, all correct**, no backstop, schedutil restored afterwards.

### 15 Dec — CPU idle through the hypervisor's PSCI (#19)

- **What Windows does** (Windows; `QCpep8994.sys` and `hal.dll` taken from MainOS in the eMMC backup, read only): the PEP's idle table (`NIDL`) has core C1/C2D/C3, L2 D2D/D3, CCI E1/E3 and a platform XO mode. The PEP programs the SAWs itself (strings `cpu_vdd0.retention`, `power_collapse`, `l2_cache_0.dormant` …) and enters with the legacy TZ call `SCM_SVC_BOOT`/`TERMINATE_PC` (r0 = `0x402000`, its only SMC besides one generic wrapper). It never uses PSCI for idle.
- **Who implements PSCI for Linux** (ACPI + backup): FADT says "PSCI compliant, must use HVC", and mainline's `msm8994.dtsi` uses `method = "hvc"`. So PSCI is the Qualcomm EL2 hypervisor (HYP partition, ELF64 AArch64, with debug strings such as `Psci_CpuSuspend`, `Calling SPM lib to set CPU%u to powerState:%u`). Its CPU_SUSPEND, disassembled:
  - `power_state & 0xff` is the StateID and bit 16 the type. **StateID 2 with standby type** sets core SAW mode 1, enables it and returns. It is gated on a register at `0xfd4a8000` not reading `0x000b0100`.
  - **StateID 3 or 4 with power-down type** saves the entry point, sets core SAW mode 2, then calls TZ `TERMINATE_PC` (legacy `0x402000` or SMCCC `0x02000102`) with flag = `power_state` bits 15:8. A fall-through returns.
  - Anything else gets INVALID_PARAMETERS. There is no affinity level and no cluster coordination. CPU_OFF uses SAW mode 3 the same way.
- **SAW state read live** (`devmem`, read only):
  - Every SAW is v3.0 (`0x30000000`).
  - The A53 L2 SAW (`f9012000`), A57 L2 SAW (`f9013000`) and CCI SAW (`f9065000`) all read CFG = CTL = 0, i.e. unconfigured, so L2 cannot collapse.
  - The per-core SAWs hold, byte for byte, the downstream angler `msm8994-v2-pm.dtsi` sequences, loaded by the hypervisor. A53 cores: `cmd-ret` at index 0, `cmd-pc` at 31, then a PC variant; their SAWs are disabled (WFI). A57 cores: the SAW is enabled at index 0 (a WFI sequence).
  - So `0x00000002` is downstream "retention" and `0x00010003` is downstream "standalone_pc" (TZ flag 0 = L2 on).
- **Kernel:**
  - Patch 0012 (bring-up only): an idle state with `linux,bringup-disabled` registers with `CPUIDLE_FLAG_OFF`.
  - `cityman-idle.dtsi`: retention and standalone power collapse for both clusters. Latencies come from downstream; min-residency is the break-even in downstream's energy model (A53 0.3 ms / 31 ms, A57 0.54 ms / 4.5 ms). Every state has `local-timer-stop`; the broadcast device is `arch_mem_timer`.
  - Config: `CPU_IDLE`, menu + TEO, `ARM_PSCI_CPUIDLE`, `HOTPLUG_CPU`, soft-lockup and hung-task detectors.
  - Images: vmlinuz `eeb67a61…`, dtb `0b193541…`. `efiesp-cityman-idle.bin` `8260dd2b608e5756a639b51b9f08959bdff59a0aee48f7e02ad5bf5183814ffa`, written from Linux 18:09:25 and verified (battery register `0xca`, about 79 %), up 18:10:21. `psci_idle` registered with the menu governor, with both new states off on every CPU.
- 18:10:34 soft-lockup, RCU-stall and hung-task panics armed (`tools/phone/idle-test.sh panics`). **CPU hotplug:** CPU7 off and on ("psci: CPU7 killed (polled 0 ms)", booted again, `mhz` 1534 MHz), then 20 off/on cycles each on CPU7, CPU3 and CPU5. All clean.
- **Idle states, enabled step by step** (`idle-test.sh on`; 10 s each):

  | Time | Step | Result |
  |---|---|---|
  | 18:11:05 | Retention on CPU3 | 176 entries, 0 rejected, 9987 ms resident |
  | 18:11:23 | Retention on CPU0–2, then CPU4–7 | 200–360 entries per CPU, 0 rejected |
  | 18:11:49 | Power collapse on CPU3 | 44 entries, 0 rejected, 8.7 s resident, about 200 ms per sleep |
  | 18:12:06 | Power collapse on CPU0–2 | CPU0 had 2 of 67 rejected (interrupts arriving during entry; the hypervisor returns and Linux carries on) |
  | 18:12:22 | Power collapse on CPU4–7 | 28–55 entries per CPU, 0 rejected |

  A rejected count of 0 means every entry resumed through `cpu_resume`, i.e. a real context loss. Linux turns a power collapse that falls through into an error.
- **18:12:55 bursty integrity load** (`tools/phone/burst.sh 60 15000`: one worker per CPU, SHA-256 of 1 MiB then sleep 15 ms, under schedutil): **36,657 retention or power-collapse entries in 60 s, 7,754 hashes, 0 bad.** Thousands of cpufreq transitions ran alongside. Peak 68 °C.
- **18:14:13 idle A/B** (detached, nothing else running, screen on): 60 s settling then 120 s sampled per phase, as the mean of the 8 CPU zones. **Idle states on: 51.2 °C mean (52.0 → 50.7, still cooling from the burst test). WFI only: 52.6 °C (52.5 → 52.5).** That is about 1.4 °C lower at idle. The gain is modest because L2/CCI never collapse (no cluster level in the hypervisor's PSCI), the A57 cores already clock-gate through their SAW in WFI, and the lit screen dominates.
- **On by default** (the `linux,bringup-disabled` flags removed from the DT; patch 0012 stays for future states): vmlinuz `ff0d7ce9…`, dtb `c6a28783…`. `efiesp-cityman-idle-on.bin` `a2719fff3881beb23aea06be9e829f57a9e5975ddaa8b4b08df318550d839631`, written from Linux 18:21:24 and verified, up 18:22:19.
  - At boot USB, touch, the cluster clocks and schedutil all come up as before, with no lockup or stall messages.
  - In the first ~30 s each CPU spent 19–25 s in power collapse. CPU0, which takes most interrupts, had 75 of 353 power-collapse entries refused (fall-throughs).
  - **18:22:37 `burst.sh 60 15000` again: 36,793 idle entries, 7,795 hashes, 0 bad**, peak 67 °C, battery register `0xc4`.

### 15 Dec — Suspend to idle (s2idle) and the watchdogs (#19)
- **s2idle kernel:** config `SUSPEND`, `PM_DEBUG`, `PM_ADVANCED_DEBUG`, `RTC_DRV_PM8XXX` (alarm only, `RTC_SYSTOHC` off). `/sys/power/mem_sleep` offers only `[s2idle]`: the hypervisor's PSCI has no SYSTEM_SUSPEND. vmlinuz `7c4a4f06…`, dtb `c6a28783…` (unchanged). `efiesp-cityman-s2idle.bin` `ec514f42bd415d06c9f2074de5c933a08e8d4d85ac9f6bc8566d5ddca9ed4aa7`, written from Linux 18:38:14 and verified, up 18:39:09.
- **`/sys/power/pm_test` levels** (`tools/phone/suspend-test.sh <level>`, run detached; the kernel waits 5 s at the test point, then resumes):

  | Time | Level | Result |
  |---|---|---|
  | 18:39:25 | `freezer` | rc 0, USB stays configured |
  | 18:39:56 | `devices` (normal suspend/resume callbacks) | rc 0, USB configured again 1 s after resume. One warning: `dwc3-qcom f92f8800.usb: port-1 HS-PHY not in L2`, then `gcc_usb30_master_clk status stuck at 'on'` (`clk_branch_toggle` from `dwc3_qcom_suspend`). USB came back anyway. |
  | 18:40:23 | `platform` (adds the late and noirq phases) | **Hung.** No ping, the RNDIS adapter gone from the PC, and the script's 60 s USB check never ran, so the kernel stopped inside late/noirq suspend or resume. The desk camera was busy (another program), so no screen photo. |

- ~19:42 the owner force-reset the phone (Volume Down + Power). It booted Linux by default and was up with uptime 1 min at 19:43:47.
- **19:47:17 APSS watchdog test** (Live): `kill -9` the BusyBox feeder, so there is no magic close (`watchdog0: watchdog did not stop!` at 323 s uptime).
  - The bark (`watchdog0: pretimeout event`, the `wdt_bark` IRQ's first count) came at 485.5 s, **162 s** after the last pet instead of 29 s.
  - **There was no bite reset.** At 532 s the counter (`f901700c`) read `0x13B470`, past BITE_TIME `0xEFF88`, and the phone kept answering ping for 170 s after the kill.
  - At idle the counter runs at about 5.0–5.6 k ticks/s, not the 32 768/s the driver assumes. It apparently pauses while CPUs are power collapsed.
  - **So the APSS watchdog (`qcom_wdt`) protects nothing on this phone.** `qcom_wdt` also stops it in its *late* suspend callback. The feeder was restarted at 19:51. *(Wrong: this test gave up 3.7 min after the kill. It does bite, only slowly on an idle phone. See 22:37 below.)*
- 19:53 reading PM8994 registers through `/sys/kernel/debug/regmap/0-00/registers`: a `head -c 40` from register `0x0000` followed by per-register `dd` reads, and the phone reset by itself. It was up again at 19:54:13. Afterwards PON_REASON1 = `0x21` (hard reset) and POFF_REASON1 = `0x02` (PS_HOLD), i.e. a kernel panic → `panic=5` → PSCI reset, so **the panic-reboot path works**. Single-register `dd` reads in PON work fine; don't read this regmap from register 0.
- **PM8994 PON, read only:**
  - PMIC watchdog `0x854`–`0x857` = `14 05 04 00`: S1 20 s, S2 5 s, S2 action *shutdown*, disabled.
  - PS_HOLD reset `0x85a`/`0x85b` = `07 80`: hard reset, enabled.
- **Safety-net kernel:**
  - `pm8916_wdt` as a module, DT node `pm8994_pon/watchdog` (`cityman-safety.dtsi`, no IRQ, 60 s). Patch 0013 adds `keep_in_suspend=1`: pet on suspend and resume instead of stop/start.
  - Buddy hard-lockup detector. Panic on soft and hard lockups by default.
  - pstore/ramoops (2 MiB at `0x50000000`, ECC 16), to test whether RAM survives this phone's resets. `EFI_VARS_PSTORE` is explicitly off: never write panic logs into UEFI variables.
  - vmlinuz `b6304c08…`, dtb `3fe9aa9a…`, `pm8916_wdt.ko` `0baf04a8…`. `efiesp-cityman-safety.bin` `826ae298a938cc5a6ffce5f01cba0c44daf0d4ccd9175ad6ec5a50344dd2347f`.
- **Safety-net kernel live:** written from Linux 20:00:05 and verified, up 20:01:04. ramoops registered at `0x50000000`.
- **20:01:13 deliberate panic** (`echo c > /proc/sysrq-trigger`). It rebooted by itself and was up at 20:02:12, with POFF reason PS_HOLD again. **`/sys/fs/pstore` stayed empty**, and ramoops found no previous buffer: RAM does not survive this phone's (hard) resets, so pstore gives no log across a reset here.
- **20:03:20 PMIC watchdog test** (Live): `insmod pm8916_wdt.ko` gives `/dev/watchdog1`. Probe set S2 to hard reset (`0x856` = `07`). Then `watchdog -T 30 -t 5 /dev/watchdog1` (`0x854` = `1e`, `0x857` = `80`), then `kill -9` of that feeder. **The phone reset 29 s later** and was up again 52 s after that. POFF_REASON1 = `0x04` (**PMIC_WD**). This is the first live-verified watchdog reset on this phone.
- 20:06 `suspend-test.sh` now refuses `platform`/`s2idle` unless the PMIC watchdog is armed with `keep_in_suspend=1`. Every run sets `pm_async` 0, `pm_print_times` 1, `console_suspend` N and `panic_on_rcu_stall` 1. Armed with `insmod pm8916_wdt.ko keep_in_suspend=1` and `watchdog -T 60 -t 5 /dev/watchdog1`.
  - 20:06:01 `devices`: rc 0, 342 callbacks in sequence, USB back after 1 s. The `gcc_usb30_master_clk` warning came again.
  - **20:06:28 `platform`: hung again.** The phone dropped off at +1 s, and **it had not come back after 200 s**: no RNDIS adapter and no phone USB device on the PC. With a 60 s PMIC watchdog it should have been back by about +115 s. The camera was busy. I asked the owner to report the screen and force-reset.
  - ~20:12 the owner's photo of the screen: the boot console of the 20:04 boot (initramfs USB diagnostics), its status line frozen at `[ 101s] configured U0`. That is uptime ≈ 101 s, during the `devices` run. **No reset had happened.** A PMIC hard reset power-cycles the panel and UEFI redraws it. The screen showed the normal VT1, which the kernel restores only after resume and thaw have finished (`pm_restore_console`); during suspend it shows its suspend console. PC side: no USB arrival from the 950 after the 20:06:28 removal (Kernel-PnP events), RNDIS adapters phantom.
  - **Reading:** the `platform` suspend and resume most likely completed, but USB never came back. After 60 s the script's fallback `reboot -f` runs every driver's `.shutdown` first and probably got stuck in the wedged USB controller's. Meanwhile the still-running userspace feeder kept petting the PMIC watchdog. The same likely happened at 18:40. Prime suspect: genpd powers the `usb30` GDSC off in the noirq phase, which only the `platform` level reaches, and nothing on resume redoes the PHY bring-up the init does at boot (polarity ladder, rebind).
  - `suspend-test.sh` fallback changed: kill the PMIC feeder first (a hard reset within 60 s whatever happens), save its log and dmesg to the SD card (`relumia/susp-*.txt`), then sysrq-b (no driver shutdown). It now logs to `/tmp/susp-<level>.log` itself, and runs at console loglevel 7.
- ~22:28 the phone was back on its own watch (presumably the owner's force reset; not reported). Kernel up about 22:28:20, PON_REASON1 `0x21`, POFF_REASON1 `0x02`, battery register `0xd0`.
- **22:29:45 test A, PMIC watchdog inside suspend:**
  - Setup: `insmod pm8916_wdt.ko keep_in_suspend=1`, `watchdog -T 60 -t 5 /dev/watchdog1`, `pm_test_delay` 90 s, `devices` level. The init's APSS feeder (`-T 30`) was left running.
  - It reset after about 30 s with POFF `0x02` (PS_HOLD), not `PMIC_WD`, and was up at 22:31:10 (+82 s).
- **22:33:57 test A2:** the same, but the APSS feeder was stopped first with SIGTERM (BusyBox does a magic close; `WDT_EN` read 0).
  - It reset after about 60 s with POFF `0x04` (**PMIC_WD**), up at 22:35:53 (+116 s).
  - **So the PMIC watchdog bites inside suspend with `keep_in_suspend=1`.** There was no lockup panic during the 90 s busy wait.
  - So test A's reset came from the APSS watchdog. The kernel's test delay is a busy wait (`mdelay`) on one CPU, so that watchdog's counter ran at full speed while its feeder was frozen.
- **22:37:06 APSS watchdog re-test** (Live):
  - Setup: CPU0 busy (`taskset -c 0` shell loop), then `kill -9` of the APSS feeder at 92.9 s uptime (`watchdog did not stop!` at 93.2 s).
  - `WDT_STS` rose by about 66 k/s while CPU0 was busy. That is twice 32 768, so the count probably sits from bit 1 up, as downstream `msm_watchdog` reads it.
  - The busy loop ended at 107 s, when the telnet session closed. The bark IRQ (`pretimeout event`) came at 120.0 s.
  - The phone then sat idle and **reset at about 22:41:10, about 4 min after the last pet, with POFF `0x02` (PS_HOLD)**. It was up at 22:42:03.
  - **So the APSS watchdog does bite.** The 19:47 test gave up too early: its feeder was restarted 3.7 min after the kill. It bites in about 30 s with a CPU busy and in minutes when idle. Neither reading of `STS` lines up exactly with BARK/BITE; not pursued.
- 22:42 `suspend-test.sh`: the SD fallback now tries exFAT after vfat. This card is exFAT, so the vfat-only mount would have failed.
- **22:42:52 test B, `platform` level** with the new fallback (PMIC watchdog armed, `pm_test_delay` 5): the phone dropped at once and **was not back after 5 min**. The PC saw no USB device from it.
  - Expected paths, all within about 2.5 min: USB back; or USB dead → feeder killed, log to SD, sysrq-b; or a hang inside suspend → PMIC watchdog.
  - None of them brought it back. The camera was busy, so I asked the owner for a photo and a force reset.
- 22:51 `suspend-test.sh` became a dead man's switch: it kills the PMIC feeder before suspending and restarts it only once packets from the PC arrive on `usb0` within 30 s. Without that proof it saves its log to SD and sends sysrq-b, and the PMIC watchdog resets the phone 60 s after resume regardless.

### 16 Dec — USB survives suspend, and s2idle works (#19)
- **01:34 the phone was back on its own**, reset by the PMIC watchdog (POFF `0x04`), about 2 h 50 min after test B. The battery register read `0xf3`: it charged while hung. There was no SD log, so the old harness never reached its fallback. Something stopped its feeder after hours; unknown what.
- **01:35:15 `devices` with the new harness:** a PS_HOLD reset at about +34 s, again with no SD log. Running the SD step by hand works: the vfat mount fails, then exFAT mounts.
- **01:37:59 `devices` with `DIAG=1`** (soft lockups and RCU stalls only reported) **and the APSS feeder stopped** (magic close): pass, USB alive after 1 s.
  - But suspend took 8.8 s and resume 9 s. The only slow callback was `dwc3_qcom_pm_suspend` (0.7 s). The rest was the console: `pm_print_times`' ~700 lines at loglevel 7, drawn on the efifb console.
  - **So the 01:35 reset was the APSS watchdog.** Its feeder was frozen for about 23 s while the CPUs were busy printing, plus up to 5 s since its last pet.
  - The harness no longer raises the console loglevel.
- 01:39:04 `devices` at the default loglevel, both watchdogs fed: suspend 0.09 s, resume 0.03 s, USB alive after 1 s.
- **01:39:21 `platform`, `DIAG=1`, APSS feeder stopped:**
  - Resumed with rc 0 after 5 s, then `usb: state=configured rx_packets 1047 -> 1047 after 30s`. The harness saved its log to SD (`relumia/susp-platform-218.txt`) and sent sysrq-b (PS_HOLD); the phone was back after 88 s.
  - **The gadget's `state` file says `configured` on a dead link.** That is why the old harness never fell back at 20:06 and 22:42.
  - dmesg: `genpd_suspend_noirq` / `genpd_resume_noirq` on `dwc3-qcom` (USB30 GDSC off, then on). The QMP PHY re-initialises on resume exactly as at boot, and then there is no link activity.
- **01:42:49 `platform` with a register hook** (`tools/phone/susp-hook-qscratch.sh`), dumping QSCRATCH `f92f8800`, the femto PHY CSR `f9b3a000` and dwc3 core registers before suspend and after resume.
  - **The GDSC collapse puts QSCRATCH back at its power-on values**, the ones the boot log prints as `hsphy uefi`:
    - `HS_PHY_CTRL` `1f3279b2` → `1f2259b2`: VBUS valid lost.
    - `PARAMETER_OVERRIDE_X` `00d191a7` → `00de07a4`: the HS PHY tuning lost.
    - `SS_PHY_CTRL` `71210002` → `70210002`: `LANE0_PWR_PRESENT` lost.
    - `HS_PHY_CTRL_COMMON` `0071d488` → `0071dc88`.
  - The CSR was unchanged. dwc3-qcom writes these registers only at probe; the dwc3 core re-initialises on resume, but the glue does not.
  - At +10 s the hook wrote the old values back (`hsphy_poke`) and toggled `soft_connect`. **USB was alive at 11 s**, with no reset.
- **Fix, patch 0504:** gcc-msm8994 `usb30_gdsc` `.pwrsts = PWRSTS_RET_ON`, as gcc-sm8250 does for its USB GDSCs. `gdsc_disable()` then leaves the GDSC on in system suspend. The DT experiment (no `power-domains` in `&usb3`, `efiesp-cityman-usbgdsc.bin`) was dropped without ever being flashed.
  - Kernel #36: vmlinuz `afe6bef7…`, dtb `c9a7d734…` (the ramoops node was already gone).
  - `efiesp-cityman-gdscret.bin` `e28dae5c1b14541b356ebfb2e24a01291118ac7db401cd6540eb6d167b740397`, repacked from the live safety image (154 other entries byte-identical, `SbcpFlightPolicy.p7b` present).
  - Written from Linux 01:45:01 and verified. Rebooted at 01:45:14 with the PMIC feeder killed as a backstop; up at 01:46:11.
- 01:46:20 `platform` on #36, both watchdogs fed, panics on: rc 0, **USB alive after 1 s**, feeder restarted.
- **01:46:36 first real s2idle** (`suspend-test.sh s2idle 15`):
  - It resumed at RTC 21928 against an alarm at 21927, with `wakeup_irq` 26 = `pm8xxx_rtc_alarm`. USB was alive after 1 s.
  - Each CPU entered s2idle once (8 entries). Their recorded s2idle time (3 ms) excludes the frozen period, since the clocks stop.
  - After resume: schedutil cpufreq, cpuidle (`cpu-spc-a53` entries), TSENS 44–47 °C, and the touch device is present.
- **01:47:22–01:48:35 five more s2idle cycles** (10 s alarm): all 5 woke on IRQ 26 with USB alive after 1 s. `suspend_stats`: success 7, fail 0.
- Still open: the `gcc_usb30_master_clk status stuck at 'on'` warning on every suspend, from `dwc3_qcom_suspend`, so far harmless. Wake by power key is untested and needs the owner. Sleeping longer than the PMIC watchdog's 60 s needs `keep_in_suspend` off. The power draw in s2idle is unmeasured.

### 16 Dec — Bluetooth (#12)

Mainline already describes the QCA6174's BT half: `qcom,qca6174-bt` under `&blsp2_uart2` (UART8), BT_EN on PM8994 GPIO19, the 32 kHz sleep clock on PM8994 GPIO18 (func2). The ACPI agrees (`BTH0` → `UAR8`, GpioIo `PM01 0x690` = peripheral `0xd200` = GPIO19). Its PEP D0 sequence also votes LDO30 1.8 V and `PPP_RESOURCE_ID_PMIC_GPIO_DV1`, a discrete regulator behind a PMIC GPIO that the Wi-Fi endpoint and FM radio vote too.

- 04:05–04:08 read-only PMIC register reads (`regmap/0-00`, single registers):
  - GPIO18: output, source func2, enabled. All three PM8994 clock dividers (`0x5b00`/`0x5c00`/`0x5d00`) are enabled, left on by the firmware.
  - GPIO19: output low (BT off).
  - GPIO9 is an output driven high. On the MSM8994 reference design that pin switches the QCA6174's supply ("rome_vreg"), so it is taken to be DV1 (inferred; nothing in Linux touches it). LDO30 is always-on in the octagon DT.
- Kernel #37: serdev built in (`SERIAL_DEV_BUS`, `SERIAL_DEV_CTRL_TTYPORT`), Bluetooth, `hci_uart` (QCA) and `btqca` as modules. New `cityman-bt.dtsi` drops UART8's `dmas` (PIO, like the QUPs).
  - vmlinuz `43f484ba…`, dtb `95c31039…`.
  - `efiesp-cityman-bt.bin` `0d3a14d2d70b17bf31302da3df1252a306a74c9089257f7358b510e72ccc3639`, repacked from the live `gdscret` image (154 other entries byte-identical, `SbcpFlightPolicy.p7b` present). Battery 95%.
- 04:13:58 written from Linux and verified. 04:14:05 `reboot -f`.
  - The backstop kill of the PMIC feeder matched no process. The feeder seen at 04:03 (pid 2084) was gone by then; cause unknown.
- 04:15:02 up on #37. UART8 is now serdev `serial0`, with the BT device `serial0-0`. The PMIC watchdog was armed (`pm8916_wdt` + feeder) before loading anything.
- 04:15:31 `tools/phone/bt-up.sh` (crypto helpers, `bluetooth`, `btqca`, `hci_uart`; firmware path `/tmp/t/fw`):
  - `QCA Product ID 0x8, SOC Version 0x44, ROM Version 0x302, Patch Version 0x111` → controller version `0x00440302`.
  - It downloaded `qca/rampatch_00440302.bin` and `qca/nvm_00440302.bin`, which are W10M's `rampatch_tlv_3.2.tlv` and `nvm_tlv_3.2.bin` renamed (they stay in gitignored `out/fw/`). Then: `QCA setup on UART is completed`.
  - One `Frame reassembly failed (-84)` during each rampatch download, so far harmless.
- `HCIDEVUP` is refused (`EOPNOTSUPP`, controller unconfigured): the controller reports the BD address baked into the NVM file, a generic placeholder, so `btqca` asks for `local-bd-address`, which nobody fills in. Windows supplies the real address from elsewhere.
- 04:15:40 `tools/phone/hcitest` (a static raw-HCI tool, no BlueZ; prints counts, never addresses) through the HCI user channel:
  - HCI/LMP 7 (BT 4.1), subversion `0x025a`, manufacturer 29 (Qualcomm).
  - **10 s LE scan: 22 distinct advertisers, RSSI −91…−46 dBm.**
- 04:16 again, detached: LE 20 advertisers; **BR/EDR inquiry: 1 device at −50 dBm**, so the radio transmits as well.
- 04:17:41 `hcitest hci0 setaddr` set a random, locally administered test address (MGMT Set Public Address, not printed). The kernel then re-ran the setup and **`HCIDEVUP` worked**, through the kernel's own HCI init: LE 21 advertisers, inquiry 1 device.
- Still open: a real BD address (a stable per-unit address, e.g. derived like postmarketOS's `bootmac`, or the one Windows uses); BlueZ userspace and pairing; UART DMA; built-in drivers.

### 16 Dec — Wi-Fi: the QCA6174 on PCIe1 (#12)

msm8994.dtsi has no PCIe nodes, and mainline has no MSM8994 PCIe PHY driver. The phone's own firmware describes everything:
- **The ACPI PEP votes for `\_SB.PCI0` are PCIe controller 1, not 0:** `VDD_PCIE_1`, `gcc_pcie_1_{pipe,slv_axi,mstr_axi,cfg_ahb}_clk`, `gcc_pcie_1_aux_clk` at 1 MHz, `LN_BB_CLK1`, LDO28 1.0 V and LDO12 1.8 V (both always-on in the octagon DT).
- **`\_SB.PCI0._ON` brings the link up in AML**, register by register, through OperationRegions:
  - A `PCIE_1_BCR` pulse (`0xfc401b40`), then WLAN_EN = TLMM GPIO113 high and PERST# = TLMM GPIO35 low (GpioIo fields `MOD1`/`MOD2`).
  - The PHY at `0xfc52e000` (power-down control 3, 47 table writes, SW reset release, SERDES + PCS start), then a wait of up to 128 ms for `PCS_STATUS` (`+0x728`) PHYSTATUS to clear.
  - PERST# high, `PARF_DEVICE_TYPE` (`0xfc529000`) = 4 (RC), `ELBI_SYS_CTRL` = 1, the command register, Link Control 2 capped at Gen1, `PARF_LTSSM` (`0xfc5281b0`) = `0x100`, then a wait for ELBI status bit 10 (link up).
  - An iATU CFG0 window `0xf8900000` → bus 1, and L0s cleared from the link capabilities.
- The endpoint's D0 also makes TLMM GPIO37 an input with pull-up (WAKE#) and votes LDO30 and the PMIC-GPIO discrete supply.
- `_CRS` gives the memory window `0xf8a00000` + 5 MB. `_PRT` gives legacy INTA-D = GSIV `0x130`–`0x133` (SPI 272–275). There is no MSI in the ACPI.

Read-only checks on kernel #37 (devmem; GCC and TLMM always readable, the PCIe blocks only with their clocks on):
- 04:4x **UEFI leaves PCIe1 up.**
  - Every `gcc_pcie_1_*` branch and `pcie_1_phy_ldo` is enabled, and the `pcie_1` GDSC is on. Linux keeps them on (`clk_ignore_unused`), though its clock framework counts them off.
  - WLAN_EN (GPIO113) is output high, PERST# (GPIO35) output high, GPIO36 is muxed to `pci_e1` (CLKREQ#), and GPIO37 reads high.
  - The pipe-clock mux `pcie_1_pipe_clk_src` reads `CFG_RCGR` `0x201`, source 2 = the PHY. Mainline models its only parent as XO, harmless as long as nothing sets its rate.
- PARF and DBI:
  - `PARF_LTSSM` `0x100`, `PARF_DEVICE_TYPE` 4.
  - `PARF_DBI_BASE_ADDR` 0 with `PARF_SLV_ADDR_SPACE_SIZE` `0x800000`. Mainline's 2.3.2 post-init would write the DBI physical address and a 16 MB size there instead.
  - PCS status `0x84` (PHY ready). ELBI status `0x11401`: link up.
  - DBI: `17cb:0300`, Link Status Gen1 x1 with DLL active. The iATU region 1 window was exactly as `_ON` sets it.
- **The endpoint, through that window:** `168c:003e` (QCA6174) revision `0x32` (hw3.2), class `0x0280`.
  - BAR0: a 64-bit 2 MB memory BAR, unassigned. The subsystem IDs are 0:0, so ath10k's `board-2.bin` has no entry for it and the board data comes from W10M's `bdwlan30.bin`.

Kernel #38: patches 0100 (MSM8994 QMP PCIe PHY, module) and 0101 (`qcom,pcie-msm8994` in pcie-qcom: the 2.3.2 resources and init, with a post-init that only sets `PARF_DEVICE_TYPE` and the ELBI LTSSM enable, leaving `PARF_DBI_BASE_ADDR` alone), `cityman-wifi.dtsi`, and the PCI core, cfg80211, mac80211 and ath10k_pci (modules).
- 04:35:18–04:35:21 `efiesp-cityman-wifi.bin` (sha256 `85b6ec6a…`, repacked from `efiesp-cityman-bt.bin`: only `vmlinuz.efi` `69c691f5…` and `cityman.dtb` `c3c43dc6…` replaced, the other 154 entries byte-identical, SbcpFlightPolicy present) written with `tools/write_efiesp.py --expect-current 0d3a14d2…`, read back verified. Battery soc 239 (94 %), 43 °C. PMIC feeder killed, `reboot -f`.
- 04:36:18 up on #38. `fc528000.pcie` deferred as intended: PERST# (GPIO35) asserted low and WLAN_EN (GPIO113) low since the pinctrl/regulator probe; nothing else touched PCIe. PMIC watchdog armed.
- 04:36:37 `PHYONLY=1 sh wifi-up.sh` (`insmod phy-qcom-qmp-pcie-msm8994.ko`): PHY ready (`pcs_status 0xa6`), **"PCIe Gen.1 x1 link up"** about 200 ms later, root port `17cb:0300` and the endpoint **`168c:003e`** on bus `0001:01`, BAR0 assigned at `0xf8a00000` (2 MB).
- 04:36:42 `sh wifi-up.sh` (cfg80211, mac80211, ath10k_pci `irq_mode=1`): firmware `WLAN.RM.4.4.1-00309` (linux-firmware `firmware-6.bin`), `qca6174 hw3.2 chip_id 0x00340aff sub 0000:0000`, board data from `board.bin` = W10M `bdwlan30.bin` (it carries a 950 XL model tag), `htt-ver 3.87 wmi-op 4 htt-op 3 cal otp`, EEPROM regdomain `0x6c` (world). **`wlan0` exists.** Legacy INTA works: GIC 304 = SPI 272, interrupting.
- 04:37–04:41 `tools/phone/wifiscan` (nl80211 over raw generic netlink; counts only, never names or BSSIDs): the trigger is accepted and the scan completes normally (`NEW_SCAN_RESULTS` after 6000 ms, about 250 interrupts per scan), but **0 BSS**, every time.
  - Retried with the chip's Bluetooth side up (`bt-up.sh`; hci0 fine): still 0.
  - Retried with the Killer 1535 board data from `board-2.bin` instead of W10M's (`rmmod`/`insmod ath10k_pci`): still 0. The board data isn't the cause.
  - Supplies checked: DV1 = PM8994 GPIO9 (ACPI `DVMP`: PMIC 0, GPIO index 8, ON = output high) reads constant-high output; LDO30 is always-on; Linux's only unused-regulator shutoff was `s2` = PMI8994 `vdd_gfx`.
  - Concluded at the time that the radio received nothing. **Wrong, see 04:48:** the tool was at fault.
- 04:41–04:45 Rebuilt only the ath10k modules with `CONFIG_ATH10K_DEBUG`/`DEBUGFS` (vermagic unchanged, no MODVERSIONS; the kernel image was not reflashed). Reloaded with `debug_mask=0x900` and W10M's board data, then scanned again:
  - `fw_stats`: the firmware **did** receive, with RX busy most of the scan, noise floor −99, **125 MPDUs delivered to the host**, and 13 FCS errors.
  - The MGMT debug shows beacons (`stype 80`) handed to mac80211 on every 2.4 GHz channel and several 5 GHz channels, at around −48 dBm.
- 04:48 **The bug was in `wifiscan`.**
  - Its family lookup asked for an ACK it never read. Each later read then took the previous request's stale ACK: "trigger scan: ok" was the lookup's ACK, and the "empty" dump was the trigger's ACK.
  - Fixed by matching replies on `nlmsg_seq`. A `chans` self-check now returns 1 interface and the world-regdomain channel table: 2.4 GHz has 14 channels (1 disabled, 1 passive); 5 GHz has 27 (1 disabled, 23 passive).
- 04:49 **Scan: 43 BSS (2.4 GHz 24, 5 GHz 19), signal −90..−34 dBm** (counts only; no names or BSSIDs recorded). Also live:
  - Wi-Fi + BT up together, INTx (3534 interrupts so far).
  - Battery soc 238 (93 %), 46 °C, both watchdog feeders running.
- 04:50 Committed e4c3bb6, commented on #12.
- 04:51 **MSI:** reloaded `ath10k_pci` without `irq_mode`: `pci irq msi oper_irq_mode 2`, the PCI-MSI vector counts, and a scan finds 47 BSS (2.4 GHz 25, 5 GHz 22), −91..−33 dBm. The DT's guessed MSI line, SPI 271 (just below INTA), is right. `wifi-up.sh` now defaults to MSI, with `IRQMODE=1` for legacy INTA.

### 16 Dec — Sensors (#13)

octagon.dtsi already describes the sensors and the I2C clients exist (Live: `2-000c` ak09912, `2-005c` zpa2326, `2-0068` mpu6500 on BLSP1 I2C5 = `i2c-2`; `4-0039` apds9930 on BLSP2 I2C1), but no IIO support was configured. On W10M these chips belong to the ADSP sensor core (`qcSensors8994.dll` is only a client), so the ACPI does not describe them. The ADSP image (`qcadsp8994.mbn`) names the drivers: AK09911/AK09912, "Murata ZPA2326-0331A", InvenSense `dd_invn_ICM`, plus Bosch BMI160/BMA2x2/BMG160 and an HSCDTD008 for other variants.
- 04:53 Config: IIO and the drivers as modules. IIO buffers made `CONFIG_DMA_SHARED_BUFFER=y` built in, and `industrialio.ko` imports dma-buf, so the modules need a new kernel: #40.
- 04:54:34–04:54:36 `efiesp-cityman-sensors.bin` (sha256 `15d9db57…`, from `efiesp-cityman-wifi.bin`: only `vmlinuz.efi` `de8d3d73…` replaced, DTB unchanged, other 154 entries identical, SbcpFlightPolicy present) written, `--expect-current 85b6ec6a…`, verified. Battery soc 238, 46 °C. Reboot.
- 04:55:31 up on #40, PMIC watchdog armed. 04:55:43 `sh sensors-up.sh` (`tools/phone/sensors-up.sh`):
  - **AK09912 magnetometer works:** raw (−152, 329, 183), scale about 0.0017 G/LSB, so about (−0.26, 0.57, 0.30) G. Its interrupt (TLMM 26) fires.
  - **QPDS-T900 prox/ALS** (`tsl2772` as `avago,apds9930`) probes: proximity 88, both light channels 0 (night, room dark; not verified against a light change yet).
  - **ZPA2326 barometer** probes (WHO_AM_I checked by the driver), but every one-shot read fails with `ETIME`: its interrupt, TLMM GPIO74 per octagon.dtsi, never fired (0 counts, pin low with its pull-down).
  - **The "MPU6500" is not one:** `inv-mpu6050` reads WHO_AM_I 0x00 at 0x75.
- 04:57 Identified the IMU with read-only `i2cget`/`i2cdump`:
  - Register 0x00 = **0xab**, 0x05 = 0x40, 0x06 = 0x41, the space mirrors every 0x80, and only 0x0c, 0x5c and 0x68 answer on the bus (`i2cdetect -r`).
  - That is bank 0 of the InvenSense **ICM-20x4x** map (ICM-20648/20948 family: WHO_AM_I at 0x00, LP_CONFIG and PWR_MGMT_1 reset values). W10M's ADSP driver uses the same register names.
  - Bank 2 (`REG_BANK_SEL` 0x7f = 0x20) reads GYRO_CONFIG_1 0x01 and ACCEL_CONFIG 0x01, i.e. ±250 dps and ±2 g at reset.
  - Woken by hand (PWR_MGMT_1 = 0x01, PWR_MGMT_2 = 0x00, the IMU's own power registers): accel (716, −188, 17956) ≈ (0.04, −0.01, 1.10) g, gravity on Z with the phone flat on the desk; gyro (176, −74, 142) ≈ 1 dps zero-rate offsets; temperature raw 3760 ≈ 32 °C.
- Patch **0200**: a minimal `inv_icm20x4x` IIO driver (direct reads, reset full scales checked at probe; there is no mainline driver for this family). `cityman-sensors.dtsi` gives the 0x68 node that compatible and drops the barometer's dead interrupt so `zpa2326` polls.
- 05:00:44–05:00:47 `efiesp-cityman-sensors2.bin` (sha256 `740b7e3e…`, from `efiesp-cityman-sensors.bin`: `vmlinuz.efi` `029c8889…` (#41) and `cityman.dtb` `2f18ef24…` replaced, other 154 entries identical, SbcpFlightPolicy present) written, `--expect-current 15d9db57…`, verified. Battery soc 239, 45 °C. Reboot.
- 05:01:44 up on #41, PMIC watchdog armed. 05:01:59 `sh sensors-up.sh`:
  - **IMU:** "inv_icm20x4x 2-0068: icm20x4x (WHO_AM_I 0xab), +-2 g, +-250 dps". Accel (752, −208, 17936) → Z ≈ 10.7 m/s² (1.10 g; offset vs scale not yet separable, that needs the phone in other orientations); gyro (148, −74, 74) ≈ 1 dps at rest; temperature 32.1 °C.
  - **Barometer:** "no interrupt found, running in polling mode"; **pressure 102.47 kPa (1024.7 hPa)**, 32.5 °C, which agrees with the IMU's temperature.
  - **Magnetometer:** (−148, 335, 197) raw, as before.
  - **Prox/ALS:** proximity 76, light 0 (dark room).

### 16 Dec — NFC probe by hand (#15)

- 05:03 The ACPI `NFC1` (`_HID` "PN547", SSDT) agrees with octagon.dtsi on the wiring: I2C6 (BLSP1 QUP6) `0x28`, IRQ TLMM GPIO29 (edge, active high), enable (VEN) TLMM GPIO30.
  - A PN547 speaks NCI, so the DT's `nxp,pn544-i2c` (the HCI PN544 driver) is probably the wrong driver; `nxp,nxp-nci-i2c` should be the right one.
  - No NFC support is configured; the pins were output-low (VEN, download pin GPIO94) and input pull-down (IRQ).
- 05:03 By hand: VEN high (TLMM GPIO30 output register), then NCI `CORE_RESET_CMD` `20 00 01 01` written with `i2ctransfer`. The chip **ACKs the write**, but the IRQ never rises and the read is NACKed.
  - The download pin stayed low the whole time, so the controller's firmware could not be touched.
  - VEN put back low at 05:04.
- Why: the PEP's NFC D0 votes **`CXO_BUFFERS_BBCLK2_A` in pin-control mode** and configures **PM8994 GPIO10 as a digital input**. That is the PN547's `CLK_REQ` to the PMIC, which gates its 19.2 MHz reference.
  - GPIO10 is already an input (firmware), but nothing on Linux votes `bb_clk2_pin`, so the controller has no clock.
  - Next: give the NFC node `clocks = <&rpmcc RPM_SMD_BB_CLK2_PIN>` and a driver that enables it (`nxp-nci` does not manage clocks), switch it to `nxp,nxp-nci-i2c`, and test as modules.
- Patch **0201**: `nxp-nci` (I2C) enables an optional DT clock. `cityman-nfc.dtsi` switches the node to `nxp,nxp-nci-i2c` with `clocks = <&rpmcc RPM_SMD_BB_CLK2_PIN>`; NFC, NCI and nxp-nci as modules. `tools/phone/nfcup.c`: NFC generic netlink, lists devices and sends `NFC_CMD_DEV_UP`/`DEV_DOWN`.
- 05:06:41–05:06:44 `efiesp-cityman-nfc.bin` (sha256 `7916aaa9…`, from `efiesp-cityman-sensors2.bin`: `vmlinuz.efi` `e5f6953b…` (#42) and `cityman.dtb` `da1fa448…` replaced, other 154 entries identical, SbcpFlightPolicy present) written, `--expect-current 740b7e3e…`, verified. Battery soc 238, 46 °C. Reboot.
- 05:07:40 up on #42, PMIC watchdog armed. 05:07:47 `insmod nfc nci nxp-nci nxp-nci_i2c`:
  - `nfc0` registers, and `bb_clk2_pin` is enabled by `3-0028`.
  - **`nfcup`: `DEV_UP nfc0: ok`.** The NCI core's CORE_RESET and CORE_INIT were answered; powered 1, protocols `0x7e` (Jewel, MIFARE, FeliCa, ISO 14443-A, NFC-DEP, ISO 14443-B).
  - `nfcup down` ok. **NFC works** (controller level; reading a tag still needs a tag and the owner).
  - Battery soc 237, 45 °C.

## 16 Dec — Wi-Fi joins the home network; light sensor checks (#12, #13)

Kernel #42 (`efiesp-cityman-nfc.bin`), same boot as the NFC test; PMIC watchdog armed throughout. Times are PC time (phone uptime 13984 = 09:00:23).

**Light sensor (APDS-9930 on I2C7 `0x39`, ACPI `APS1` `MSHW1016`):**
- 08:27 `sensors-up.sh`. With the driver's default 2.73 ms integration it reads 38 lux from 2 counts on ch0. 0 lux at night, so it does see ambient light.
- The ACPI PEP D0 for `APS1` votes S4, LVS2 and L18 (2.85 V), and the IRQ is TLMM 40 (edge, low), the same as the DT. The W10M driver is `AlsPrxAlphamon.dll` (not extracted).
- 08:27–08:37 and 08:40–08:45: two recordings (0.5 s period) while the owner covered the sensor and shone a light on it.
  - Both were flat: ch0 ±1 count, proximity 61–110 (noise around the crosstalk level, no cover event).
  - Both recordings had already finished when the owner replied, so the tests most likely fell after them. **Inconclusive**, not a failure.
- With 0.2 s integration it reads ch0 158, ch1 35 (24 lux).
- Black or white frames written to `/dev/fb0` do not change it.
- Raw check: AGAIN 8× raises ch0 7.8× (1229), and the status register shows fresh ALS and proximity data, so the ADC converts live.
- 09:00: a one-hour recording started (`/tmp/als3.txt`) for the owner to repeat the test at any time.

**Wi-Fi association:**
- 09:01 `wifi-up.sh` (MSI); the scan finds 40 BSS (20 at 2.4 GHz, 20 at 5 GHz).
- `tools/phone/wifi-connect.sh`, new: Debian bookworm's arm64 `wpa_supplicant` 2.10 and `wpa_cli`, with their libraries copied by `ldd`, run through the bundled dynamic loader (the initramfs has no `/lib`). Then busybox `udhcpc`.
  - The network and key are in a config written to the phone's RAM only. The SSID, key, addresses and BSSID are not recorded here.
- 09:01:53 **associated** to the owner's AP on 5 GHz (5180 MHz), Wi-Fi 5, WPA2-PSK, CCMP/CCMP. `wpa_state=COMPLETED` after 5 s. The AP limits TX power to 20 dBm.
- DHCP lease received; the default route goes via `wlan0`, and the `usb0` 172.16.43.0/24 route is untouched.
- Results:
  - Ping to the gateway: 3/3, avg 5.0 ms. Ping to 1.1.1.1: 3/3, avg 4.2 ms. DNS resolves.
  - HTTP from `deb.debian.org`: 8.69 MB in 0.69 s and 11.24 MB in 0.83 s, all bytes received. That is **≈ 108 Mbit/s**.
- 47 °C. **Wi-Fi works end to end.** Still to do: a stable MAC address, building it in rather than as modules, and the Android side.

## 16 Dec — Two unexplained resets on #42 (open)

- **~09:04:45, reset 1.** Wi-Fi had been associated since 09:01:53 (downloads done by 09:02:26), the light sensor was being recorded every 0.5 s, and the PMIC watchdog feeder was running.
  - It happened during `push.py` of two small scripts: the first arrived, the second did not.
  - Back in Linux by itself at 09:05:43 (uptime 0). PON_REASON1 `0x21`, **POFF_REASON1 `0x02` (PS_HOLD)**: a kernel panic → `panic=5` → PSCI reset, the same signature as the deliberate panic on 15 Dec. RAM did not survive, so no log.
- **After reset 1:**
  - 09:07:20 PMIC watchdog armed (`watchdog -T 60 -t 5 /dev/watchdog1`).
  - `panic_on_oops` 0 and `softlockup_panic` 0, so an oops in process context would leave the phone running.
  - The phone serves `/dev/kmsg` on TCP 5555 and the PC streams it to `out/kmsg-stream.log` (new `tools/kmsg_stream.py`; the PC connects out, so no firewall listener).
- **09:08:18, reset 2.** It happened while pushing again (25 modules arrived, then the firmware push failed). **Wi-Fi was not loaded this time.**
  - The kernel log stream shows **nothing** after the watchdog probe at 09:07:32; then the connection aborts at 09:08:18.
  - That is about 60 s after the feeder started, which may be a coincidence. With `panic_on_oops` 0 this was not a plain process-context oops. It could be one in IRQ context, an SError, a watchdog bite, or a USB-side failure.
- **Not back after 8 min:** no ping, and the PC sees no USB device from the 950 XL at all (the Lumia 830 is unaffected). A normal reboot takes ~1 min. Before 09:00 no unexplained reset had been seen. The desk camera was busy, so the owner was asked what the screen shows.
- **09:20 the owner saw the screen:** kernel log text ending in "Rebooting in 5 seconds..", frozen. So reset 2 was a panic whose reboot hung, and the PMIC watchdog (armed 09:07:20) did not end it either, in about 15 min. No photo. 09:26 the owner forced a restart with power + volume down (next boot: PON_REASON1 `0xa0`, POFF_REASON1 `0x08`, the key combination). The phone was at 60 °C after sitting in the panic loop.
- **Hypothesis 1, the watchdog feeders stop on their own: ruled out.**
  - New PC-side monitor (`out/feeder-mon.sh`, local) polls both `watchdog` feeders every 2 s: state, wait channel and voluntary context switches.
  - 09:35:52 stress run: pushes of the 16 MB / 21-file `wpa` bundle in rounds, with a ping from the PC alongside.
  - Both feeders woke every 5 s right up to 09:36:13. Then the whole phone stopped answering, in round 6.
  - The USB link vanished at 09:37:15 (POFF_REASON1 `0x02`, a panic about 60 s into the hang, presumably the APSS watchdog's bark).
  - Reset 3 (09:31:10, during the small-file pushes after 8 such rounds) had POFF_REASON1 **`0x04`, the PMIC watchdog**. So the phone hangs hard, and the watchdogs only react.
- **Hypothesis 2, CPU idle: confirmed.**
  - **All 8 CPUs, `cpu-spc` (standalone power collapse) disabled at runtime:**
    - 09:39:55: 24 rounds plus 6 small-file rounds, no hang.
    - 09:42:06: 48 more rounds plus small files, no hang.
  - **A53 `cpu-spc` back on (CPU0-3):** 09:46:15, 32 rounds, no hang. The A53 cores entered power collapse about 10,000 times.
  - **A57 `cpu-spc` on only (CPU4-7):** 09:49:03, **hung in round 4**, then a panic and a reboot (POFF `0x02`).
  - With A57 power collapse on, it hung 5 times in 50 min (resets 1–4 and this one). With it off, 104 rounds (~1.7 GB) and no hang. Retention stays on for both clusters.
- **Fix:** `cityman-idle.dtsi` now marks `cpu-spc-a57` `linux,bringup-disabled` (patch 0012). It is registered but off at boot, and can be switched on in sysfs for later work.
  - The cause inside the A57 power-collapse path (hypervisor `Psci_CpuSuspend` → TZ `TERMINATE_PC`, L2 on) is not known.
  - Until the new DTB is live, the state is disabled by hand after each boot.
- **Still open:**
  - Why reset 2's panic reboot hung, and why the armed PMIC watchdog did not reset it.
  - The light sensor test (its recording was lost in reset 1).
  - Power-key wake from s2idle.
- **Kernel #43, idle fix deployed:**
  - Build (only the DTB changed; vmlinuz `613b4074…` relinked as #43; dtb `c3ceecad…`).
  - `efiesp-cityman-idlefix.bin` `075f0340b994ea612974ef8385c4de8daa8ea5ee46b44fdb21884ff736b4e379`, repacked from the live `efiesp-cityman-nfc.bin`. Only `vmlinuz.efi` and `cityman.dtb` differ; the other 154 files are identical, BCD and `SbcpFlightPolicy.p7b` included.
  - 09:52:46–09:52:49 written from Linux with `write_efiesp.py --expect-current 7916aaa9…`, read back and verified. Battery soc 214 (84 %), 53 °C.
  - 09:52:55 `reboot -f`; up on **#43** at 09:53:52. At boot: `cpu-spc-a53` enabled and `cpu-spc-a57` disabled.
- **09:54:02–09:56:42 stress on #43 defaults** (ping alongside): 32 rounds of 16 MB plus small-file bursts, **no hang**. The A53 cores entered power collapse about 11,000 times, the A57 cores 0 times. 58 °C.

## 16 Dec — Light sensor verified; power-key wake (#13, #19)

**Light sensor (APDS-9930), kernel #43:** 09:57:26, recorded every 0.5 s with 0.2 s integration while the owner covered the sensor, then lit it.
- **Ambient (uptime 236–261):** 23 lux (ch0 154, ch1 34), proximity ~85.
- **Covered (261–275):** 0 lux (ch0 1), **proximity 1023 (saturated)**.
- **Flashlight (280–291):** **up to 2,027 lux** (ch0 13,398, ch1 3,022), proximity ~100.
- **Afterwards:** back to 23 lux.

**Both the light and proximity channels work** with `tsl2772` (apds9930). The earlier flat recordings were timing, as suspected. Not done yet: calibration (the lux scale is the driver's default `apds9930` table) and the interrupt (TLMM 40).

**Power-key wake from s2idle, kernel #43** (sensor modules unloaded; only `pm8916_wdt` loaded with `keep_in_suspend=Y`; the PC pinging throughout):
- 10:00:15 check: `suspend-test.sh s2idle 15`. It resumed at the alarm (RTC 2013 against 2012) with `wakeup_irq` 26 (`pm8xxx_rtc_alarm`), USB alive after 1 s, feeder restarted. It also works with the A57 cluster in retention instead of power collapse.
- 10:00:52 `tools/phone/pwrkey-wake-test.sh 25 40` (new): repeated 40 s s2idle cycles that stop at the first resume whose wakeup IRQ is the power key's (IRQ 36, `pm8941_pwrkey`).
  - Cycles 1 and 2: resumed 1 s after the alarm, `wakeup_irq` 26.
  - **Cycle 3: the owner pressed the power key ~10:02:24. It resumed 38 s before the alarm, `wakeup_irq` 36, two `pm8941_pwrkey` interrupts (press and release), USB alive after 1 s.**
- **The power key wakes the phone from s2idle.** Not done yet: the measured power draw in s2idle, and sleeping longer than the PMIC watchdog's 60 s.

## 16 Dec — Why reset 2's panic hung, and the PMIC bite on panic (#19)

- **Where reset 2's panic came from:** the APSS watchdog's bark only logs `pretimeout event` (noop governor, 15 Dec 22:37), so it was not that. #43 has the **buddy hard-lockup detector** (`HARDLOCKUP_DETECTOR_BUDDY`, `hardlockup_panic` 1). A CPU stuck in the A57 power collapse is a hard lockup to its neighbour, so: panic → `panic=5` → PSCI `SYSTEM_RESET`.
- **10:07:21, experiment 1**, kernel #43: `kernel.panic` 120, both feeders running, `echo c > /proc/sysrq-trigger`.
  - The phone was back at 10:08:44, POFF_REASON1 `0x02`: a reset about 30 s after the panic. That was **the APSS watchdog** (its feeder had stopped; the panic loop keeps a CPU busy, so its counter runs at full speed). It came before the PMIC watchdog's 60 s and before the panic's own 120 s.
- **10:09:03, experiment 1b:** the same, but the APSS feeder was stopped first with SIGTERM (magic close, APSS watchdog off).
  - Back at 10:11:05, POFF_REASON1 **`0x04` (PMIC_WD)**, a bite about 60 s after the panic. **The PMIC watchdog does reset a kernel halted in a panic.**
- **So reset 2 failed in the reboot path, not in the watchdog.**
  - After the hard-lockup panic, `panic=5` called PSCI `SYSTEM_RESET` (EL2 hypervisor → TZ), with one CPU stuck inside TZ's power-collapse code. That call hung.
  - Neither watchdog acted afterwards. Their resets also go through TZ or are configured by it, so presumably that path disables or blocks them (inferred, not observable).
  - In resets 1, 3 and 4 the PSCI reset or the PMIC watchdog got there first.
- **Fix, patch 0014** (`pm8916_wdt`, bring-up aid): a panic notifier (priority `INT_MAX`). If the watchdog is running, it sets S2 to 0 s and S1 to 1 s and pets it, so the PMIC hard-resets the phone about 1 s after any panic, before the kernel ever calls PSCI.
  - Allowed in panic context: the PMIC regmap is `fast_io` and the SPMI bus takes a raw spinlock. If a stopped CPU holds that lock the notifier spins, and the running watchdog still bites at its normal timeout.
  - `bite_on_panic=0` restores the plain panic reboot.
- **Patch 0014 tested (Live, kernel #43 with the rebuilt `pm8916_wdt.ko`; module only, the EFIESP is unchanged):**
  - **Test A, 10:13:21:** normal settings (both feeders, `panic=5`), sysrq-c. Back at 10:14:16, i.e. reset about 1 s after the panic, POFF_REASON1 **`0x04` (PMIC_WD)**. Without the patch this setup reboots through PSCI (`0x02`).
  - **Test B, 10:14:31:** APSS watchdog off, `kernel.panic` 120 (as in experiment 1b, which took 60 s), sysrq-c. Back at 10:15:25 (54 s, i.e. a bite within about 1 s), POFF_REASON1 `0x04`.
  - **A panic now ends in a PMIC hard reset within about a second, without the PSCI path that hung in reset 2.** This holds whenever the PMIC feeder runs, which every test requires anyway.

## 16 Dec — Vibration motor works: PMI8994 haptics driver (#10)

- **Hardware:** ACPI `HWN1` (QCOM24A4, W10M `qchwnhaptics8994.sys`) is the PMI8994 haptics block, SPMI SID 3 `0xC000` (*ACPI*). Mainline 6.12 has no driver for it. The register layout comes from the downstream `qpnp-haptic.c` (msm-3.18, a LineageOS msm8996 tree, since those phones use the same PMI8994; *pre-arrival/web*).
- **Read-only register dump at boot, before any driver (*Live*):** CFG1 `0x4C` = `01` (**ERM** motor, not an LRA), CFG2 `0x4D` = `01` (square wave), SEL `0x4E` = `00` (direct mode), VMAX `0x51` = `0x24` (code 18 → **2088 mV**), RATE `0x54/0x55` = `0x477` (5715 µs), INT_PWM `0x56` = `02` (739 kHz), BRAKE `0x5C` = `0x1B`. EN_CTL `0x46` and PLAY `0x70` = 0.
- **Driver, patch 0202** (`drivers/input/misc/qcom-pmi8994-haptics.c`, `CONFIG_INPUT_QCOM_PMI8994_HAPTICS=m`, overlay `cityman-haptics.dtsi`):
  - It is an input force-feedback device (`FF_RUMBLE`, via `ff-memless`), named `pmi8994-haptics`.
  - It keeps the firmware's motor configuration and writes only VMAX (scaled by the effect's magnitude, never above the firmware's 2088 mV), EN_CTL bit 7 and PLAY bit 7, all inside `0xC000`–`0xC0FF`.
  - To stop: PLAY off, wait while STATUS is busy, EN_CTL off, VMAX back to the firmware value.
  - It refuses to probe unless the block is configured and in direct mode.
- **Tools:**
  - `tools/phone/vibrate.c`: `vibrate [ms] [strength 1-100]` plays one rumble effect.
  - `tools/phone/imu-shake.c`: polls the accelerometer (`inv_icm20x4x`) at 1,000–2,000 samples/s and prints the per-axis standard deviation in 50 ms windows.
  - This makes the test self-checking: the phone measures its own buzz. Nobody touched the phone.
- **10:24:16** `write_efiesp.py efiesp-cityman-haptics.bin` (sha256 `eb3f7cb77070709f7883f38c904aa373011c6ce8ed3ef2b16cfba9b16d1c937b`, from `efiesp-cityman-idlefix.bin`; only `vmlinuz.efi` and `cityman.dtb` differ, 156 files, `SbcpFlightPolicy.p7b` kept). Battery soc 211 (83 %), 53 °C. Kernel #45 up at 10:25:17.
  - `insmod ff-memless.ko qcom-pmi8994-haptics.ko`: probe logs `ERM, square wave, source 0, vmax 2088 mV, rate 5715 us, pwm 2`, then registers `input5`.
- **10:25:36, first buzz (1 s at 100 %):**
  - Accelerometer jitter at rest: 2–5 mg per axis.
  - During the buzz: **z ≈ 500–555 mg, x ≈ 240 mg, y ≈ 45 mg** for exactly the 1.0 s window, back to the noise floor within one 50 ms window after.
  - **The motor runs.**
- **Strength sweep (400 ms each, kernel #45, linear magnitude → VMAX):**

  | VMAX | z jitter |
  |---|---|
  | 696 mV | nothing |
  | 812 mV | 24 mg (slow start) |
  | 928 mV | 86 mg |
  | 1044 mV | 174 mg |
  | 1160 mV | 259 mg |
  | 1276 mV | 330 mg |
  | 2088 mV | 522 mg |

  The ERM stalls below ~900 mV. So the driver gained `qcom,vmax-min-microvolt` (928 mV in the overlay): the smallest non-zero magnitude starts there.
- **10:27:48** `write_efiesp.py efiesp-cityman-haptics2.bin` (sha256 `067821847b5105c0a58880a67264b641a77e71d60a4a6febc58c5c883de8992d`, from the `haptics` image; again only kernel and DTB differ, 156 files, policy kept). Kernel #46 up at 10:28:46; the probe logs `range 928-2088 mV`.
  - **Sweep 1 / 25 / 50 / 75 / 100 %: 84 / 232 / 409 / 476 / 516 mg**, quiet windows 4.5 mg. Every strength now buzzes, rising steadily.
  - **30 ms tap:** one 50 ms window, 35 mg peak (the motor barely spins up in 30 ms).
  - **Early stop:** a 3 s buzz with `vibrate` killed after 0.5 s (closing the device stops the effect) gave a 0.55 s burst. EN_CTL and PLAY read 0 afterwards.
  - **10:29:39, suspend mid-buzz:** a 4 s buzz, then 0.5 s later `suspend-test.sh s2idle 10` (`keep_in_suspend` set through sysfs).
    - The driver's suspend callback stopped the motor in 23 ms. The RTC woke the phone at 10 s (`wakeup_irq` 26), USB was alive after 1 s, and EN_CTL and PLAY were 0 after resume.
    - The only warning was the known `gcc_usb30_master_clk status stuck at 'on'` from USB (15 Dec), not haptics.
  - **Robustness:** 40 taps of 20 ms at 25–100 %, no failures. `rmmod` during a 3 s buzz stopped the motor (registers 0). Reloading and playing again worked, with no errors or oopses in dmesg.
- **One fix after testing (module only; the rebuilt vmlinuz differs only in its build number, so it was not deployed):**
  - The probe takes the firmware's VMAX as the ceiling, but stopping used to leave VMAX at the last strength played. So a reload (or a warm reboot, if the firmware does not reprogram the block) would have lowered the ceiling.
  - Stopping now restores the firmware's VMAX.
  - Tested on #46: after a 25 % buzz VMAX reads `0x24` again, a reload logs `vmax 2088 mV`, and a 100 % buzz gives 531 mg.
- **The vibration motor works under Linux** (as a module, on the firmware's configuration).
- **Not done yet:**
  - The Android AIDL vibrator HAL, which #10 needs before it can close.
  - The short-circuit and play interrupts (SID 3 `0xC0`, IRQs 0 and 1; unused in direct mode).
  - Building it in once it has had more runtime.

## 16 Dec — Battery telemetry: read-only PMI8994 fuel gauge driver (#11)

- **Read-only audit (~10:37, kernel #46; reads only, through the `0-02` regmap debugfs):**
  - FG peripherals at SID 2: SOC `0x4000` (type `0d`, subtype `09`), BATT `0x4100` (`0a`), ADC_USR/BCL `0x4200` (`0b`), memory interface `0x4400` (`0c`, **digital revision 2** at `0x4401`).
  - The memory interface's data registers were skipped, because reading them can advance its address.
- **The firmware leaves the battery-current-limit monitor on** (`0x4246` = `0x80`), so `0x4254` (VBAT) and `0x4255` (IBAT), 8-bit signed, can be read without any write.
  - With the downstream `bcl_peripheral` formula (39 mV/39 mA steps) and this unit's trims (`0x4260` = `0xED`, BATFET gain/offset `0x22`/`0xE0`, `0x4265` = 0 selects BATFET), 115 / −6 decode to **4.38 V, about −0.3 A**. Negative means charging.
  - **Charging:** `MONOTONIC_SOC` rose from 84 % to 87 % in a few minutes. So under kernel #46 the PMI8994 was charging the battery from the PC's USB at idle, on the firmware's charger settings (Linux has no charger code).
- **Memory interface state:** `MEM_INTF_CFG` `0x4440` = 0 (nobody holds access). The address register still held **`0x05CC`**, the voltage/current SRAM word, so something before Linux (most likely UEFI) used this same read path.
- **Owner approval (16 Dec, ~10:40):** for SRAM reads through the memory interface, with writes limited to `0x4440`–`0x4443` (access request, CTL, address). No SRAM writes, no gauge settings, no SMBCHG.
- **Driver, patch 0203** (`drivers/power/supply/qcom_pmi8994_fg.c`, `CONFIG_BATTERY_QCOM_PMI8994_FG=m`, overlay `cityman-battery.dtsi`):
  - Registers a `power_supply` "battery".
  - Capacity comes from `MONOTONIC_SOC`, mapped as in qpnp-fg.
  - Voltage, OCV, current and temperature come from SRAM words `0x550`/`0x588`/`0x58C`/`0x5CC`/`0x5D0`, with the qpnp-fg scales: 152.587 µV/µA per LSB, 0.0625 K per LSB.
  - The read: set `0x4440` bit 7, poll MEM_AVAIL (`0x4410` bit 0, ≤ 3 s), write CTL = 0, then for each word write the 2-byte address and read `0x444C`–`0x444F`, then clear bit 7. Values are cached for 1 s.
  - All writes go through one helper that refuses anything outside `0x4440`–`0x4443`.
  - It refuses to probe on the wrong peripheral types or a revision-3 (IMA) interface.
- **10:47:55** `write_efiesp.py efiesp-cityman-battery.bin` (sha256 `d018d4c784ed4dd91f923027b0fb06930508b48b6b3bd3e984959db3b0b4a24d`, from `efiesp-cityman-haptics2.bin`; only `vmlinuz.efi` and `cityman.dtb` differ, 156 files, `SbcpFlightPolicy.p7b` kept). Kernel #48 up at 10:48:54.
- **Live results:**
  - Probe: `memif rev 2: 88 %, 4236 mV (OCV 4244 mV), -52 mA, 40.2 C`; access released afterwards (`0x4440` = 0, MEM_AVAIL 0).
  - **Sign check:** the FG counts discharge as positive, and the driver flips it to the power_supply convention (+ = charging).
    - **Idle:** −40 to −58 mA. Voltage below OCV, and the BCL IBAT register at +2 (its sign also means discharging).
    - **8 busy loops on all cores:** −1.10 to −1.35 A, voltage down to 3.84–3.90 V, BCL IBAT 15–34 (≈0.6–1.4 A). The battery warmed from 40.2 to 41.0 °C.
    - Back to −62 mA right after the load.
  - **30 reads one second apart:** no errors, ≈0.46 s per read on average (waiting for MEM_AVAIL, up to ~1.4 s, about one FG cycle). `0x4440` = 0 afterwards, and `MONOTONIC_SOC` kept updating.
  - New `tools/phone/battery.sh`: one line of charge, voltage, OCV, current and temperature (`88% 4233 mV (OCV 4244 mV) -40 mA 40.2 C Discharging`).
- **Observation:** after this reboot the phone is not charging at idle (about −45 mA with USB connected), unlike under #46 just before. That is the firmware-configured charger's behaviour (input limit or charger state after boot), not investigated. Reading SMBCHG status registers would explain it (reads only).
- **Not done yet:**
  - Status is derived from the current (±20 mA), not from the charger.
  - No charge counter or cycle count (they need the battery profile's nominal capacity).
  - Reads block for up to about 1.5 s.
  - The Android health HAL.

## 16 Dec — Charger state, read-only: why the phone barely charges under Linux (#11)

- **Read-only dump of the SMBCHG peripherals** (~10:55, kernel #48; SID 2, reads only): CHGR `0x1000`, OTG `0x1100`, BAT_IF `0x1200`, USB_CHGPTH `0x1300`, DC_CHGPTH `0x1400`, MISC `0x1600` (`0x1500` reads `XX`, absent, harmless). Decoded with the downstream `qpnp-smbcharger` register layout (*web*, verified against these values):

  | Register | Value | Meaning |
  |---|---|---|
  | MISC `IDEV_STS` `0x1608` | `0x80` | the PC's port is detected as a **CDP** (charging downstream port) |
  | USB `CMD_IL` `0x1340` | `0x07` | high-current mode, ICL override, not suspended |
  | USB `IL_CFG` `0x13F2` | `0x04` | **input limit 500 mA** (`ICL_STS_1` `0x1307` = `0x24`: AICL done, 500 mA in force) |
  | USB `RT_STS` / `INPUT_STS` | `0x24` / `0x08` | source detected, 5 V present, no over-voltage |
  | CHGR `CHGR_STS` `0x100E` | `0x85` | **fast charge**, no hold-off |
  | CHGR `FCC_CFG` / `VFLOAT` / `TCC` | `0x19` / `0x2B` / `0x02` | fast-charge current 2000 mA, float **4.35 V**, termination 100 mA (FG-based: `CHGR_CFG1` `0x45`) |
  | BAT_IF `0x1208` / `RT_STS` `0x1210` | `0x80` / `0x00` | battery present; no hot, cold, over-voltage or low flags |
  | BAT_IF `CMD_CHG` `0x1242` | `0x02` | charging enabled |

- **Conclusion:** the charger runs on the firmware's settings and charges as hard as its input allows, but the input is capped at 500 mA × 5 V ≈ 2.5 W. With the screen on, idle Linux draws slightly more than that, so the battery supplies the rest (about −45 mA at idle, −1.1 to −1.35 A under full CPU load). Raising the input limit (the port is a CDP, which may supply 1.5 A) would be a charger register write, and that is the owner's call.
- **Display power** (AMOLED, firmware brightness, `efifb`; framebuffer saved and restored): as-is −48 mA, all black −38 mA, all white −132 mA. A full white screen costs ≈ 90 mA and the console ≈ 10 mA, so display content is not where the power goes.
- **Patch 0203 extended** (charger registers read-only; the only write helper still refuses anything outside `0x4440`–`0x4443`):
  - The battery's status, charge type and health now come from CHGR and BAT_IF (downstream `get_prop_batt_status` logic; the taper phase is reported as fast, since mainline has no taper type).
  - The firmware's charge limits are reported (`constant_charge_current_max`, `constant_charge_voltage_max`, `charge_term_current`).
  - New `usb` power_supply: `online`, `usb_type` (APSD), `input_current_limit` (the limit in force after AICL).
  - Overlay: four more `reg` entries (`0x1000`, `0x1200`, `0x1300`, `0x1600`).
- **11:02:35** `write_efiesp.py efiesp-cityman-battery2.bin` (sha256 `bff68672f7159da2547d2b0ac9ae8380303c49fc4a98f10db5c6553e76bf70cf`, from `efiesp-cityman-battery.bin`; only `vmlinuz.efi` and `cityman.dtb` differ, 156 files, `SbcpFlightPolicy.p7b` kept). Kernel #50 up at 11:03:33.
  - Probe: `charger: usb online, input limit 500 mA, status 1 (charging), charge type 3 (fast)`.
  - `battery.sh`: `88% 4224 mV (OCV 4241 mV) -43 mA 40.0 C Charging (Fast), health Good` / `usb online=1 type CDP input limit 500 mA; limits 2000 mA, 4350 mV, term 100 mA`.
  - **All SMBCHG config and command registers (`0x10F0`–`0x16FF` ranges, `0x1240`/`0x1242`/`0x1340`) read back byte-identical** to the dump taken before the driver existed. Nothing was written.

## 16 Dec — USB input limit raised to 900 mA, attended (#11, owner-approved)

- **Owner approval (~11:10):** "I say so - let's go", on the proposal to raise the charger's USB input limit from the firmware's 500 mA to **900 mA while the owner is around, watched**, then decide. Scope: the USB_CHGPTH secure-access unlock (`0x13D0` = `0xA5`) and `IL_CFG` (`0x13F2`) only. Nothing else in SMBCHG (fast-charge current, float voltage, charge enable, temperature limits, timers) is touched. 1500 mA would need its own OK.
- **Tools** (new):
  - `tools/phone/kmod/chg_icl/chg_icl.c`, an out-of-tree one-shot module: `insmod chg_icl.ko ma=900`, only 500 or 900 accepted. It checks the peripheral is USB_CHGPTH (`02`/`04`) and that `CMD_IL` is in high-current mode (bit 0, where `IL_CFG` applies), then writes the unlock and the 5-bit code (8994 table: 4 = 500 mA, 9 = 900 mA).
  - `tools/phone/chg-watch.sh` runs on the phone, so it works without USB. It logs the battery every 5 s and **reverts to 500 mA** at 45.0 °C, above 4.40 V, on any health but Good, on a failed reading, or when its window ends (30 min here).
  - The firmware programs 500 mA again on every boot.
- **11:15:28** watcher started (uptime 738 s): 88 %, 4223 mV, **−38 mA**, 39.5 °C, Good, limit in force 500 mA.
- **11:15:38** `insmod chg_icl.ko ma=900`: `before: CMD_IL 07 IL_CFG 04 ICL_STS_1 24` → `set 900 mA: IL_CFG 09 ICL_STS_1 24`.
  - The limit in force stayed at 500 mA until the next automatic input-current-limit (AICL) run, which the firmware enables periodically (`0x16F5` bits 5:4).
- **About 20 s later** (uptime 767 s): limit in force **900 mA**, battery **+369 mA (charging)**, 4348 mV.
- **Three minutes on** (uptime 955 s, 11:19):
  - Battery +313 mA, still tapering: 367 → 355 → 347 → 337 → 324 → 316 → 313 mA, at 4353–4355 mV (the 4.35 V float). 40.0 °C, 89 %.
  - `CHGR_STS` `0x87` (taper, constant-voltage phase), `ICL_STS_1` `0x29` (AICL done at 900 mA), BAT_IF and USB status normal, no revert. The SoC stayed at 51 °C and USB (RNDIS) stayed up throughout.
- **So the phone charges under Linux at idle once the input allows 900 mA.** The watcher's window ends at about 11:45, when it puts the limit back to 500 mA. Whether to keep 900 mA (and how, e.g. set at boot) is the owner's decision.

## 16 Dec — Charger input limit: 1200 mA by default, with a governor (#11)

- **Owner, ~11:21:** "whatever you decide - but keep in mind - phone is disposable and we want to squeeze the max out of it". Decision: raise the USB input limit as far as this port reliably delivers, by default in every session, guarded on the phone. The boundary kept: the PC, the house and the Lumia 830 are not disposable, so the hardware limits stay the firmware's (float 4.35 V, 2 A fast charge, temperature thresholds), and a governor backs off on heat.
- **`chg_icl.ko`** now accepts 500, 900, 1200 or 1500 mA (8994 codes 4, 9, 13, 16) and is built with every kernel (`build-day1-efi.sh` builds `tools/phone/kmod/*` against the tree, into `out/day1-efi/modules/`).
- **`chg-watch.sh` is now a governor:** `chg-watch.sh [target] [minutes, 0 = no end]`.
  - It sets the target, then checks every 5 s and logs every 30 s (last 2000 lines kept).
  - Battery ≥ 45.0 °C → 500 mA until it is ≤ 40.0 °C again. Above 4.40 V, health not Good, or a failed reading → 500 mA and exit.
  - `touch /tmp/chg-watch.stop` → 500 mA and exit.
- **Load test** (`out/fg/load-chg.sh`: 8 busy cores for 22 s; battery current, input limit in force (`ICL_STS_1`), USB `RT_STS`), kernel #50:

  | Input limit | In force under load | Battery under load | After the load |
  |---|---|---|---|
  | 500 mA (firmware) | 500 | −1.10 to −1.35 A | −45 mA |
  | 1500 mA | **collapsed to 300** (`ICL_STS_1` `0x20`) | −1.22 to −1.57 A | still 300 until the next AICL run, which restored 1500 at idle |
  | 900 mA | 900 (`0x29`) | −0.46 to −0.93 A | +315 mA |
  | **1200 mA** | **1200 (`0x2D`)** | **−0.20 to −0.53 A** | **+303 mA** |

  - At 1500 mA the port or cable sags under the load step and AICL falls to its minimum. The USB link and USB status stayed normal throughout, and no under-voltage flag was set.
  - **1200 mA is the most this port held under full load**, so it is the default.
  - Each load test warmed the battery by ~3 °C (40.7 → 43.7 °C), from the SoC's heat.
- **`tools/phone/session-up.sh`** (phone) and **`tools/session-up.sh`** (PC: pushes the files, then runs it). They bring a fresh boot to the baseline: PMIC watchdog armed with its feeder, `qcom_pmi8994_fg`, governor at 1200 mA (`CHG_TARGET=500` skips it). Each step is skipped if already done.
- **11:37:23** reboot (kernel #50, EFIESP unchanged), up 11:38:19.
  - The firmware had put **500 mA back** (`IL_CFG` `04`), as expected.
  - `bash tools/session-up.sh`: watchdog armed, driver loaded, governor started.
  - 1200 mA in force by 11:38:53, battery **+279 mA** at 90 %, 41.2 °C, Good.

## 16 Dec — Display (#9): survey, 20nm DSI PLL, panel driver, first kernel

- **Panel config (UEFI, local only).**
  - The UEFI image (`dumps/ffu-extract/UEFI.bin`, an ELF wrapping a firmware volume at `0x3000`) holds `DisplayDxe`. Its panel configs are XML.
  - Besides Qualcomm reference panels there are two 1440×2560 dual-DSI ones, **Sergej** and **Duke**, with identical timings (60 Hz, 4 lanes, 829.875 Mbit/s, porches 76/32/16 and 4/2/2).
  - Their init sequences differ in a few `0xF0`-unlocked vendor registers. Brightness is DCS `0x51` (backlight type 3).
  - Disassembled (Thumb-2): `DynamicDSIPanelDetection` reads DCS `0xDA`/`0xDB`/`0xDC` and `PickPanelConfig` takes ID3: `0xDC` = Sergej (also the default), `0xDD` = Duke.
  - ACPI `GPU0._ROM` (DSDT) chooses by four other panel IDs, all with empty buffers, so Windows falls back to the firmware's config.
- **Live, read-only (`devmem`):**
  - The UEFI GOP is 1080×1920, scaled by MDP to the 1440×2560 panel.
  - Both DSI controllers: `6G_HW_VERSION` `0x10030000`, `CTRL` `0x1f5` = **command mode**, 4 lanes. `CMD_MDP_STREAM0_TOTAL` is 720×2560 on each (left/right halves).
  - DSI0 PLL locked at **VCO 1659.75 MHz** (`DEC_START` 43, `FRAC` `0x39000`, indirect, N=1, `HR_OCLK2` /4, `HR_OCLK3` /6 → byte 103.73 MHz, pixel 138.31 MHz). DSI1 PLL is off; both links run from PLL0.
  - **A full-range dump hung the bus:** the phone reset by the PMIC watchdog at ~11:46 and came back on its own. Its last range was MDP top or MMSS misc, probably an unclocked block. Re-read in 256-byte chunks, one call each: both DSI blocks (`0x800` each) read fine. Session restored with `tools/session-up.sh`.
- **Mainline gap:** `dsi_phy_20nm.c` has no PLL (nobody upstreamed one; mainline only fixed the PHY addresses in 2021), and `msm8994.dtsi` has no display nodes. MDP5 (`msm8x94`), DSI 6G v1.3 and the 20nm PHY themselves are in mainline.
- **New:**
  - **Patch 0020:** the 20nm DSI PLL, ported from downstream msm-3.10 `mdss-dsi-pll-20nm`. The byte path is fixed at the firmware's setting (byte = VCO/16), with a free `HR_OCLK3` pixel divider.
  - **Patch 0021:** `panel-microsoft-cityman`, a dual-DSI command-mode driver. It reads the IDs, sends the Sergej/Duke init to both links and controls brightness via DCS. Power and reset are left as the firmware sets them. The mode clock is 276.625 MHz, so mainline's link rate equals the firmware's.
  - **`cityman-display.dtsi`:** MDSS/MDP5/DSI0/DSI1/PHYs/panel, with mmcc's DSI PLL inputs wired.
  - **Config:** DRM and msm as modules; IOMMU framework only (no SMMU driver), so msm uses a CMA VRAM carveout (CMA 128 MB); backlight class.
- **Kernel #51 → `efiesp-cityman-display1.bin`** (sha256 `9a373dc0…`), from `efiesp-cityman-battery2.bin`. Only `vmlinuz.efi` and `cityman.dtb` differ; 156 files; `SbcpFlightPolicy.p7b` present. **EFIESP now has only ~1 MB free.**
- **12:26–12:43 — first msm loads (kernel #53 on `efiesp-cityman-display1.bin`; build numbers ran on from #51 during the compile fixes). Four hangs, each reset by the PMIC watchdog, each back on its own:**
  - **12:26, 12:29, 12:30 (msm without the panel driver).** The phone hangs ~1 s after `insmod msm`. Streaming `/dev/kmsg` with `printk_delay` set (60 ms, so userspace forwards each line before the next step runs) places it after the second `mdss_runtime_suspend`, before the next resume's first line. On this board every child probe attempt resumes and then suspends the mdss parent. The suspend really gates the MDSS AHB/AXI/VSYNC clocks UEFI left on (Linux holds them at an enable count of 0), and genpd then collapses `MDSS_GDSC` under the running display. UEFI leaves no DSI or MDP interrupt enabled (DSI `INTR_CTRL` `0x500`, MDP `INTR_EN` 0), so the trigger is the power-down itself.
  - **12:36: pinning mdss** (`echo on > …/fd900000.display-subsystem/power/control` before insmod) makes msm load cleanly: **`DSI PLL 0: VCO 1659750000 Hz at probe, locked`** (patch 0020 reads the firmware's PLL right), PLL 1 off, MDP5 and both DSI hosts probe (`6G 3:10030000`).
  - **12:37: the panel module then binds msm and hangs after `Pool of 5 CTLs`.** The first enable of `mdss_mdp_clk` timed out in `mmpll0`'s FSM vote ("mmpll0_early failed to enable!": the ACTIVE flag never came up within the 200 µs wait). The MDP's runtime suspends then gate the MDP core clock and drop the `mmpll0` vote, the same APCS bit UEFI votes with (`0xfd8c0100` = 1, `MMPLL0_MODE` `0x40100000`, FSM mode, ACTIVE set; LOCK_DET flickers in 10 of 40 reads).
  - **12:43, unpinned again with `printk_delay`:** same place as 12:30, confirmed.
- **Charger after the watchdog resets:**
  - After one of the resets UEFI left FCC 300 mA, float 3600 mV, status "Full", so the battery powered the phone (−0.6 A) instead of charging. A clean `reboot -f` at 12:41 restored the normal 2000 mA / 4350 mV profile.
  - UEFI's USB input limit also varies from boot to boot: `IL_CFG 1f` (3000 mA, `CMD_IL 05`) on some boots, `IL_CFG 04` (500 mA) on others. The governor sets 1200 mA either way. No charger register was written beyond the approved `IL_CFG`.
- **New: `tools/phone/kmod/mdss_hold`.** A bring-up module that takes one enable on `mdss_ahb/axi/vsync`, `mmss_misc_ahb` and `mdss_mdp` (which votes `mmpll0`) while UEFI still runs them, and keeps the mdss device runtime-active. msm's suspends then never switch anything off under the display. insmod it before `msm.ko`.
- **12:47 — msm drives the panel (half of it).** Order: `mdss_hold`, then msm (`vram=64M`), then `panel-microsoft-cityman`. The bind runs end to end:
  - **One more `mmpll0` timeout,** now in `mdp5_kms_init`'s `clk_set_rate(core, 400 MHz)` (`mdp_clk_src` changes parent). Harmless with the hold.
  - **Clocks and PHYs.** DSI PLL 0 relocks at 1659.75 MHz from our driver; both 20nm PHYs enable; byte 103.734 / pixel 138.3125 MHz on both hosts.
  - **Panel commands reach both links:** every DCS write completes with command DMA done on DSI1 and DSI0.
  - **The ID read (DCS `0xDA`) returns an invalid response,** so the driver falls back to Sergej.
  - **Frames and console.** fbdev gets 1440×2560 out of the CMA carveout, fbcon moves to it ("colour frame buffer device 90x80"), and frames transfer (`CMD_MDP_DONE` on DSI0).
- **Result:** a quadrant test pattern written to `/dev/fb0` changes the **left half only**; the right half keeps the panel's old RAM content. DSI1 never gets `CMD_MDP_DONE`. Mainline 6.12 dropped MDP5 split display (`set_split_display`, `SPLIT_DPL_*`; compared against v6.6), so the single CRTC (one mixer, LM2) feeds INTF1/DSI0 only. UEFI's state has PP0 **and** PP1 configured, i.e. one mixer per half. Next: read UEFI's CTL/LM/split registers and restore split display for bonded command mode.
- **12:55 — how UEFI drives the panel (live, read-only, fresh boot):**
  - `DISP_INTF_SEL` `0x00010100`: INTF1 and INTF2 are both DSI.
  - CTL0: LM0 blends RGB0; `OP 0x00020020` = command mode → INTF1.
  - CTL1: LM1 blends RGB1; `OP 0x00020030` = command mode → INTF2.
  - `SPLIT_DPL_EN` 1, `UPPER` `0x102`, `LOWER` `0x102`: smart panel, INTF2 follows INTF1's trigger (the downstream driver's command-mode values). `SPARE_0` 0, so no single flush.
  - PP0 auto-refreshes; PP0 and PP1 have `SYNC_CONFIG` `0x0008007D` (vsync counter on, the TE input not used).
- **New: patch 0022, `drm/msm/mdp5: split display for bonded DSI command mode`.**
  - The CRTC of a bonded command-mode pair always takes a mixer pair.
  - The DSI0 encoder's CTL keeps the left mixer and INTF1. The DSI1 encoder's CTL gets the right mixer and INTF2, with no 3D pack.
  - Both CTLs are flushed on each commit, both pingpongs get the tear check, and `SPLIT_DPL` is set to UEFI's values.
  - Only `msm.ko` changes, so it was tested on the running kernel without reflashing.
- **13:01 — the whole panel works under mainline msm:**
  - "split display: CTL0 INTF1 + CTL1 INTF2", mixers LM2 + LM5 (the right one).
  - The quadrant pattern written to `/dev/fb0` shows all four quadrants in place, with the yellow band across the top.
  - fbcon text spans both halves.
  - Backlight over DCS `0x51` works on both links. Screen-centre camera levels at a fixed exposure: 229.6 / 125.6 / 54.8 for brightness 255 / 60 / 10.
  - No underruns or pingpong timeouts.
  - Left over: the legacy cursor can't use a mixer pair (`mdp5_ctl_set_cursor: unsupported configuration`, harmless), and the `mmpll0` FSM timeout in `mdp5_kms_init`'s core clock rate change.
- **13:04 — from a cold boot:** `bash tools/session-up.sh`, then **`bash tools/display-up.sh`** (new; it loads drm, `mdss_hold`, msm and the panel in that order) → `card0-DSI-1: connected, 1440x2560`, backlight 128/255, fbcon on the full panel, no errors.

## 16 Dec — Display (#9): why msm's power-down hung the phone, and the fix (patches 0023/0024)

Goal: drop the `mdss_hold` stopgap. Experiments ran with the kernel log streamed over the network (`printk_delay` 20 ms) and `mdss_hold` gaining `mask`/`pin` parameters. Each hang was reset by the PMIC watchdog, and each time the phone came back on its own. All on kernel #53 until 14:08.
- **13:36 reboot.** Then two runs with only part of the hold:
  - **E1 (13:38), hold only `mmpll0`:** hung after msm's second `mdss_runtime_suspend`, the same place as 12:30.
  - **E2 (13:40), all five MDSS clocks held, `MDSS_GDSC` free:** hung at the same place. So the trigger is the power domain, not the clocks.
- **13:42 — E4, `MDSS_GDSC` pinned on, only `mmpll0` held:** msm and the panel came up, survived 3 blank/unblank cycles, and the test pattern was correct. Two separate problems remained.
- **13:46 reboot. New diagnostic module `tools/phone/kmod/mdss_probe`:** it touches only the always-on MMSS clock controller, never MDSS, unless a test asks it to.
  - **`mmpll0` FSM restart, measured** (vote dropped and restored, 6 cycles): ACTIVE drops at once and **comes back after 721–787 µs**. LOCK_DET follows 17–561 µs later. Mainline's `wait_for_pll()` gives up after 200 polls (~200 µs). So every re-enable of the MDP core clock "failed", and msm then wrote MDP registers with the clock off.
  - **13:47, `MDSS_GDSC` collapsed and restored by hand, 4 times** (off in ≤ 1 µs, on in 13–17 µs), first with UEFI's display still running: no hang. The MDSS interrupt (GIC SPI 83) never went pending.
- **13:49–14:02: a read of MDSS `HW_VERSION` after any such cycle hangs the phone.** It reads `0x10090000` fine on a fresh boot. Each run below cycled the domain, then read the register:
  - 13:49: power cycles from earlier on the same boot → hang.
  - 13:53: this run crashed on a bug in `mdss_probe` (it read past its mapping), not a hang. Fixed.
  - 13:55: DSI byte/pixel/escape branches gated before the cycle → hang.
  - 13:57: async-reset (ARES, CBCR bit 2) pulse on MDP/AHB/AXI after power-up, the sequence in the ACPI PEP's `PSTATE_SET 0` → hang.
  - 14:00: UEFI quiesced first (PP0 auto-refresh `0x80000001` → 0, VBIF AXI halt; the port was already idle, `CTRL1 0x30`) → hang.
  - 14:02: clocks off before the collapse and on after the power-up (the driver order) → hang.
  - 14:04: dump of MMCC `0x2300`–`0x235C`. Before and after a cycle it matches except the DSI byte/pixel CLK_OFF bits (their PLL died with the domain); the BCR is 0.
- **Cause, from the Nexus 6P's MSM8994 downstream kernel (`mdss_mdp.c`):** a GDSC enable notifier calls **`scm_restore_sec_cfg(SEC_DEVICE_MDSS = 1, 0)`** with the AHB, AXI and MDP core clocks on. TrustZone controls access to the MDSS registers, and a power collapse resets that configuration.
- **14:06: with `qcom_scm_restore_sec_cfg(1, 0)` after each power-up, `HW_VERSION` reads `0x10090000` after 6 of 6 cycles,** and TrustZone returns 0.
- **Fix:**
  - **Patch 0023** (`clk-alpha-pll`): `wait_for_pll()` polls 2000 times instead of 200.
  - **Patch 0024** (`msm_mdss`): for `qcom,msm8994-mdss`, every runtime resume of the MDSS device restores the secure configuration, with the MDP core clock (`core`) on. genpd always powers the GDSC on before that callback runs.
  - `cityman-display.dtsi`: the MDSS node becomes `"qcom,msm8994-mdss", "qcom,mdss"` and gets `MDSS_MDP_CLK` as `core`.
  - `tools/display-up.sh` no longer loads `mdss_hold`; the module is removed.
- **Kernel #55** (vmlinuz `b69b025b…`, dtb `daadaa9c…`) → **`efiesp-cityman-display2.bin`** (sha256 `d1e8fabb…`, from `display1`: only `vmlinuz.efi` and `cityman.dtb` differ, 156 files, `SbcpFlightPolicy.p7b` present). Written at 14:08:40 with `--expect-current 9a373dc0…`, read back and verified. Reboot.
- **14:10 — msm and the panel with no hold at all.**
  - During probe the MDSS device suspends and resumes 7 times, with real collapses: the DSI PLL reads "VCO 0 Hz at probe" because the collapse reset it.
  - Split display came up, the PLL locked, and the quadrant pattern was correct.
  - **15 blank/unblank cycles** (5, then 10). All 15 came back On. `MDSS_GDSC` was **off** while blanked in 8 samples; the rest were taken before msm's autosuspend ran.
  - No "failed to enable", no secure-config failure, no underrun or timeout.
- **14:15 — cold boot, official path:** `tools/session-up.sh`, then `tools/display-up.sh`, with no `mdss_hold` anywhere → `card0-DSI-1: connected, 1440x2560`, fbcon on the whole panel, 0 errors.

## 16 Dec — GPU (#9), first try: kernel #56 left the phone without USB

- **Plan.** The Adreno 430, starting from the Lumia 830's GPU route (headless test first, the VRAM carveout, linux-firmware microcode, an Alpine chroot with Mesa). New pieces:
  - `cityman-gpu.dtsi`:
    - The GPU node.
    - `VDD_GFX` for the GX power domain from the RPM's PMI8994 `s2` regulator, as downstream (`pmi8994_s2_corner`) and Windows (`/clk/oxili`) let the RPM run the rail.
    - The directly controlled SPMI `s2` disabled.
  - Patch 0025: the RPM `ocmemgx` clock for msm8994.
  - Patch 0026: a timeout on the A430's SP/TP power-on poll.
  - `CONFIG_QCOM_OCMEM=m`.
- **Found while reading the live state (kernel #55):** mainline's `msm8994-msft-lumia-octagon.dtsi` registers PMI8994 S2 (`VDD_GFX`) as a directly controlled SPMI regulator with no consumer. So at every boot Linux wrote it (`s2: Bringing 760000uV into 980000-980000uV`), and at 32 s switched it off as unused (`s2: disabling`), behind the RPM's back. It reads `disabled` at 1105 mV afterwards.
- Kernel **#56** (vmlinuz `7bec2bf5…`, dtb `1b8dca73…`) → `efiesp-cityman-gpu1.bin` (sha256 `47e27737…`, from `display2`: only `vmlinuz.efi` and `cityman.dtb` differ, 156 files, `SbcpFlightPolicy.p7b` present). Battery 94 %. **14:37:42–14:37:44 written** with `--expect-current d1e8fabb…`, read back and verified. 14:37:54 reboot.
- **14:38:00 the phone dropped off USB and never came back** (no RNDIS after 7 min). Desk camera: the init's status page (about 30 lines) on efifb, too small to read at this distance. So userspace probably runs, without a USB link.
- **Cause** (the owner's photo of the status page: `qcom_rpm_smd_regulator …regulators-0: l13: devm_regulator_register() failed, ret=-517`, dwc3 and the QMP PHY "deferred probe pending", `rndis: setup failed`):
  - 980 mV cannot be set on the RPM driver's `pmi8994_hfsmps` ranges (350 mV + 12.5 mV steps up to 1350 mV, then 25 mV steps). So `s2` failed to register. With it the whole PMI8994 RPM regulator device failed, including `s1` and the boost-bypass that PM8994's regulators hang off.
  - PM8994's regulators (`l13` …) then deferred for ever: no supplies for the USB PHYs and the SD card. No SD log was written for #56.
- **Recovery:** the owner force-reset the phone (Volume Down + Power) three times; the first two times the boot menu's default (Linux) ran again. On the third, Windows Loader: W10M up at 15:01:54, the watcher (`flash-femto-when-ready.ps1 -Image efiesp-cityman-display2.bin`) wrote `display2` with WPinternals from 15:02:41 to 15:03:29 (exit 0), Linux #55 up at 15:04:22.
- **The rail by hand on #55** (`tools/phone/kmod/rpm_probe`, new: raw RPM requests for PMI8994 S2 (`smpb` 2) and the GPU/OCMEM RPM clocks):
  - **A voltage request (`uv`) for S2 resets the whole phone at once**, even a valid 975 mV (15:05:17, and 15:06:25 alone). The RPM runs S2 by corner; Linux must never send it a voltage. So kernel #57 (an RPM `s2` regulator at 975 mV, built, never flashed) would have reset-looped.
  - Accepted (return 0, phone fine): corner (`corn`) 1, 3, 4, 5; enable (`swen`) 0 and 1; the RPM GPU clock (`gfx3d`, clk2 id 1) at 150 and 27 MHz; the RPM `ocmemgx` clock (clk2 id 2) at `INT_MAX`, patch 0025's boot handoff value (15:09:34).
  - The SPMI read-back of S2 never changes (`disabled`, 1105 mV), whatever the RPM was asked. It does not show the RPM's control.

## 16 Dec — GPU (#9): GMEM from OCMEM, the GPU powers up; its first memory fetch resets the phone

- **Kernel #58** (vmlinuz `7f363d20…`, dtb `13b0e447…`): `cityman-gpu.dtsi` without any S2 regulator (Linux leaves the rail to the RPM), the SPMI `s2` still disabled, the GPU at 150 MHz at most. → `efiesp-cityman-gpu3.bin` (sha256 `1f699e3b…`, from `display2`, only `vmlinuz.efi` and `cityman.dtb` differ). 15:17:47 written with `--expect-current d1e8fabb…`, verified; up at 15:18:50. No more `s2: disabling`.
- **15:19 `display-up.sh`** (now also loads `ocmem.ko`; msm with `allow_vram_carveout=1`): the panel comes up and msm binds the GPU (`4.3.0.2: no IOMMU, fallback to VRAM carveout!`), but `Cannot look up sram phandle`. `a4xx_gpu_init()` looks for OCMEM on the DRM device (the display controller), not on the GPU: **patch 0027** (a3xx already does it right).
- **15:21:40 reset** right after `msm_gpu_init`, with 0027's `msm.ko`: OCMEM's first allocation. Mainline's `OCMEM_REG_PSGSC_CTL(i)` steps 1 byte instead of 4 (downstream: `0x3c + 4 * i`), so region 1's power state went to `0x3d`, an unaligned 32-bit write to device memory, which faults on arm64: **patch 0028**.
- **15:25 with 0028:** `ocmem: could not lock: -5`; msm then fails the whole bind, display included.
  - `tools/phone/kmod/ocmem_lock` (new): TrustZone answers **every** OCMEM lock with its generic error: the GPU's 1.5 MB in either mode, 512 KB, 2 MB, the video client, unlock first. `restore_sec_cfg(OCMEM = 5)` returns 0.
  - `tools/phone/kmod/ocmem_regs` (new): after `ocmem.ko`'s probe, OCMEM reads `HW_VERSION 0x10060000`, regions 0–2 `CORE_ON` (`0x2222`), region 3 off, `REGION_MODE_CTL` 0, graphics MPU 0–0. **15:28:57 a write of the graphics MPU window reset the phone.** 15:30, without `ocmem.ko` (so no `restore_sec_cfg`), **even a read of OCMEM's registers reset it**.
  - **Windows' `qcocmem8994.sys`** (from the backup's MainOS, disassembled, kept in `dumps/`) makes no TrustZone call. It reads the ACPI `OMEM.MEMI` package (4 regions, base `0xFEC00000`, graphics MPU 0 to `0x180` pages, and a last field, 1 here). With that field set it never writes `REGION_MODE_CTL` or the graphics MPU. The firmware sets them up at boot; the OS only powers the macros.
  - **Patch 0029:** a DT property `qcom,static-config` for such firmware: keep the probe's `restore_sec_cfg`, power the macros, no lock call, no MPU or region mode writes. `&ocmem { qcom,static-config; }` in `cityman-gpu.dtsi`.
- **Kernel #61** (the module-only builds count too) → `efiesp-cityman-gpu4.bin` (sha256 `66ccf176…`, from `display2`, same two files differ, 156 files, `SbcpFlightPolicy.p7b` present). 15:33:53 written with `--expect-current 1f699e3b…`, verified; up at 15:34:55. **15:35 `display-up.sh`: display up, the GPU bound, its 1.5 MB GMEM allocated from OCMEM**, no TrustZone call.
- **15:35:55 first GPU power-up** (rail voted by hand, `rpm_probe s2_corn=4 s2_en=1`; `tools/gpu-up.sh NOGL=1` pushes the microcode and opens the render node): **reset about 1 s after `loaded qcom/a420_pm4.fw`**, nothing more in the log.
- **15:38–15:44 msm's power-up by hand, one step at a time** (`tools/phone/kmod/gpu_probe`, new, a 300 ms pause after each printed step so the log stream gets it out):
  - The OXILI CX and GX power domains read on (`GDSCR 0xa0282000`); all four clocks enable.
  - **The RPM clock trap:** an RPM clock ignores `set_rate` while it is off, and its starting rate is `INT_MAX`. msm sets the OPP rate *before* enabling its clocks, so it really asks the RPM for its highest GPU clock. Set after the enable, 150 MHz sticks. Still to fix.
  - At 150 MHz and at the RPM's maximum alike: `RBBM_HW_VERSION 0x00010011`, `POWER_CNTL_IP 0x00778001`; writing `0x778000` (msm's `a4xx_pm_resume`) powers SP/TP on at once (`POWER_STATUS 0x00140003`).
- **15:47 a trace build of `msm.ko`** (temporary, a print and 300 ms pause at each stage; built by `tools/gpu/trace-msm/`): every stage of `a4xx_hw_init` passes (VBIF, RBBM, GMEM base, clock gating, CP protection, interrupt mask, ring buffer, PM4 and PFP microcode, ME start). **The reset comes in `a4xx_me_init`: the first time the GPU itself reads memory**, its ring buffer in the DDR carveout (`0xd4e00000`). 15:56 the same with `panic_on_oops` 0: a hard reset with no oops, so no CPU fault.
- **The GPU's SMMU** (ACPI `MMU3` at `0xFDB10000`, 3 context banks, `XPUE` 1; downstream's `kgsl_iommu`, secure ID 18) with all the GPU clocks on:
  - A read of its global `CR0` reset the phone (15:48:59, 15:51:58). `restore_sec_cfg(18)` returns -22 (unknown to this TrustZone); a read after it reset too (15:50:07). Context bank 0's `SCTLR` (`0xfdb18000`) also reset it (15:53:36).
  - **15:54:44 with `panic_on_oops` 0: `synchronous external abort` (ESR `0x96000010`), and the phone survives.** So every register of this SMMU is closed to the OS. The Lumia 830's same-family SMMU was open (its global space read `CR0 1`, bypass).
  - Windows' `qcsmmu8994.sys` makes no SMC or HVC call: MMIO only. It reads the ACPI methods `PTCA`, `AGPA`, `XPUE`, `VRTO`, `CTXI`, `OFFI` and `S2CB`. With `XPUE` set and a flagged bank (MMU3's `CTXI` flags bank 2) it takes a mode of its own (not yet read). The power engine `QCpep8994.sys` makes no `restore_sec_cfg` call.
- **State:** the display path with the GPU bound is safe (`display-up.sh`). **Do not put the A420 microcode in the firmware path** (`tools/gpu-up.sh`): msm then powers the GPU up at the next open of a DRM file, and its first fetch resets the phone. Next: how Windows gets MMU3 working (the `XPUE` mode of `qcsmmu8994.sys`), then the GPU rail through `rpmpd` and the RPM clock order.

## 16 Dec — GPU (#9): how Windows opens the GPU's SMMU, and the GPU's first fetch works

- **Windows' route, from the drivers in the backup's MainOS** (`tools/windows/re/`):
  - `qcsmmu8994.sys` makes no SMC itself. With ACPI `XPUE` set (MMU3: yes) it opens a device interface of `QcTree8994.sys` (the TrEE driver) and sends it IOCTL `0x568004`: a request for a raw TrustZone call, which `qcscm8994.sys` makes.
  - The calls: **`IOMMU_SECURE_PTBL_SIZE(0)`** (SMC `0x02000c03`); a contiguous block of that size, aligned to 16 KB; **`IOMMU_SECURE_PTBL_INIT(addr, size, 0)`** (`0x02000c04`), once per boot; then **`restore_sec_cfg(id, 0)`** (`0x02000c02`) before it programs the SMMU, between a halt and a resume of the SMMU (`MICRO_MMU_CTRL`). It never touches `sCR0`.
  - The ID comes from each SMMU's ACPI `GUID`. MMU3 (`9833c712-…`) maps to **18**, the same as downstream's `kgsl_iommu`. Downstream's `msm_iommu_sec` also gives TrustZone its page-table pool at boot, before any restore.
- **16:08:49 (kernel #61, after `display-up.sh` and the rail vote):** `gpu_probe ptbl=1 step=2 sec_id=18 glob=1`:
  - `PTBL_SIZE` → 0, 0x25000 bytes; `PTBL_INIT` → 0.
  - **`restore_sec_cfg(18)` → 0** (before the pool: -22).
  - The read of the SMMU's global `sCR0` at 16:08:53 **reset the phone at once**, even with `panic_on_oops` 0: the global space stays TrustZone's.
- **16:10:08 (after the reboot): the same with `smmu=2` (context bank 0) instead.**
  - `SCTLR` (`0xfdb18000`) reads `0x00000000` and `FSR` reads 0, with no abort. The context banks are open after the restore.
  - Translation is off in bank 0, so the GPU's transactions should pass through untranslated, which is what msm's VRAM carveout expects.
  - busybox ran the module's init a second time: `PTBL_INIT` → -22 (the pool is there already), and the restore → 0 again.
- **16:11:13: `restore_sec_cfg(18)` again, then `tools/gpu-up.sh NOGL=1` (16:11:21).**
  - msm loaded the microcode and powered the GPU up. It got through `a4xx_me_init`, the CP's first fetch from DDR, with no error and **no reset**.
  - The same step reset the phone at 15:35 and 15:56, before the restore.
- **~16:12, a read of msm's `gpu` debugfs file reset the phone.** msm's A4xx register dump list covers dword offsets 0x4000–0x6BEE, which on the A430 is the SMMU (GPU base + 0x10000), global space included. msm's crash-state capture after a GPU hang walks the same list. **Patch 0030** leaves the SMMU out for the A430.
- **16:17:19, after `display-up.sh`:** page-table pool and restore → 0. Then `ALP=1 tools/gpu-up.sh` (the new Alpine 3.21 Mesa 24.2.8 chroot, 248 MB in `/tmp/alp`):
  - The microcode loaded at 16:17:47; **the phone reset at 16:17:50**, with nothing more in the log.
  - Likely cause: between the power-up and eglinfo's first submit, msm runtime-suspended the GPU. Collapsing the OXILI power domains loses TrustZone's SMMU config, as an `MDSS_GDSC` collapse loses MDSS's. The next power-up's first fetch then resets the phone. genpd had listed both OXILI domains off since the first power-up.
  - Downstream redoes the restore at every GPU power-up: kgsl detaches and re-attaches its IOMMU on each power cycle, and the attach runs `msm_iommu_sec_program_iommu`.
- **Patches 0030–0032, kernel #62:**
  - **0031:** with `qcom,iommu-secure-id` on the GPU node (`cityman-gpu.dtsi`: 18), msm gives TrustZone its page-table pool when the GPU binds and restores the secure config after every power-up, with the clocks on.
  - **0032:** `clk-smd-rpm` keeps a rate set while the clock is off. It used to drop it, so the GPU came up at the RPM's highest clock.
- **16:21:53 `write_efiesp.py efiesp-cityman-gpu5.bin`** (sha256 `b182e6fe…`, from `display2`; only `vmlinuz.efi` and `cityman.dtb` differ, 156 files, `SbcpFlightPolicy.p7b` kept), `--expect-current 66ccf176…`, read back and verified. Reboot 16:22:02; **kernel #62** up (vmlinuz `21c363ca…`, dtb `a2415351…`).
- **16:23 `display-up.sh` on #62:** msm bound the GPU and gave TrustZone its page-table pool, with no error.
- **16:24:10 `ALP=1 tools/gpu-up.sh FRAMES=120`, rail voted by hand: the GPU runs.**
  - Mesa: `OpenGL core profile renderer: FD430`, OpenGL 3.1 core, OpenGL ES 3.1, Mesa 24.2.8.
  - `gltest` ran 120 frames of 3 full-screen blended layers (1440×2560) in 1.02 s, with no reset. **But the pixels read back black** (`centre 0,0,0 corner 0,0,0`).
  - **16:24:47, `FD_MESA_DEBUG=sysmem`** (render straight to memory, no GMEM): `centre 255,0,0 corner 0,0,255: DRAWN CORRECTLY`, 96.8 frames/s. Through GMEM: black again. So the GPU renders, but its GMEM (OCMEM) accesses are lost.
- **Windows' `qcocmem8994.sys`, read again:**
  - The ACPI `OMEM.MEMI` flag (1 here) does not mean "the firmware set OCMEM up". With it set, Windows routes OCMEM through TrustZone calls, through TrEE like the SMMU driver: `restore_sec_cfg(5, 0)`, then **`OCMEM_LOCK` (`0x02000f01`)** with (client 1, offset, size, mode), the same arguments as Linux's `qcom_scm_ocmem_lock()`. So patch 0029's premise was wrong.
  - **Cause:** mainline's `qcom_scm_ocmem_lock()` and `qcom_scm_ocmem_unlock()` have no `.owner = ARM_SMCCC_OWNER_SIP`. qcom_scm uses `convention: smc arm 32` on this phone, so they go out as `0x00000f01`, which TrustZone rejects (-EIO).
- **16:27:44, `ocmem_lock sip=1` (SMC64 `0x42000f01`):** -1. This TrustZone takes SMC32 calls only.
- **16:28:11, `ocmem_lock sip=1 smc32=1 keep=1` (`0x02000f01`, client 1, offset 0, 1.5 MB, wide): → 0.** busybox's second run got -2 (already locked). Right after, **gltest through GMEM: `centre 255,0,0 corner 0,0,255: DRAWN CORRECTLY`**, 60 frames in 0.51 s (117 frames/s).
- **Patch 0033** makes both OCMEM calls SiP calls. Patch 0029 is dropped, along with `qcom,static-config`, so mainline's lock path runs. The GPU clock idles at 27 MHz (msm's slow rate) now that patch 0032 keeps rates set while the clock is off. Kernel **#63**: vmlinuz `6b6b2f87…`, dtb `807a5d86…`.
- **16:30:12 `write_efiesp.py efiesp-cityman-gpu6.bin`** (sha256 `391e3f2b…`, from `display2`; only `vmlinuz.efi` and `cityman.dtb` differ, 156 files, `SbcpFlightPolicy.p7b` kept), `--expect-current b182e6fe…`, read back and verified. Reboot 16:30:21; **kernel #63** up at 16:31:16. session-up, then display-up: OCMEM `8 ports, 3 regions, 32 macros, interleaved`, the panel connected.
- **16:31:32 `ALP=1 tools/gpu-up.sh FRAMES=300` on #63, nothing by hand except the rail vote (gpu-up.sh now loads `rpm_probe`):**
  - Mesa reports FD430, OpenGL 3.1 core and ES 3.1.
  - **`gltest` through GMEM: `centre 255,0,0 corner 0,0,255: DRAWN CORRECTLY`**, 300 frames of 3 full-screen blended layers (1440×2560) in 2.49 s (120 frames/s).
  - Temperatures were unchanged (GPU zone 48 °C).
- **16:33, `kmscube -D /dev/dri/card0 -c 1500`** (Alpine's kmscube, run in the chroot; its stdin must stay open, or it reads EOF as a key press and stops): **the spinning cube is on the panel** (desk camera), 1499 frames in 25.1 s = **59.8 frames/s** (vsync). The GPU renders and msm scans it out. No GPU fault, hang, recovery or underrun in the log; GPU zone 46 °C afterwards.

## 16 Dec — Display (#9): the console goes black after the GPU's first power-up (fixed: patch 0034)

- **~16:47, kernel #63:** the owner reported the screen black. The phone was alive: DPMS On, backlight 128, fbcon's framebuffer (`stolenfb`) on plane 0. Each console write logged `pp done time out, lm=2` and drew nothing; blank/unblank didn't help.
- **Repeated step by step after a reboot (16:50–17:12), each step checked on the desk camera:**
  - **16:53** display-up: the console shows.
  - gpu-up + gltest: black from then on. Noise written to `/dev/fb0`: black.
  - kmscube: the cube shows (59.8 frames/s).
  - Console writes still raise MDP and DSI interrupts (+17 / +6), so frames go out. Reading `/dev/fb0` back gives what was written.
  - **16:56 (new boot):** display-up shows the console. Then **`gpu_probe step=2 sec_id=18` alone** (GPU clocks on, `restore_sec_cfg(18)`, clocks off, no GPU run): black.
- **Wrong leads, ruled out:**
  - A TrustZone protection around the page-table pool. A debug `msm.ko` logged the pool at `0xd4d80000`, just below VRAM (`0xd4e00000`). 17:06: the pool moved 16 MB into a 32 MB block above VRAM (`0xd9e00000`): still black.
  - A fixed range at the start of VRAM. 17:09: a 16 MB VRAM spacer moved `stolenfb` to `0xd5e0b000`: still black. On an earlier boot, kmscube's buffer at `0xd5c34000` showed fine.
- **Cause:** `mmss_s0_axi_clk` (`clk_summary`: 0, off). It is the GPU's `mem_iface` clock and the MMSS NoC's AXI port to DDR, which every multimedia master uses, the MDP included. Mainline marks it only `CLK_IGNORE_UNUSED`. The bootloader's "on" lasts until the GPU's runtime suspend disables it. After that the MDP fetches black, except while the GPU is busy (kmscube).
- **17:12 `insmod s0hold.ko`** (a scratch module that just holds that clock on, `out/gpu/kmod_src/s0hold`): **the console is back at once.**
- **Patch 0034** makes `mmss_s0_axi_clk` `CLK_IS_CRITICAL`, like its sibling `mmss_mmssnoc_axi_clk`. Kernel #64.
- **17:12:31 `write_efiesp.py efiesp-cityman-gpu7.bin`** (sha256 `d2887ec3…`, from `display2`; only `vmlinuz.efi` and `cityman.dtb` differ, 156 files, `SbcpFlightPolicy.p7b` kept), `--expect-current 391e3f2b…`, read back and verified. Reboot 17:12:39; **kernel #64** up at 17:13:37 (vmlinuz `d3617703…`, dtb unchanged `807a5d86…`). The stock `msm.ko` is back: the debug builds' strings are gone.
- **17:15, #64:**
  - session-up, display-up, then `ALP=1 tools/gpu-up.sh FRAMES=300`: GMEM `DRAWN CORRECTLY`, 120 frames/s.
  - 3 s later, with the GPU idle: `mmss_s0_axi_clk` enable count 1. **A console write shows on the panel** (camera). No `pp done` timeout beyond the usual one at boot.
  - kmscube: 599 frames in 10.0 s (59.8 frames/s). **After it exits, the console is back** and takes new text (camera).

## 16 Dec — GPU (#9): the GPU behind its SMMU (qcom_iommu, patch 0035), and why display-up reset the phone

Setup (kernel #65 on): `CONFIG_QCOM_IOMMU=y` with passthrough as the default domain; an SMMU node for the OS's context banks 0/1 at `0xfdb18000` (`qcom,msm8994-iommu`, secure id 18, no global `reg`); `iommus` on the GPU node. Patch 0035 makes qcom_iommu program the banks again after every power collapse (verified: the attach programs both banks, `SCTLR 10e7 TCR 80802020`; after a put/resume TTBR0 is back). Debug module: `tools/phone/kmod/smmu_probe`.

- **17:38:25 `write_efiesp.py efiesp-cityman-gpu8.bin`** (#65, sha256 `c7c21307…`, `--expect-current d2887ec3…`), verified; up 17:39:36.
- **The GPU's first fetch through the SMMU faulted** (iova `0x1001000`, the ring buffer; FSYNR0 `0x583`, an unprivileged access). The CPU's walk of the tables was right. smmu_probe's address-translation matrix on a scratch table: every leaf with AF=1 gives an access flag fault, whatever SCTLR says, unless SCTLR.AFFD (bit 3) is set. **Patch 0035 sets AFFD.**
- msm's crash dump after that hang read register `0x1000` (the VMIDMT): synchronous external abort. **Patch 0030 now also skips the VMIDMT (`0x1000`–`0x13ff`) and the XPU (`0x2c00`–`0x2cff`).**
- **18:02:31 reading a bank's ACTLR, TCR2 or CONTEXTIDR gave an SError and reset the phone.** Never read those three. SCTLR/TCR/TTBR0/FSR/FSYNR0/FAR/PAR/ATSR/TLBSTATUS read fine after the restore. 18:06 another matrix run reset mid-run (after writing TCR2 = 0).
- **18:08:43 `efiesp-cityman-gpu9.bin`** (#66, `88bd3f03…`, `--expect-current c7c21307…`), verified; up 18:09:56.
- **18:18:44 display-up reset the phone** (as 2 of 3 did on #65). PON afterwards: **POFF_REASON1 `0x02` (PS_HOLD), not `0x04`**: with `bite_on_panic` a Linux panic shows `0x04`, so the SoC was reset from outside Linux (TrustZone).
- **18:24, #66, a display-up that got through:**
  - gltest through the SMMU: **DRAWN CORRECTLY, 120 frames/s, no faults.**
  - After the GPU and SMMU suspended (GX GDSC off), a second gltest: DRAWN CORRECTLY, so the banks come back after a collapse.
  - kmscube on the panel: 59.76 frames/s (camera).
  - 18:28–18:29: S2 (VDD_GFX) off and on right before a GPU power-up, or before an MDSS unblank, was fine.
- **18:30:58 `gpu10`** (#67, `3df7c992…`): `assigned-clock-rates` 27 MHz for gfx3d on the GPU node (on the SMMU node it was lost: the RPM clock is not registered yet at the SMMU's probe). Verified 27 MHz after msm's probe. It did not change the resets: #66 had reset at 27 MHz set by hand.
- **Bisecting the display-up resets.** Stability cycle = `reboot -f`, session-up, display-up, gpu-up (`out/iommu/cycle.sh`, not tracked). Every reset came at the same point: after `adreno …: Adding to iommu group 0` and the MDSS's first `Fixed dependency cycle(s)`, before the DSI PHYs' probe.
  - #67: 18:32 OK; 18:34 and 18:35 reset (vote 2 s ahead); 18:41 and 18:42 reset with `VOTE=0`: **the VDD_GFX vote is not it.**
  - 18:38, smmu_probe `gxfirst=1`: GX on for 3 s without the SMMU restore, twice: fine.
  - 18:44, GX on plus an MDSS `restore_sec_cfg(1)` from smmu_probe: reset. Confounded: MDSS was unclocked without msm.
  - **18:46:31 `gpu11`** (#68, `82af83ca…`), GPU node without `power-domains`: 18:47 and 18:49 reset, 18:50 OK.
  - **18:54:08 `gpu12`** (#69, `71a267b5…`), pool given at the first attach: **the MDSS stage passed 4 of 4**, but the phone reset 4 of 4 at the GPU's bind, right after `iommu sec: pgtable size`.
  - 19:03 (#69), smmu_probe `pool=1`, the pool handed over by hand at `0xd4d80000`: `ptbl_init` 0, then **the SMMU's `restore_sec_cfg(18)` → -22**, again 17 s later. display-up right after: **reset at the MDSS stage.**
  - 19:06 (new boot), the same with a 1 MB block (`0xd4e00000`): restore -22 again. display-up: **the MDSS stage passed**; the GPU bind failed, since the pool can only be given once.
  - **19:09:02 `gpu13`** (#70, `398a41a4…`), boot-time pool in its own 1 MB block (`0xd4e00000` each boot): **4 of 4 reset**, so alignment is not it.
  - **19:17:11 `gpu14`** (#71, `99d327a4…`), zeroed pool: 3 of 4 reset (19:19 OK, gltest 120 frames/s).
  - 19:26 and 19:28, debug `msm.ko` (#72 build, prints around patch 0024's MDSS restore): both reset with none of the prints on the PC. So the reset came before or just after msm's first MDSS restore; a print made a moment before a reset may never get out over USB.
  - **19:31:24 `gpu15`** (#73, `3f360446…`), pool in a `no-map` reserved 2 MB block (`0xbfe00000`, never mapped by Linux): 3 of 4 reset, so where the pool sits is not it.
  - **19:39:55 `gpu16`** (#74, `658b4ada…`), pool at the first attach, the GPU node with GX again, no bank writes after a failed resume: **display-up 4 of 4 OK**, but the GPU bind failed with -22. The driver core resumes the SMMU at boot for the banks' probe; that resume's restore, without a pool, was refused, and runtime PM stayed in error.
  - **19:47:04 `gpu17`** (#75, `b4fce493…`), pool in the resume: given at boot by that same driver-core resume: **4 of 4 reset.**
- **The rule:** with the pool given before msm's first MDSS power-up, display-up reset the phone in 26 of 33 tries (#65–#75). Given after it (#69, #74, #76): 12 of 12 passed that point. Where the pool sat made no difference (CMA, 1 MB aligned, zeroed, no-map). #64 (patch 0031) gave the pool at the GPU's bind, also at `0xd4d80000`, and never reset.
- **Fix, patch 0035:**
  - TrustZone's pool at the first attach, just before that attach's resume.
  - Resumes before the pool skip the restore.
  - No bank writes (attach) or TLB sync after a failed resume.
- **19:55 `gpu18`** (#76, `5d82ea2d…`, `--expect-current b4fce493…`), verified. **4 of 4 cycles clean** (19:56–20:01): display-up; `iommu sec: pgtable size: 151552, at 0x…d4d80000` at the GPU's bind; `bound fdb00000.gpu`; gltest DRAWN CORRECTLY at 120 frames/s; 0 faults.
- **20:02, #76:** with the SMMU and GPU suspended (GX off), gltest again: DRAWN CORRECTLY, 120.7 frames/s. kmscube 59.76 frames/s on the panel (camera), 0 faults.
- **Still open:**
  - msm still takes every buffer from its 64 MB VRAM carveout. Escaping it needs the display's SMMU (MMU0, secure id 1).
  - Its TrustZone restore must come before the pool, as above.

## 16 Dec — Display (#9): the display behind its own SMMU (patch 0036), no more VRAM carveout

- **20:05–20:12, #76: the pool rule only concerns msm's first MDSS power-up.**
  - With the pool given, 5 blank/unblank cycles, MDSS_GDSC off within 1 s each time, so `restore_sec_cfg(1)` ran with the pool present.
  - The console came back each time (camera), and gltest was DRAWN CORRECTLY afterwards.
  - ~5 `pp done time out` per blank, logged while blanked only. They came before the display SMMU too.
- **The display's SMMU** is ACPI MMU0: `0xfd9cc000`, length `0xB000`, the global space plus banks at `0xfd9d4000`/`5000`/`6000`. Bank 0's IRQ is GSI 79 (SPI 47), edge. This matches downstream's `mdp_iommu`: secure id 1 (MDSS), bank 0 non-secure, banks 1–2 secure, clocks MDSS AXI + AHB, MDSS GDSC.
  - `cityman-display.dtsi` gets a qcom_iommu node for bank 0 under the MDSS node, so it probes with msm, with `iommus` on the MDP.
  - The identity attach in 0035 no longer writes a bank whose SMMU did not resume.
- **20:14:00 `write_efiesp.py efiesp-cityman-gpu19.bin`** (#77, sha256 `5c71b726…`, `--expect-current 5d82ea2d…`), verified.
  - 20:15 cycle: display-up OK, gltest DRAWN CORRECTLY.
  - msm now allocates through the IOMMU: no VRAM carveout, and `stolenfb` (14.7 MB) at display IOVA `0x3000`.
  - **The panel stayed black:** every MDP fetch (IOVA `0x3000`–`0xc4c200`) took a permission fault, FSR `0x40000008`, FSYNR0 `0x1a3`. That FSYNR0 has PNU set: privileged reads. The GPU's were `0x583`, unprivileged.
- **20:19–20:21, `mdp_ats` (`tools/phone/kmod/mdp_ats`):** hardware translations of IOVA `0x3000` through bank 0. The leaf was ordinary: AP 01, AF 1, nG 1, SH 2.
  - SCTLR as programmed (`0x10ef`, with AFFD): the privileged read faults (PF), the user read gives the page.
  - Without AFFD both reads take an access flag fault, as on the GPU.
  - The leaf's AP rewritten by hand:

    | AP | Privileged read | User read |
    |---|---|---|
    | 00 | OK | PF |
    | 10 | OK | PF |
    | 01 | PF | OK |
    | 11 | PF | OK |

  - So this SMMU keeps privileged and unprivileged accesses apart by AP[1]. Every mapping without `IOMMU_PRIV` has AP[1] set.
- **Patch 0036, first try (`msm.ko` only, on #77, 20:23):** everything in msm's display address space mapped `IOMMU_PRIV`.
  - **The console showed through the SMMU.**
  - The DSI command buffer at `0x2000` faulted instead, FSYNR0 `0x183`, PNU clear: the DSI hosts' command DMA reads unprivileged.
- **Patch 0036 as kept (20:27):**
  - An address space gets a `prot` ORed into its mappings: `IOMMU_PRIV` for msm8994's display address space.
  - A kernel-internal BO flag, `MSM_BO_MAP_UNPRIV`, keeps it off the DSI command buffers.
  - Results: **0 faults, 0 DSI errors**, DCS brightness works, and the console shows (camera).
- **20:28, both SMMUs at once:**
  - kmscube: 1080 frames in 18.07 s = **59.76 frames/s** on the panel (camera).
  - 5 blank/unblank cycles (MDSS collapse, banks reprogrammed): console back each time, 0 faults.
- **20:31:01 `efiesp-cityman-gpu20.bin`** (#79, sha256 `b95397d2eb8d0e2f7e0698dcc9c1e98f258f19d4254aa72adbbc1d69ec161d5c`, `--expect-current 5c71b726…`), verified.
  - display-up no longer passes `vram=`/`allow_vram_carveout=1`.
  - **4 of 4 boot cycles clean** (20:32–20:37): gltest DRAWN CORRECTLY at 120 frames/s, 0 SMMU faults, 0 DSI errors, no VRAM carveout.
  - Battery 94 %.
- **~20:38, s2idle with the display on and both SMMUs live** (`suspend-test.sh s2idle 15`, PMIC watchdog kept in suspend):
  - Woken by the RTC (`wakeup_irq` 26). USB alive after 1 s, feeder restarted.
  - The console came back (camera, DPMS On), 0 faults. gltest after resume: DRAWN CORRECTLY, 120 frames/s.
  - Warnings on resume:
    - the known `gcc_usb30_master_clk status stuck at 'on'` (USB);
    - `mdp5_ctl_set_cursor: unsupported configuration`;
    - `panel …: reading ID1 (da) failed: 0`.
  - These last two are display-resume quirks, not SMMU faults.
- **Still open:**
  - The two resume messages above.
  - The `pp done` timeouts while blanked.
  - An in-kernel VDD_GFX vote.
  - GPU devfreq/thermal limits.

## 16 Dec — GPU (#9): VDD_GFX voted by the kernel (regulator-fixed-domain), and RPM requests in noirq (patch 0037)

- **Design:**
  - `cityman-gpu.dtsi` gets `vdd_gfx_corner`, a `regulator-fixed-domain` on rpmpd's `MSM8994_VDDGFX` (PMI8994 S2, corner and enable keys only, never `uv`) with `required-opps = <&rpmpd_opp_nom>` (corner 4, what `rpm_probe` voted by hand).
  - It is mmcc's `VDD_GFX-supply`, the supply mainline's GX GDSC already has: switched on before GX powers up and off after GX powers down.
  - `display-up.sh`/`gpu-up.sh` no longer load `rpm_probe`.
- **21:23:36 `write_efiesp.py efiesp-cityman-gpu21.bin`** (#80, sha256 `13248842…`, `--expect-current b95397d2…`), verified.
  - At boot the regulator is registered (disabled), the RPM's `gfx` domain is on at perf state 0, and GX is off.
  - display-up and gpu-up with no hand vote, sampled every 0.25 s: perf state **4 in all 59 samples with GX on, 0 in all 25 with GX off**.
  - gltest DRAWN CORRECTLY (also from corner 0, after an idle collapse). kmscube 59.78 frames/s on the panel (camera).
  - Boot cycles: 4 of 4 clean (21:27–21:32), then 4 more (21:43–21:49). The one in between failed (below).
- **21:32:51, s2idle on #80, then gltest after resume: the phone hung.**
  - POFF_REASON1 was overwritten by my next command. **Reading the whole PM8994 regmap debugfs file (`grep` over `0-00/registers`) itself reset the phone** (PS_HOLD). Read only the lines needed, with `dd … skip=$((0x808))`.
  - Reproduced 21:37: s2idle was fine and the feeder restarted; **the GPU's first power-up after resume hung the phone: POFF `0x04` (PMIC watchdog)**.
  - The suspend log showed two noirq callbacks taking 5 s each, the RPM request timeout:
    - `regulator-vdd-gfx: genpd_suspend_noirq returned 0 after 5084132 usecs`
    - `qcom-iommu …fdb18000: genpd_resume_noirq returned 0 after 5052187 usecs`
  - After resume came `unbalanced disables for vdd_gfx_corner`.
- **Cause:**
  - genpd switches rpmpd domains in its noirq phases, and in resume_noirq it powers the GX GDSC back on, which enables its supply. Both send RPM requests.
  - smd-rpm waits for the RPM's answer on the SMD edge interrupt, which is disabled from `suspend_device_irqs()` on, so the wait timed out.
  - genpd's resume power-on ignores the error, so GX counted as on while it was off. The next GPU access hung the bus.
  - With the hand vote (#79) nothing sent RPM requests in noirq, which is why that s2idle test passed.
- **Fix, patch 0037:** qcom_smd requests the edge interrupt with `IRQF_NO_SUSPEND`, as mainline's `qcom_glink_rpm`/`qcom_glink_smem` do.
- **21:52:20 `efiesp-cityman-gpu22.bin`** (#81, sha256 `e740f42fa9357bd51d7b6c9310ffbe668663dd4dbf02eff4caa80325740c14bc`, `--expect-current 13248842…`), verified.
  - Boot cycle clean.
  - s2idle: the same two callbacks now take **483 µs and 1020 µs**, with no unbalanced disable.
  - After resume: GX off, regulator disabled, corner 0. Then **gltest DRAWN CORRECTLY at 120 frames/s**, 0 faults.
  - Two more s2idle + gltest rounds: GPU correct, console OK (camera). But those two suspends were aborted, see below.
- **Other findings:**
  - **A second suspend is refused after any resume:** `msm_kms_pm_prepare [msm] returns -22`, "not prepared for power transition". `drm_mode_config_helper_suspend()`'s disable-all commit fails after one resume.
  - The `mdp5_ctl_set_cursor: unsupported configuration` and `panel …: reading ID1 (da) failed: 0` errors (#23) also appear at every boot's display-up (with `msm_dsi_host_cmd_rx: Invalid response cmd`), not only after resume.
  - 21:40, #80: one display-up on a fresh boot reset the phone with POFF `0x02` (PS_HOLD), with no kernel log (listener not armed). It was the boot right after the PMIC watchdog reset, and the 8 display-ups around it passed (#25).

## 16 Dec — Display (#9): every suspend after the first was refused (patch 0038)

- **Symptom (#81):** after one s2idle cycle, every later `echo freeze > /sys/power/state` failed at once: `msm_kms_pm_prepare [msm] returns -22`, "not prepared for power transition" (`suspend-test.sh` reports `rc=1`).
- **Traced** with a debug build of `drm_kms_helper.ko` (prints in `drm_atomic_helper_suspend()`, loaded through display-up, tree restored byte-identical after). The state duplicate worked; **the disable-all commit failed its atomic check with -EINVAL**:
  - `WARNING … mdp5_pipe.c:138 mdp5_pipe_release`, from `mdp5_plane_atomic_check` ← `drm_atomic_helper_disable_all` ← `drm_atomic_helper_suspend`.
- **Cause:**
  - The suspend's disable-all releases each plane's hwpipe (and its SMP blocks) in the mdp5 global state.
  - `drm_atomic_helper_resume()` commits the saved plane states. They still point at those hwpipes, so the plane check kept them without taking them back in the global state.
  - The next disable released a pipe that nobody owned.
- **Fix, patch 0038:** in a duplicated state (`drm_atomic_state.duplicated`), the plane check drops the hwpipes that the plane no longer owns, so it assigns them again. Mixers are not released at disable and need nothing.
- **22:08, kernel #82's modules (msm.ko only changed) on the running #81 kernel, no flash:** display-up, then 4 s2idle cycles in a row.
  - Each one entered (`rc=0`, ~33 lost pings, USB back in 1 s), with no mdp5 WARN.
  - gltest DRAWN CORRECTLY after each.
  - After the 4th: kmscube 59.78 frames/s on the panel (camera), 0 SMMU faults.
- **Still at every suspend:** the known `gcc_usb30_master_clk status stuck at 'on'` WARN (clk-branch.c:87). Harmless so far; now tracked as an issue.

## 16 Dec — GPU (#9): clock scaling, 27–628 MHz, by Windows' clock plan (kernel #83)

- **Clock plan, *ACPI*:**
  - `\_SB.PEP0.GPMD` holds four GPU P-state sets and picks one by SoC revision (`SIDV`) and speed bin (`SSBS`, QFPROM `0xfc4b8000+0x40b0` bits 2:0): v1 → max 398 MHz; the "1.8GHz" bin → 548; v2.1 → 628; v2.0 → 598.
  - Each P-state requests only the RPM's GPU clock (`/clk/oxili`, in kHz) and the MMSS NoC AHB clock (78 MHz at ≥448 MHz, 38 below), no rail. So the RPM sets VDD_GFX from the GPU clock (as downstream angler: GX's parent supply only enabled, no per-level voltage).
- **This unit, *Live*:**
  - Speed bin 0 ("2.0GHz"), from qfprom nvmem `+0xb0` bits 2:0; only the 3 bits were printed.
  - MSM8994 (id 207) **v2.1**, from SMEM socinfo with the new `tools/phone/kmod/socver`, which prints only format/id/version.
  - → set P009: 628, 508, 448, 388, 303, 178, 148 MHz. Plus downstream's 27 MHz idle level (the RPM takes it).
- **Kernel #83:**
  - `CONFIG_PM_DEVFREQ`, simple_ondemand and devfreq thermal (msm had none: it ran the GPU at its top OPP, 150 MHz, whenever on).
  - The OPP table above.
  - `gpu-thermal` gets a passive trip at 80 °C (2 °C hysteresis, polling 50/250 ms) with the GPU as its cooling device.
- **22:21:23 `write_efiesp.py efiesp-cityman-gpu23.bin`** (#83, sha256 `85c473f75675609738d9c2bd0589766a0a3b0e8f72321e07116179cf7db70af9`, `--expect-current e740f42f…`), verified. Boot OK: devfreq `fdb00000.gpu` (8 levels) and the cooling device `devfreq-fdb00000.gpu` (7 states).
- **Stepped (`tools/phone/gpu-steps.sh`, each level pinned, gltest 600 frames, S2 = PMI8994 SID 3 `0x1741`, 80 mV + 5 mV/step):**

  | GPU clock | gltest | VDD_GFX (S2) |
  |---|---|---|
  | 148 MHz | 120.8 fps | 1000 mV (just after a power-up at the top OPP) |
  | 178 MHz | 144.5 fps | 895 mV |
  | 303 MHz | 239.1 fps | 895 mV |
  | 388 MHz | 299.3 fps | 895 mV |
  | 448 MHz | 339.0 fps | 895 mV |
  | 508 MHz | 378.1 fps | **955 mV** |
  | 628 MHz | 449.0 fps | **1000 mV** |

  All DRAWN CORRECTLY. The RPM raises the rail above our nominal floor (895 mV) for the top two clocks by itself. GPU off: 760 mV.
- **Sustained (`tools/phone/gpu-heat.sh`):**
  - 65 s: 461.6 fps at 628 MHz, GPU 45 → 80 °C.
  - 174 s: the throttle held the GPU at 77–79 °C on 508 MHz (dips to 448), 401.9 fps on average, correct. CPU cluster 4 reached 82 °C (its own 80 °C trip).
  - Battery 95 %, charging at 1200 mA beforehand.
- kmscube (vsync-bound) runs at 148 MHz under simple_ondemand.
- s2idle with devfreq: rc=0, then gltest 445 fps, correct, 0 SMMU faults.
- **Left:**
  - Our nominal floor vote keeps the rail at 895 mV even at 148–448 MHz. Windows votes no corner, so a lower floor (SVS) would save power: to test.
  - Windows also raises the MMSS NoC AHB clock at the top levels.
  - msm sets the top OPP at each GPU power-up until devfreq's next sample (≤50 ms).

## 16 Dec — GPU (#9): an SVS floor for VDD_GFX instead of nominal (kernel #84)

- Windows votes no VDD_GFX corner at all, and the RPM raised the rail for the top clocks by itself (#83). So `vdd_gfx_corner` now asks for `rpmpd_opp_svs_soc` instead of `rpmpd_opp_nom`. Any floor at or below what the RPM gives the GPU clock still runs it at least as high as Windows does.
- **22:34:28 `write_efiesp.py efiesp-cityman-gpu24.bin`** (#84, sha256 `6c2b2b7364236045b0eac15a54cdf0300d6e5dc3b057e303b5796c9980bae2a4`, `--expect-current 85c473f7…`), verified.
- **`gpu-steps.sh`:** the RPM's own table shows through.

  | GPU clock | gltest | S2, SVS floor | S2, nominal floor (#83) |
  |---|---|---|---|
  | 148 MHz | 121 fps | 760 mV | 895 mV |
  | 178 MHz | 145 fps | 810 mV | 895 mV |
  | 303 MHz | 240 fps | 810 mV | 895 mV |
  | 388 MHz | 300 fps | 855 mV | 895 mV |
  | 448 MHz | 342 fps | 895 mV | 895 mV |
  | 508 MHz | 380 fps | 955 mV | 955 mV |
  | 628 MHz | 449 fps | 1000 mV | 1000 mV |

  The 148 MHz figure (760 mV) is from the soak. The quick step read 810 mV just after a power-up at the top OPP.
- **Soak at the lowered levels:** 148 MHz × 15000 frames (124 s), 303 × 15000 (62 s), 388 × 15000 (50 s). All correct, 0 GPU or SMMU faults.

## 16 Dec — Display (#23): panel reads go over DSI1; no cursor error on the mixer pair

- **Panel ID read**, traced with a debug build of `panel-microsoft-cityman.ko` (tree restored byte-identical). It read DCS 0x0A (power mode) and 0xDA on each link in LP and HS mode at prepare:
  - **DSI0: no response in either mode** (`msm_dsi_host_cmd_rx: Invalid response cmd`, 0 bytes).
  - **DSI1: both modes work**: power mode `0x9c` (booster on, awake, normal mode, display on, as the firmware left it), ID1 `0xfe`.
  - Patch 0021: the driver now reads over DSI1. At display-up: `panel ID fe 87 dc: Sergej`, the configuration it was already defaulting to, so the init sequence does not change.
- **`mdp5_ctl_set_cursor … unsupported configuration`** at every display enable: `mdp5_crtc_atomic_enable()` clears the LM cursor on CRTCs without a cursor plane, and `mdp5_ctl_set_cursor()` refuses any pipeline with a right mixer (our split display, patch 0022), even to clear. Patch 0039 returns 0 for a disable there; enabling is still refused.
- **22:48, kernel #85's modules on the running #84 kernel (no flash):**
  - display-up clean: no cursor error, no read failure.
  - gltest 445 fps, correct.
  - fb0 blank/unblank OK.
  - s2idle rc=0, console back (camera).
  - Still there: `pp done time out, lm=2` around blanking (#24), and the USB clock WARN at suspend (#26).

## 16 Dec — Display (#24): no more 'pp done time out' (patch 0040)

- **Cause:** DPMS off keeps the CRTC enabled but inactive. Its CTL stays allocated, so `mdp5_crtc_atomic_flush()` still flushes it and re-arms the pp_done completion. Then `mdp5_wait_flush()` waited 50 ms for a pp_done that cannot come: nothing scans out, and `atomic_disable()` had unregistered the interrupt.
- **Fix, patch 0040:** `mdp5_crtc_wait_for_commit_done()` returns at once while the CRTC is disabled.
- **22:53, kernel #86's modules on the running #84 kernel:** 0 timeouts at display-up (the one at the display take-over is gone too), at blank, at unblank, over 3 more blank cycles, through kmscube and through s2idle. kmscube still paces at 59.77 frames/s. Console back after resume (camera).

## 16 Dec 2026 — Android kernel config (#8, #22, #29): built on the PC, nothing written to the phone

- #22 decided: LineageOS 24.0 on `device/mainline/qcom-common` (`docs/lineageos-version.md`).
- `tools/linux/android.config` = AOSP `kernel/configs` `c/android-6.12/android-base.config` (Android 17) + LineageOS's mainline fragments. It is merged after `cityman_day1.config` only with `ANDROID=1 bash tools/linux/docker-build.sh`.
- 23:15 build #87 and 23:18 build #88 (`ANDROID=1`, with the dependency fixes): LineageOS's `validate_kernel_config.py` finds no mismatch; the only missing option is `NETFILTER_XTABLES_LEGACY`, absent in 6.12.
  - `vmlinuz.efi` 6,644,224 B, Image 16.7 MB.
  - EFIESP has 995,840 B free next to the 4,952,576 B kernel, so it does not fit. Filed #29: Android's kernel and ramdisk go on an XBOOTLDR partition (systemd-boot 257 on EFIESP supports it).
  - Kept in `out/android-88/`.
- 23:24 build #89 without `ANDROID`: its `.config` is identical to #86's and `vmlinuz.efi` is again 4,952,576 B, so `out/day1-efi/modules` match the live #84 kernel again. EFIESP unchanged (gpu24).

## 16 Dec 2026 (late): CPU clocks to the full downstream plan, A57 up to 1958.4 MHz (#19)

- **The plan (downstream angler `msm8994-v2.dtsi`, `clock-cpu-8994.c`, `msm8994-regulator.dtsi`):**
  - A57 speed bin = QFPROM `0xfc4b80b0` bits 2:0 = 0 (*Live*, the register read for the GPU plan), so `qcom,a57-speedbin0-v0`: 384 MHz to 1958.4 MHz. A53: `speedbin0-v0`, 384 MHz to 1555.2 MHz.
  - Cluster PLL0: 19.2 MHz × L for 1209.6–1996.8 MHz; lower rates come from its /2 and /4 post-divider.
  - Downstream wants the cluster clock's vdd-dig (`pm8994_s2_corner_ao` = VDD_MX) at nominal above a 1593.6 MHz VCO.
  - Every A57 rate from 1248 MHz is CPR fuse corner 4, like 1536 MHz before, so the new top rates change neither mem-acc nor the CPR's MX map.
- **~23:29, a reset (POFF_REASON1 `0x02`, PS_HOLD):** one command read the start of the PM8994 SID 1 regmap debugfs file and single registers by `dd` (S2/S8/S11 VSET). The same command's `devmem` reads of the PLL TEST_CTL registers each passed alone afterwards (TEST_CTL_LO `0x80000000`, HI `0x00000001` on both clusters). So a SID 1 regmap read did it; logged on #27. Live PLL0 state: MODE `0x80000007`, L 80, CONFIG_CTL `0x004d6968` (downstream writes `0x000D6968`), so the relock keeps UEFI's config.
- **23:33–23:36, `tools/phone/kmod/pll_relock`** (new test module; both policies pinned at 384 MHz, so both clusters ran PLL0/4):
  - Sequence: park the LF mux on XO; MODE output/bypass/reset off; write L; bypass off; 10 µs; reset released; 50 µs; poll lock twice; output on; LF mux back.
  - 9 relocks between L 63 and 83 on both clusters, all locked in 63–105 µs. `mhz` measured VCO/4 each time (L 63 → 300 MHz, 70 → 334, 83 → 396, 80 → 382). Both left at L 80.
  - Busybox `insmod` retries `init_module` when `finit_module` fails, so a test module that returns `-EAGAIN` runs twice.
- **Patch 0010 rewritten** (`clk-cpu-8994`):
  - It relocks PLL0 for any L 63–104 and keeps the current L when VCO, /2 or /4 already gives the rate.
  - It votes its power domain (VDD_MX_AO, `required-opps` = nominal) only while a PLL runs above L 83.
  - A failed lock goes back to the old L, or leaves the cluster on XO.
- **`cityman-cpufreq.dtsi`:** OPPs at the downstream corner ceilings, open loop:
  - A53 384/672/768 (1.000 V), 864/960 (1.115 V), 1248/1344/1478.4/1555.2 (1.180 V);
  - A57 384/633.6 (0.900 V), 768/864/960 (1.000 V), 1248–1632 (1.160 V), 1728/1824/1958.4 (1.225 V);
  - 384 MHz is `opp-suspend`.
- **Kernel #90** (both drivers as modules): vmlinuz `486914449cf461a9…`, dtb `a9b31488a788e3f5…`. **`efiesp-cityman-cpu1.bin`** `f3c5526c24508aa439ed03b87fb0f9e7199bca3860d8d146662bc2ac2dbb31c8` (from gpu24: 156 files, only `vmlinuz.efi` and `cityman.dtb` differ, `SbcpFlightPolicy.p7b` present). Written from Linux 23:39:08–23:39:15 with `--expect-current 6c2b2b73…`, verified; battery 96 %. Up 23:40:23.
- **23:40:45** `insmod clk-cpu-8994.ko cpufreq-dt.ko`: both clusters probe (PLL0 1536 MHz), and the policies list all 9 and 13 rates.
- **23:40:56 / 23:41:24, every rate** (`cpufreq-test.sh`: rail read back, `mhz` measured):
  - All set with the right rail.
  - The A53 measures within 0.3 % at every rate (1551 at 1555.2).
  - The A57 measures within 0.5 % up to 1632 MHz, but below the PLL at the top: 1698 at 1728, 1759 at 1824, 1871 at 1958.4. Six repeats at 1958.4 gave 1957, 1957, 1883, 1925, 1919, 1921 (1632: steady 1630). The PLL runs at 1958.4 and something takes cycles away intermittently: possibly the LMh hardware (TrustZone's limits management, `qcom,lmh` at `0xF9117000` in downstream v2); not checked. Filed #30.
  - `pm_genpd_summary`: `mx_ao` level 4 at 1958.4 MHz, 0 back at 384.
- **23:42:01 DVFS torture**, 8 cores, every hop a relock: stopped by its 80 °C guard after 6 hops (87 °C); 8 hashes OK. `tools/phone/dvfs-torture.sh` now takes per-cluster hop lists and `CPUS`.
- **23:43:00 DVFS torture, CPUs 1 and 5, 120 s:** 162 hops, 75 hashes all correct, no lock failure; the guard stopped it at 86 °C.
- **23:45:22 schedutil + throttling, 8 cores, 60 s:**
  - **340 hashes** (281 with the 3-step plan on 15 Dec), all correct.
  - Settled at 79–81 °C with the A53 at 768–864 MHz and the A57 at 384–633.6 MHz.
  - From a cold start it peaked at **93 °C**: step_wise takes one state per 50 ms poll down from the new top.
- **23:47:11 s2idle** OK. genpd drops the VDD_MX vote in `suspend_noirq`, so 384 MHz became the suspend OPP. A second passive trip at 90 °C now puts each cluster at once to ≤ 960 MHz (cooling state ≥ 4 on the A53, ≥ 8 on the A57).
- **Kernel #91** (both drivers built in again): vmlinuz `086dfa839a9598f9…`, dtb `ed9042bd9609bb33…`. **`efiesp-cityman-cpu2.bin`** `3defe2e7dac4cec94378ff4d5b1d51f0c0e52d8738071bb3ee112c16178d8cdb` (from cpu1: 156 files, only the two differ, policy present). Written 23:49:42–23:49:44 with `--expect-current f3c5526c…`, verified; battery 95 %. Up 23:50:48. Both drivers probe at 0.76 s; schedutil; `mx_ao` 0 at idle.
- **23:51:06** every rate again, all set; A57 top measured 1672/1748/1821 (warmer phone, charging at 1200 mA).
- **23:51:54 schedutil + throttling, 8 cores, 60 s, from 57 °C:** **328 hashes OK**; one 1 s sample at **92 °C**, otherwise 77–85 °C, then 80 °C sustained.
- **23:53–23:56, three s2idle cycles** OK:
  - With `scaling_min_freq` pinned at 1958.4 MHz, cpufreq cannot take the suspend OPP (`__cpufreq_driver_target` clamps it to min). The PLL stayed at 1958.4 through suspend without the MX vote, without a problem.
  - Under the performance governor the A57 went to 384 MHz around suspend: its `time_in_state` grew by 60 ms (s2idle stops the clocks the stats count with).
- **17 Dec 00:00:26, kernel #91 up again** (reboot for a display-up fix). On every earlier run msm logged `failed to load a420_pm4.fw` (error -2) at display-up: it asks for the GPU microcode when it binds the GPU, and only gpu-up pushed it, 15 s later. `tools/display-up.sh` now pushes it and sets the firmware path to `/tmp/t/fw` first. Result: `loaded qcom/a420_pm4.fw` at bind, no error; gltest 408.9 fps.

## 17 Dec 2026, 00:05–00:08: the eMMC layout for Android, read only (#8, #29)

- `tools/linux/make-alpine-tools-rootfs.sh` (new): an Alpine arm64 chroot with ntfs-3g-progs, gptfdisk/sgdisk, e2fsprogs, f2fs-tools and util-linux, 9.8 MB, in `vendor/alpine-tools/`. Unpacked to `/tmp/alt` on the phone; `tools/phone/alt.sh` runs a command in it.
- Partition list from sysfs: 40 GPT entries on 61,071,360 sectors; `Data` (p38) runs from 2992 MiB to the last usable sector, 26.2 GiB; no other free space (51 MiB in alignment gaps). The GPT holds up to 128 entries (`sgdisk -p`, GUID lines not printed).
- `Data`'s first sector: OEM ID `NTFS` (plain NTFS, no BitLocker). 00:06:07 `ntfsresize --info --no-action` (opens the volume read-only): consistency check passed, 16 KiB clusters, **3,429 MB in use (12.2 %)**, so it could shrink to 3.43 GB.
- Proposal written: `docs/android-partitions.md`. Shrink `Data` to 8 GiB; then `xbootldr` 256 MiB, `misc`, `metadata` 64 MiB, `super` 6 GiB and `userdata` ≈ 11.9 GiB behind it. Nothing written; it waits for the owner's OK.

## 17 Dec 2026, 00:12–00:24: `Data` shrunk to 8 GiB for Android (#8, owner's OK at ~00:12)

The owner OK'd shrinking W10M's `Data` and writing the GPT; size as proposed in `docs/android-partitions.md`, 8 GiB. Battery 95 %, charging at 1200 mA (`battery.sh`). Kernel #91, `Data` = `/dev/mmcblk1p38`, nothing on `mmcblk1` mounted.

- **PC side first:** the 830's LineageOS 21 tree (`/home/builder/lineage-21`, 195 GB) and its ccache (5.2 GB) deleted from the WSL distro `relumia-build` (owner, 17 Dec: the 830's Android material can go). The distro and `D:\relumia-build` stay: the 830's W10M scripts use them. LineageOS 24.0 sync started there in `/home/builder/cityman-24.0` (`tools/lineage/sync.sh`, shallow).
- **00:13–00:15 copy of `Data`:** `tools/dump_block.py --ntfsclone /dev/mmcblk1p38` (new mode: `ntfsclone --save-image` in the Alpine chroot, streamed over `nc`, only clusters in use; it set p38 read-only first). 3,428,766,445 bytes in 95 s (36.1 MB/s), **phone SHA-256 = PC SHA-256 = `5a71b9e0…`**, `sha256sum -c` from disk OK. Kept in `backups/950xl-2026-12-17-data/data-p38.ntfsclone` with the GPT as it was (`sgdisk --backup`, `gpt-before.tar`, 17,920 bytes, `5dccb687…`).
- **Restore test on the PC** (Docker, Alpine, tmpfs): `ntfsclone --restore-image` into a 26.2 GiB sparse file, then `ntfsresize --info` (3,429 MB in use) and `ntfsfix --no-action`: `$MFT`/`$MFTMirr` OK, alternate boot sector OK.
- 00:16 `blockdev --setrw` p38; `ntfsresize --no-action --size 8588886016` (8 GiB − 1 MiB): **0 relocations**, test run OK.
- **00:18:02–00:18:07 `ntfsresize --force --size 8588886016 /dev/mmcblk1p38`**: rc 0. New volume 8,588,870,144 bytes; chkdsk scheduled (the volume's check flag, as ntfsresize always sets; W10M has no `autochk`, only `untfs.dll`).
- 00:18:20 pretend run (`out/gpt-shrink.sh`, `sgdisk --pretend`); `-A 38:=:8000000000000000` is refused by sgdisk 1.0.10 ("Could not convert hex attribute mask", nothing saved), so the attribute goes in as `-A 38:set:63`.
- **00:18:47 GPT written:** `sgdisk -d 38 -n 38:6127616:22904831 -t 38:EBD0A0A2-B9E5-4433-87C0-68B6B72699C7 -c 38:Data -u 38:<its unique GUID> -A 38:set:63 /dev/mmcblk1`. `Data` = sectors 6,127,616–22,904,831 (8.0 GiB). All 40 entries diffed against the saved table: only `Data`'s last sector and size changed (type, unique GUID, attributes `0x8000000000000000`, name the same). `sgdisk -v`: no problems; the 512-sector-end cautions for partitions 5–31 are Microsoft's layout, as before. **18.2 GiB free** behind `Data`. The kernel picked the new size up (16,777,216 sectors).
- **Backup boot sector:** `ntfsfix --no-action` then said the alternate boot sector was BAD. ntfsresize writes it at the last sector of the `--size` given (sector 16,775,167, checked = primary), assuming the partition gets exactly that size. ntfsfix and the original W10M volume (30 sectors of slack) keep it at the partition's last sector. 00:21 `dd if=p38 of=p38 bs=512 count=1 seek=16777215 conv=notrunc,fsync`: the primary copied there (the write ntfsfix itself would make). Then `ntfsfix --no-action`: alternate boot sector OK, `$MFT`/`$MFTMirr` OK.
- `ntfsresize --info`: volume 8,589 MB, **3,429 MB in use (39.9 %), 5.1 GB free for W10M**. `ntfsls` (read only) lists the root as before: `FirstBoot.Complete`, `USERS`, `SharedData`, `SystemData`, `Windows`, …
- **Next, before any Android partition:** boot W10M from the menu (owner picks Windows Loader) and check it starts, keeps its data and charges.

## 17 Dec 2026, 01:05: CPU hotplug through PSCI, for kexec (#8)

Kernel #91, uptime ~65 min, battery 96 %, both watchdog feeders running. arm64 kexec takes every secondary CPU down with PSCI `CPU_OFF` first, which on this phone goes through the EL2 hypervisor, so it was checked on its own.
- 01:05:03 `echo 0 > /sys/devices/system/cpu/cpu7/online`: rc 0, online `0-6`, `psci: CPU7 killed (polled 0 ms)`. Three `IRQnn: set affinity failed(-22)` lines (per-CPU interrupts; harmless).
- 01:05:08 CPU 7 back: `CPU7: Booted secondary processor 0x0000000103`. Then CPUs 1–7 all offline (online `0`) and all back (`0-7`).
- Afterwards both cpufreq policies on schedutil with their full ranges (A53 1555.2 MHz max, A57 1958.4), the thermal zones at 37–48 °C. **Hotplug works on every core**, so kexec's CPU shutdown should too.

## 17 Dec 2026, 04:25: EFIESP with Linux shell kernel #92 (kexec) (#8)

Kernel #92 (`6.12.121-cityman-day1`): `CONFIG_KEXEC=y`; the Type-C lane switch's POL starts high in the DT; the initramfs USB ladder tries POL high first. `vmlinuz.efi` sha `e076259e…`, `cityman.dtb` `caf517d8…` (byte-identical to the Android build's DTB). The plain `Image` (`a883a7df…`) went to `out/day1-efi/Image` for a Linux→Linux kexec test.
- 04:2x `repack-efiesp.sh efiesp-cityman-cpu2.bin efiesp-cityman-kexec.bin --kernel`. Both files read back; the 154 other entries are byte-identical to the base; `SbcpFlightPolicy.p7b` is present. Out sha `b1a27e16cd08da95…`.
- Phone before: #91, uptime 4.4 h, battery 96 % (Full), nothing on mmcblk1 mounted.
- 04:25:57 `write_efiesp.py dumps/wpinternals/efiesp-cityman-kexec.bin --expect-current 3defe2e7…`: live sha matched, written to `mmcblk1p40`, read back `b1a27e16…`. **OK.**

## 17 Dec 2026, 04:26–04:29: kernel #92 boots, and kexec works (Linux → Linux) (#8)

- 04:26:13 reboot (governor stopped first, limit back to 500 mA, PMIC feeder killed so the watchdog stays armed, `reboot -f`). **04:27:03 the shell answers at uptime 9 s**: #92 (`Thu Dec 17 02:23:48 UTC`), `/sys/kernel/kexec_loaded` present, USB `super-speed` on the first try (POL high first). session-up: PMIC watchdog, battery 96 %, governor 1200 mA.
- Alpine tools chroot pushed and unpacked (kexec-tools 2.0.30). `out/day1-efi/Image` (#92, `a883a7df…`) to `/tmp/alt/k`. `kexec -l /k/Image --command-line="$(cat /proc/cmdline)"`: rc 0, `kexec_loaded` 1 (one warning, "Can't get the symbol of _text", is only for crash dumps).
- 04:27:53 `out/kexec-linux-go.sh`, the same handover as `kexec-android.sh go`: governor stopped (500 mA), `chg_icl` removed, PMIC feeder restarted at 127 s, sync, `kexec -e`. Telnet dropped.
- **04:28:26 the shell is back at uptime 17 s**: the new kernel started ~16 s after the go, against ~50 s for a reset through UEFI and the 10 s boot menu. Its log:
  - `efi: EFI v2.7 by LumiaWoA authors` (found through the DT's EFI properties);
  - PSCI v1.0, `smp: Brought up 1 node, 8 CPUs`, `Memory: 2775480K/3133952K available`, the same command line;
  - the USB PHY and dwc3 come up again.
  - session-up again within the 127 s.
- **kexec works on this phone**: CPU shutdown through PSCI, the EFI tables through the running DT, USB re-initialised, and the PMIC watchdog handed over.

## 17 Dec 2026, 04:3x: Android's kernel by kexec, before any Android partition exists (#8)

A test of the jump into Android's kernel (#94, `Image` `28628b65…`) with its ramdisk (`64944289…`) and the build's command line plus `oops=panic`. No Android partition exists yet. First-stage init cannot find `super` (no W10M partition is named `super`, `metadata`, `misc` or `userdata`, so nothing is mounted or formatted), and it reboots (`init_fatal_reboot_target`). Otherwise the PMIC watchdog (127 s, no feeder: no vendor modules) bites. Either way the phone comes back to the Linux shell. Only the screen shows the attempt, so the desk camera watches it (`out/cam-seq.py`).
- Loaded from #92 (the kexec'd session): `kexec -l /android/Image --initrd=/android/ramdisk.img --command-line="… oops=panic"` rc 0, `kexec_loaded` 1; msm and ath10k not loaded.
- **Result:** the screen kept #92's console unchanged (camera frames 04:30:16–04:30:55 are identical), went black at 04:30:58, then UEFI started and Linux came back (shell 04:31:52, uptime 22). The reset reason was POFF `0x02` (PS_HOLD). So Android's kernel ran ~25 s, drew nothing and never fed the APSS watchdog. That watchdog (#92's feeder, 30 s) bit through TrustZone (PS_HOLD). Most likely #94 hung or died before its device probes. **Kernel #94 had never run on the phone.**
- Next: #94 with the shell's busybox initramfs (`out/day1-efi/initramfs.cpio.gz`) and the shell's command line (`earlycon=efifb …`), the APSS watchdog stopped first (magic close), and only the PMIC watchdog (127 s) armed. If the USB shell comes up, the kernel is good and the problem is in Android's userspace; if not, earlycon shows on the screen where it stops.
- 04:36:58 `APSS=off` go (APSS watchdog stopped by magic close, PMIC 127 s). **04:37:25 the shell answered at uptime 9 s on Android's kernel** (`6.12.121-cityman-day1 #3`, Wed Dec 16 23:14:48, the ANDROID=1 build) with the busybox initramfs. **Kernel #94 works on the phone**, so the first attempt failed in Android's userspace or its command line.
  - Its log has no framebuffer: `Console: colour dummy device 80x25`, no `efi-framebuffer` device, `/proc/fb` empty. The earlycon line is printed even when its setup fails, so it says nothing.
  - **Cause:** `init_screen_info()` (`drivers/firmware/efi/efi-init.c`) copies the EFI stub's screen_info config table and then `memset`s it to zero, so any kexec'd kernel finds an empty table.
  - At 04:39 the PMIC watchdog bit (POFF `0x04`): the kexec'd #94 has `pm8916_wdt` as a module the busybox init could not load, so nothing fed it after 127 s. Linux #92 was back at 04:39:41. The watchdog did its job.

## 17 Dec 2026, 04:41–04:43: kernel #93 (patch 0041: the screen_info table survives kexec) (#8)

- Patch `0041-efi-keep-the-screen_info-table-for-a-kexec-kernel.patch` drops the `memset`. The kexec path never runs after msm has touched the display, so the firmware's framebuffer still matches the table.
- `vmlinuz.efi` `c81d3140…`; `repack-efiesp.sh efiesp-cityman-kexec.bin efiesp-cityman-kexec2.bin --kernel`: 154 other entries identical, `SbcpFlightPolicy.p7b` present, out `f23d6adf…`. 04:41:14 `write_efiesp.py --expect-current b1a27e16…`: read back `f23d6adf…`. **OK.**
- 04:41:23 reboot → #93 up at 04:42:06 (uptime 10). The normal boot has `efifb: framebuffer at 0x400000, using 8100k` (1080×1920×32 from the firmware's GOP). session-up OK, battery 96 %.
- 04:42:37 kexec #93 → #93 (`Image` `cf6b7aad…`). **04:43:10 back at uptime 9, and the kexec'd kernel has `efifb: mode is 1080x1920x32` and `Console: switching to colour frame buffer device 67x60`.** The table survives; Android's kernel will have a console on the screen too.

## 17 Dec 2026, 04:44–04:51: Android kernel #95 by kexec; the dead man's switch tested (#8)

Kernel #95 (ANDROID=1, `6.12.121-cityman-day1 #4`, `Image` `73546369…`): `pm8916_wdt` built in, the ARMv8 crypto options, patch 0041.
- Loaded from #93 with the shell's initramfs and its command line plus `watchdog.open_timeout=120`; the APSS watchdog left running (30 s), as it will be for Android.
- 04:48:03 go → **shell at 04:48:49, uptime 18**. `efifb: mode is 1080x1920x32` (`/proc/fb`: `0 EFI VGA`), so the screen has the kernel console after a kexec now. `watchdog0` is `f9017000.watchdog` (APSS, opened by the initramfs's feeder), `watchdog1` is the PM8994 PON watchdog (built-in `pm8916-wdt`, found running, fed by the kernel; "IRQ index 0 not found" is only the optional bark interrupt).
- **Dead man's switch:** nobody opened `watchdog1`, so the kernel stopped feeding it 120 s after it registered. The shell went silent at 04:50:47 (last uptime 119), POFF `0x04` (the PMIC watchdog), and **#93 was back at 04:51:21 (uptime 18)** with no help. Android's `watchdogd` opens `/dev/watchdog` (the APSS one), so with `kexec-android.sh`'s default `watchdog.open_timeout=300`, the PMIC watchdog resets the phone into the Linux shell five minutes into any Android boot.
- session-up after: battery 96 %.

## 17 Dec 2026, 04:56–04:58: the USB3 PHY armed from the command line hangs the phone (#32, #8)

- Loaded from #93: #95 with the shell's initramfs and its command line plus `phy_qcom_qmp_usb_msm8994.armed=1 watchdog.open_timeout=180`. That is Android's way of arming the PHY: BoardConfig.mk had it on the command line.
- 04:56:36 go. No #95 shell ever answered. At 04:57:56 the shell was **#93 at uptime 8**, a reset and a UEFI boot, POFF `0x02` (PS_HOLD). A panic would have left `0x04` (the built-in PMIC watchdog's bite on panic), so most likely a hang that the APSS watchdog (30 s) bit through TrustZone.
- The same set-up without the parameter worked at 04:37 and 04:48: the initramfs arms the PHY at ~3.9 s. With the parameter, the PHY starts in dwc3's first probe at ~0.93 s. Where it stops is unknown (no SD card for the initramfs log, and the camera cannot read the console at 1280×960). Filed as **#32**.
- **For Android:** the parameter is off the command line. `init.cityman.rc` arms the PHY in `early-init` and re-probes dwc3, like the initramfs.
- session-up after: battery 96 %.

## 17 Dec 2026, 05:16–05:20: the USB3 PHY armed from userspace at ~1.3 s works (#32)

- An overlay cpio on the shell's initramfs (`out/early-arm/`, not committed): a wrapper `/init` waits for the PHY's first "init held until armed", writes `armed` and `drivers_probe f9200000.usb`, logs the times to kmsg, and execs the original init. Kernel #95, kexec from #93, `watchdog.open_timeout=180`.
- 05:16:02 go → **shell at 05:16:51 on #95, `super-speed`.** The log: held at 1.724 s (printk clock); `Run /init` at 1.726; the wrapper saw "held" at uptime 1.28, armed at 1.29; "init: regulators" at 1.798, then `up: rev=10000001 tcsr=00000001->00000001` at 1.871. The TCSR still holds 1 from the previous kernel; a normal boot reads 0 and writes 1.
- So arming ~70 ms after the first hold, at the start of userspace, works. The hang in #32 comes from starting the PHY inside the initcall-phase probe (0.93 s, before `/init`), not from the time since boot. Android's early-init arming comes later than this, so it is safe on this evidence.
- 05:19:49 the open timeout bit at uptime 179 (POFF `0x04`); #93 was back at 05:20:23. session-up done.

## 17 Dec 2026, 05:2x–05:37: Android kernel #96 (swap) and the Android base config (#8)

- Kernel #95's config against Android's own `kernel/configs/b/android-6.12/android-base.config` from the Lineage tree: all present except Android-common-kernel-only features (ashmem, `DM_DEFAULT_KEY`, xt quota2, `UID_SYS_STATS`, `CPU_FREQ_TIMES`), the Clang/LLD toolchain symbols, and four Android wants off (`DEVMEM`, `FHANDLE`, `FW_CACHE`, `SYSVIPC`). None stops a boot.
- Outside the base: `CONFIG_SWAP` was off (the build starts from allnoconfig), so the fstab's zram swap could not work on this 3 GB phone. Kernel #96 (`6.12.121-cityman-day1 #5`, `Image` `121d4bb9…`, `vmlinuz.efi` `6341088f…`) adds `SWAP`, `TMPFS_XATTR` and `TMPFS_POSIX_ACL`.
- 05:32:57 kexec #96 from #93 with the shell's initramfs: shell at uptime 18, efifb, `super-speed`. `zram0` 512 MB + `mkswap` + `swapon`: `/proc/swaps` lists it, `free` shows 512 MB swap.
- My slip: session-up ran at 05:35 while #96 was still up (uptime 152). It stopped at its first `insmod` (#93's `pm8916_wdt.ko`: "invalid module format"); no feeder, governor or module was started. The open timeout bit at uptime 178 (05:36:39), #93 was back at 05:37:13, and session-up then ran normally (96 %, charging).
- Lineage rebuilt with #96 (build 9, 1:25, D: 16 GB free). `super.img` raw `61cbc3cd…`, vendor modules from the same kernel build (`modversions`).

## 17 Dec 2026, later in the morning: W10M boots after the `Data` shrink (#8), by the owner

- The owner rebooted the phone and picked **Windows Loader** in the boot menu. W10M started and looked normal, and charged to **100 %**. This is the check planned on 17 Dec at 00:24, after the `Data` shrink and before any Android partition. The way to the Android partitions is open.
- The phone stays in W10M until the next Linux session; the boot menu's default is still Linux.

## 17 Dec 2026, 10:38–10:40: W10M → Linux from the PC, without touching the phone

- `vendor/wpinternals-3.0-build/WPinternals.exe -ContinueBoot`, elevated (the owner approved the UAC prompt), from a W10M session that had stayed up since the morning. 10:38:04 "Rebooting phone to Bootloader mode"; at 10:38:34 BootMgr (`PID_0A02`) answered; "Continue boot" then went to the boot menu's default.
- **10:39:02 the Linux shell answered** at 172.16.43.1: `#93`, uptime 13, POFF `0x02`. Nothing was written.
- So WPinternals' `-ContinueBoot` reboots W10M into Linux from the PC; nobody has to pick from the menu.
- session-up: battery 96 %, CDP, input limit 1200 mA.

## 17 Dec 2026, 10:4x: the Android partitions (#8, #29), owner-approved

- Fresh boot on #93 (above), session-up only. `push.py` alt.sh, android-parts.sh, kexec-android.sh, android-log.sh and the Alpine tools tarball to `/tmp/t`, unpacked into `/tmp/alt`. The scripts' hashes on the phone match the repo's.
- GPT saved first: `sgdisk --backup` (17,920 B, sha `3d2f0717…`), pulled to `backups/gpt/` (gitignored) with the same hash.
- `sh /tmp/t/android-parts.sh` (pretend): entries 1–40 unchanged; new 41 xbootldr 256 MiB (22,904,832–23,429,119), 42 misc 1 MiB, 43 metadata 64 MiB, 44 super 6 GiB (23,562,240–36,145,151), 45 userdata 11.9 GiB (to 61,071,326).
- `MODE=write sh /tmp/t/android-parts.sh`: sgdisk `-v` "No problems found"; the kernel re-read the table, and p41–p45 show the right PARTNAMEs and sizes. xbootldr is FAT32 (`XBOOTLDR`), misc zeroed, metadata ext4, userdata's first 16 MiB zeroed. Nothing below sector 22,904,832 was written.
- 10:40:22–10:50:11 `write_block.py super '\\wsl.localhost\relumia-build\home\builder\android-boot\super.img'`: 6,442,450,944 B in 252 s (25.8 MB/s), then the read-back. **sha256 on the PC, in the stream and read back: `61cbc3cd…` (build 9, kernel #96).**
- 10:5x `push.py` `Image` (`121d4bb9…`), `ramdisk.img` (`64944289…`, 1,840,735 B) and `cmdline.txt` to `/tmp/alt/android`. `sh /tmp/t/kexec-android.sh load`: the hashes match and the image is loaded; the command line ends with `oops=panic watchdog.open_timeout=300`. Battery 97 %.

## 17 Dec 2026, 10:51–10:53: first Android boot by kexec: a clean reset ~27 s in (#8)

- 10:51:25 `sh /tmp/t/kexec-android.sh go`, with the desk camera and a USB/adb watcher running. The shell dropped at 10:51:38 (the jump). No USB device appeared; BootMgr (`PID_0A02`) showed at 10:52:07, and **#93's shell was back at 10:52:39**: POFF `0x02`, a clean reboot or TrustZone, not a panic (`0x04`).
- `android-log.sh`: no `kmsg.txt` on `metadata`, so Android never reached `early-init`. The reset came in or before first-stage init, at the same ~25 s as the 04:3x kexec when no Android partition existed, so most likely first-stage init failing and rebooting (`androidboot.init_fatal_reboot_target`). The camera frames weren't saved (wrong prefix); the brightness shows the screen dimming at the reset.
- Kernel #96 has erofs, dm, the eMMC driver and devtmpfs built in; the fstab has no AVB flags.

## 17 Dec 2026, 11:0x: the same kexec with a log wrapper in front of Android's /init (#8)

- A RAM-only debug ramdisk (`out/mk-dbg-ramdisk.sh`, not committed): Android's `ramdisk.img` plus an LZ4-legacy overlay holding `/cityman/busybox` (the shell initramfs's static busybox) and `/cityman/init`, started with `rdinit=/cityman/init`. The wrapper runs a background loop that, every 0.2 s for 90 s, writes `dmesg` into xbootldr at 128 MiB (free clusters of the empty FAT32), then `exec /init`. `ramdisk.img` `0d5031be…`. The 4 MiB log area was zeroed first.
- 10:58:15 go with that ramdisk. Reset ~23 s later, POFF `0x04`. The log in xbootldr held one copy, at 1.21 s: Android's first-stage init reported `mknod("/dev/null", …) failed Invalid argument` and aborted. A later run without this wrapper's mounts passed that step, so it was an artifact of the wrapper (its devtmpfs/proc/sysfs mounts). The `0x04` was most likely my logger writing to the eMMC while init's reboot shut it down.
- 11:03–11:08: #96 kexec'd with the Linux shell's initramfs. Android's `/dev` steps by hand on a fresh tmpfs (umask 0, devpts, proc `hidepid=2`, selinuxfs) all worked. The dead man's switch brought #93 back at 11:09:21 (POFF `0x04`, as designed).

## 17 Dec 2026, 11:10–11:18: a static C wrapper finds why Android stops: apexd cannot mount an APEX (#8)

- `out/dbg-ramdisk/cityman-init2.c` (static arm64, built in a throwaway container with `libc6-dev-arm64-cross`): PID 1 runs Android's `/init` as a child without `CAP_SYS_BOOT`, so a fatal error exits instead of rebooting, and copies `klogctl(READ_ALL)` into xbootldr at 128 MiB every 0.1 s.
  - 11:10:47: first stage worked: `metadata` mounted, the logical partitions `system`, `system_ext`, `product` and `vendor` mapped (`dm-0`…`dm-3`), `/system` (erofs) mounted, then "Switching root to '/system'" failed on the wrapper's own sysfs mount.
  - 11:13:50 (sysfs unmounted first): second stage up, SELinux policy loaded. Then "libprocessgroup: Cgroup setup can be done only by init process", another wrapper artifact, so `ueventd` and `apexd-bootstrap` could not start.
- `cityman-init3.c`: Android's `/init` stays PID 1 (`exec`), and a forked logger (SIGTERM ignored) copies the log every 0.25 s. 11:17:00 go:
  - cgroups set up; `ueventd` started (coldboot 0.54 s); `apexd-bootstrap` found the 52 pre-installed APEXes.
  - **Every APEX mount failed**: `/dev/block/loopN: Can't open blockdev`, then "Mounting failed … Device or resource busy". apexd exited 1, and init asked for `reboot,bootloader,bootstrap-apexd-failed`. That is the clean reset (`0x02`) of the 10:51 run.
- Cause: `# CONFIG_BLK_DEV_WRITE_MOUNTED is not set`. When it is off, a block device that is open for writing cannot be mounted, and apexd keeps its loop devices open read-write. It defaults to `y`, but the kernel config starts from allnoconfig.
  - Compared with `alldefconfig`, 99 default-`y` options are off. Kept for Android in `android.config`: `BLK_DEV_WRITE_MOUNTED`, `ARM64_TAGGED_ADDR_ABI` (bionic's heap pointer tagging), `COMPACTION`, `PID_NS`, `MQ_IOSCHED_DEADLINE`, `DNOTIFY`, `SYMBOLIC_ERRNAME`.
  - Added to `cityman_day1.config`: the Cortex-A53 errata workarounds 819472, 824069, 826319 and 827319.
  - The rest is errata for other CPUs, ARMv8.1+ features, HID/mouse drivers, and the tick/preemption choices made on purpose.
- The new desk camera (C920, 1080p, owner, ~11:09) frames only the 950 XL, at an angle. `out/cam-crop.py` straightens the screen: line structure and some words are readable.

## 17 Dec 2026, 11:2x–11:37: kernel #97 gets Android to post-fs-data; /data is never mounted (#8)

- Android kernel #97 (`Image` `ac297a1d…`): `BLK_DEV_WRITE_MOUNTED` and the other default-on options above.
- 11:34 the logwrap ramdisk (`c6400e24…`, built from the committed `tools/lineage/logwrap`) with #97 and the current `super`, loaded from #93 (battery 96 %). 11:35:01 go. The boot manager showed at 11:35:54; #93 was back by ~11:37 (POFF `0x02`). Session-up, then the log from xbootldr: `out/android-logs/boot97.txt`, 84 snapshots, to uptime 24.3 s.
- The new desk camera read the console directly (frame at 11:35:42, uptime ~22.6 s), and the log agrees with it:
  - `apexd-bootstrap: Activated 9 packages`: the #97 fix works.
  - Every vendor module fails with "Exec format error": they were built for #96. Expected; the next Lineage build carries the new kernel's modules.
  - `post-fs-data`: every `mkdir /data/...` fails with "Read-only file system". vold cannot prepare `/data/data`, and `init_user0` fails ("reboot suppressed").
  - 24.18 s: `bpfloader` exits 1, and its `reboot_on_failure` reboots the phone (`reboot,netbpfload-missing`). The loader is in the tethering APEX, which is compressed (`.capex`) and has to be decompressed into `/data` first.
- Cause of both: `init.cityman.rc` never runs `mount_all`. First stage mounts only the `first_stage_mount` entries, and nothing mounted `userdata` afterwards. Fix: `on fs` `mount_all … --early` and `on late-fs` `mount_all … --late`.
- `/data` will be formatted at the first boot (`formattable`, f2fs). Because `emulated_storage.mk` sets `external_storage.casefold.enabled`, fs_mgr runs `make_f2fs -O casefold -C utf8`, and f2fs cannot mount that without `CONFIG_UNICODE`, which was off.
  - The kernel config starts from allnoconfig, while Lineage's fragments assume Android's GKI defconfig as their base.
  - Compared with `kernel/mainline/configs/defconfigs/arm64/gki_defconfig`, 340 GKI options were missing, most of them hardware drivers or ACK-only.
  - `android.config` now adds `UNICODE`, `F2FS_FS_COMPRESSION`, `BLK_INLINE_ENCRYPTION_FALLBACK`, `OVERLAY_FS`, `ANON_VMA_NAME`, `LRU_GEN` (on), `BLK_CGROUP_IOPRIO`, and netd's iptables matches and targets (kernel #98).

## 17 Dec 2026, 12:0x: Lineage build 10 (kernel #98, mount_all)

- Kernel #98 (`Image` `d7bd8386…`) staged with `setup-tree.sh` (36 modules).
- The first try was a full rebuild (151,072 actions). `build-limited.sh` defaulted to `USE_CCACHE=1`, while builds 5–9 had run with `USE_CCACHE=0`. The changed compiler wrapper (`CC_WRAPPER "" -> ccache`) dirties every compile. Stopped at ~2,100 actions (harmless).
  - `USE_CCACHE` now defaults to 0 in `build-limited.sh` and `build.sh`.
  - The rerun still had 93,708 actions: the stopped run had already rebuilt host tools that most actions depend on.
- **12:52:59: the PC froze** during the heaviest C++ part of the build, at 53 %. The owner restarted it at 13:40, and Windows was up again at 13:41.
  - The isos session's diagnosis: the SSD (Kingston KC3000) most likely dropped out. Its firmware was updated to EIFK31.7 before the restart, and it now reports Healthy.
  - The phone did not notice: #93 kept running (uptime 7668 s at 13:44), battery 96 %, the RNDIS link came back.
- The relumia-build ext4 replayed its journal cleanly (no errors). Files had been written up to 10:52:58 UTC, so little or nothing was lost. To be safe, I deleted the outputs written in the build's last three minutes and the empty ones from the ten before (11,007 files), so they are rebuilt.
- 13:54 the build resumed more gently, at the owner's request (relayed by isos): `-j8` instead of 12, `nice 10`, and `ionice -c3`, now the defaults in `build-limited.sh`.
  - The WSL kernel's disks use the `none` scheduler, which ignores I/O priorities, and it has no blk-throttle (cgroup v1, no `BLK_DEV_THROTTLING`). Only the lower `-j` lowers the write rate.
- Build 10 completed in 45:12 at `-j8`, with no freeze. `super.img` raw `621558da…`; ramdisk unchanged (`64944289…`); logwrap ramdisk rebuilt (`57042378…`).

## 17 Dec 2026, 14:4x: super written with build 10 (#8)

- `write_block.py super '\\wsl.localhost\relumia-build\home\builder\android-boot\super.img'` from #93 (uptime ~2.8 h, battery 96 %).
- 14:43:09–14:52:55: 6,442,450,944 B; **sha256 on the PC, streamed and read back: `621558da…`**. Battery afterwards 94 %, 45.2 °C.

## 17 Dec 2026, 14:56: kernel #98 + build 10: Android reaches system_server and the boot animation, then a GPU hang resets it (#8, #9)

- 14:55 the logwrap ramdisk (`57042378…`) with #98 (`d7bd8386…`), loaded from #93 (battery 94 %, 44 °C). 14:56:41 go. The owner moved the desk camera away for a while at ~14:57.
- **The owner saw the LineageOS boot animation for a moment.** The boot manager showed at 14:59:05, and #93 was back at 14:59:37 (POFF `0x02`). Log: `out/android-logs/boot98.txt`, to uptime 109 s.
- How far it got:
  - 16 s: `/data` formatted (`make_f2fs`, casefold) and mounted (f2fs) at 17.5 s.
  - 12 s: msm, panel and GPU microcode loaded, fbcon on the msm framebuffer. 70 s: Wi-Fi firmware (ath10k) loaded.
  - 54–59 s: apexd decompressed the compressed APEXes (adbd, tethering, …). netbpfload passed.
  - 71–74 s: healthd (battery 94 %, 45.2 °C), watchdogd, adbd and `system_server` (pid 716) started. 82 s: SurfaceFlinger, then `bootanim`.
- **82.0 s on: GPU SMMU faults** (`*** fault: iova=16d2000`, then …`2040`, later random addresses; 30 printed, rate-limited). The first one is at a low GPU address, 7 MB above the address space's 16 MB base.
- **108.8 s: `hangcheck detected gpu lockup`, 109.0 s `hangcheck recover!`, then the reset (`0x02`).** Patch 0030 already keeps the crash-state capture out of the SMMU, VMIDMT and XPU. A full recovery after that fix was never seen on Linux, so recovery itself is still open.
- **No adb on USB:** `sys.usb.configfs=0`, so init took the legacy `android_usb` path, and `IUsbGadget/default` was never found.
  - Lineage's `init.mainline.rc` imports `init.mainline.usb.rc`: the configfs gadget, plus `sys.usb.configfs=2`, which starts the gadget HAL in its APEX. Both are built into `/vendor/etc/init/hw/`, but nothing imported them, because init reads only `hw/init.${ro.hardware}.rc` from there.
  - `init.cityman.rc` now imports `init.mainline.rc`. `init.mainline.qcom.rc` is left out because it would also start the remoteprocs (#18).
- **Charger, after the reset:** the limits read 300 mA / 3600 mV (the minimum codes of `FCC_CFG` and `VFLOAT_CFG`) instead of 2000 mA / 4350 mV, so the phone is not charging: -600 mA at idle, 91 %, 42.7 °C at 15:05.
  - Nothing on the Android side writes them: the kernel has no charger driver, the FG driver has no write path for them, and healthd only reads.
  - After the 11:37 reset (battery ~40 °C) the limits were normal. The firmware that runs at every reset most likely chose them for a 45 °C battery (*not verified*).
  - Not written by me (charger rule). Next: a reset with the battery below 40 °C, then read them again. If they stay low, W10M charges it.

## 17 Dec 2026, 15:19–15:36: build 11 + kernel #99: no more GPU faults, adb over USB; system_server crash-loops on a missing BPF map (#8, #9)

- **15:19:53–15:26:32 `write_block.py super <build 11> --base <build 10>`**: the new `--base` mode compares the two images (52 s through the WSL share), sends only the changed 1 MiB chunks (**45 ranges, 65 MiB of 6144**, 3 s), writes them with `dd seek=… iflag=fullblock`, then reads the whole partition back: **`bb77b258…` both ways**. Before using it on super, it was tested on a 32 MiB `/tmp` file (4 ranges, read-back matched).
- **Kernel #99** (`vmlinuz.efi d2ab0715…`, `Image 64df38fa…`) = #98 + **patch 0042** (qcom_iommu, msm8994 only):
  - an `iotlb_sync_map` that invalidates the domain's ASID after every map while the SMMU is powered;
  - a TLBIASID whenever a bank is programmed again at resume;
  - a fault print saying whether the page table maps the faulting address;
  - `qcom_iommu.tlbinv_on_map=0` turns the first part off.
  - Downstream had the same workaround as `CONFIG_MSM_IOMMU_TLBINVAL_ON_MAP` ("older targets which have a hardware bug").
- 15:27:37 kexec (logwrap ramdisk `57042378…`; battery 81 %, 46 °C, not charging since the 14:59 reset).
- **15:28:52 `adb` on USB** (`18D1:4EE7`, ~46 s uptime): the configfs gadget from `init.mainline.usb.rc` and the gadget HAL work. The first Android shell on this phone.
- **0 SMMU faults and no GPU hang in 250 s** (boot 98 had 25,000+ from 82 s on, then a hang and a reset). SurfaceFlinger started at 37 s and bootanim at 47 s. A screenshot (`screencap`) shows the LineageOS boot animation at 1440×2560.
- **system_server crash-loops** (zygote restarted at 93, 138, 183 and 229 s): SIGABRT in `BpfMapRO<u64,u64>::abortOnMismatch` ← `meminfo::ReadProcessGpuUsageKb` ← `Debug.getGpuTotalUsageKb` (ActivityManager). `/sys/fs/bpf/map_gpuMem_gpu_mem_total_map` does not exist. Android 17's `BpfLoader-rs` failed to load:
  - every tracepoint program (gpuMem, gpuWork, kernelWakelockDuration, memevents) with EINVAL: the kernel has no `PERF_EVENTS`/`FTRACE`, so no `BPF_EVENTS`;
  - `timeInState`, which needs kernel BTF.
- 73 × `pp done time out, lm=2` (the second mixer of the split display), as in boot 98.
- The CPUs reached 76–83 °C (throttled to 384 MHz/960 MHz) and the battery 51 °C. **15:32:19 `adb reboot`**, Linux #93 back ~15:35, POFF `0x02`.
- **Charger after this reset: 950 mA / 4240 mV, "Charging (Fast)"**, battery 45.7 °C. Three resets now fit one rule (*Live*): the firmware sets the charge limits from the battery's temperature at the reset:

  | Battery at the reset | Limits |
  |---|---|
  | ~40 °C (11:37) | 2000 mA / 4350 mV |
  | ~46 °C (now) | 950 mA / 4240 mV |
  | hotter, in Android (14:59) | 300 mA / 3600 mV (no charging) |

  Linux never changes them. A warm reset can leave the phone discharging until the next reset.
- Next: kernel #100 with `PERF_EVENTS`, `FTRACE`, `KPROBES` and `KPROBE_EVENTS` (`tools/linux/android.config`).

## 17 Dec 2026, 15:45–16:05: kernel #100 + build 12: **LineageOS boots to the setup wizard** (#8)

- **Kernel #100** (`vmlinuz.efi 9d61bb99…`, `Image 2355eb38…`) = #99 + `PERF_EVENTS`, `FTRACE`, `KPROBES` and `KPROBE_EVENTS`, which turn on `BPF_EVENTS` and `TRACING` (`tools/linux/android.config`).
  - Near-full rebuild. The modules changed too (`struct module` gains tracepoint and kprobe fields), so vendor was rebuilt: Lineage build 12 took 1:24.
  - The ramdisk is unchanged (`64944289…`).
- **15:50:46–15:57:13 `write_block.py super --base`**: 42 ranges, 84 MiB; read back **`a9d1876e…`**.
- 15:57:22 kexec (battery 77 %, 46.7 °C, charging at 950 mA / 4240 mV). **15:58:33 adb.**
- What the BPF loader does now:
  - `map_gpuMem_gpu_mem_total_map` and the other tracepoint programs' maps are pinned.
  - Still failing: `timeInState` and `dmabufIter` (no kernel BTF), and `fuseMedia` (no fuse-bpf). Nothing aborts on them.
- **system_server runs once and stays up** (zygote started once). **`sys.boot_completed=1` at ~120 s.** The boot animation stopped.
  - `screencap`: **"Welcome to LineageOS"**, the setup wizard, with the Wi-Fi and charging icons.
- The panel was dark at first: Android had put the screen to sleep after its 60 s timeout (`mWakefulness=Asleep`, viewport inactive, touch mapper DISABLED).
  - `input keyevent KEYCODE_WAKEUP` woke it. **The desk camera shows the setup wizard on the phone's own panel.**
  - The touch mapper is then DIRECT (Synaptics S3708AR, 1440×2560). Backlight `cityman-panel` 211/255.
  - Screen timeout set to 5 min (`settings put system screen_off_timeout 300000`).
- Input devices: touch, power key, volume (resin + gpio-keys), hall sensor, haptics.
- At ~200 s: Android shows USB powered and charging (75 %, 50.5 °C). CPUs 75–87 °C, mostly the first boot's media scan (102 % CPU) and the setup wizard.
- **~16:02: the phone reset out of Android** (no adb, UEFI bootstrap on the camera, Linux #93 back 16:03:26). POFF **`0x04`** (PMIC watchdog).
  - The logwrap log (to 276 s) shows nothing wrong.
  - This was the dead man's switch built into `kexec-android.sh`: `watchdog.open_timeout=300`, while watchdogd opens only one of the two watchdogs. The other resets the phone ~300 s into the boot.
  - At 276 s healthd read the battery at 51.5 °C and −1.4 A: the USB input stays at the firmware's 500 mA in Android (the go step hands the charger back), so heavy first-boot load drains it.
  - After this warm reset: 950 mA / 4180 mV.
- **16:06:17 kexec again with `OPEN_TIMEOUT=0`** (no switch; the kernel keeps feeding the second watchdog, so a kernel hang or a panic still resets the phone). adb at 16:07:29. **`boot_completed` within ~95 s** (the first boot's work is done; settings kept on /data). Screen awake. Battery 73 %, 50.2 °C; CPUs 75–84 °C with the setup wizard idle at 31 % CPU.

## 17 Dec 2026, 16:15–17:20: **LineageOS boots on its own** from the boot menu, through the Linux shell's initramfs and `kexec_file_load` (#29)

- **16:1x xbootldr, first try (direct EFI boot).** XBOOTLDR got Android's `vmlinuz.efi` (#100, `9d61bb99…`), `cityman.dtb` (`caf517d8…`), the logwrap ramdisk (`57042378…`) and a one-shot systemd-boot entry `loader/entries/lineage+1.conf` (sort key `20-lineage`).
- **16:22:33 EFIESP written** (`tools/write_efiesp.py`) with `dumps/wpinternals/efiesp-cityman-xbl.bin` **`7e736f31…`**: `loader.conf` `timeout 3` and no default; the Linux entry gets sort key `50-linux` (`repack-efiesp.sh --kernel --loader`).
  - The first try, from the 04:41 image (`f23d6adf…`), was refused by the guard: Windows had since rewritten `BCD`, `bcd.LOG`, `FveEnableSvc.log` and `mmo_uefi_start_flag.txt` while W10M ran. Repacked from the live image (`f95a4542…`): 154 other entries byte-identical, `SbcpFlightPolicy.p7b` present.
- **16:23:04 `reboot.sh` → Linux #93 at 16:23:58, not Android.** systemd-boot never saw XBOOTLDR (*Live*, its EFI variables, read only):
  - `LoaderEntries` lists only `cityman.conf` and `auto-reboot-to-firmware-setup`, and `lineage+1.conf` was not renamed (never tried).
  - `LoaderDevicePartUUID` is partition 40 (EFIESP), `LoaderImageIdentifier` `\EFI\BOOT\BOOTAA64.EFI`, `LoaderFirmwareInfo` "LumiaWoA authors".
  - `BootCurrent` is Boot0002 "Lumia BootApp" (an FV app). There is also a "UEFI Shell" in the firmware volume.
  - Partition 41's GPT type is XBOOTLDR, and its FAT32 boot sector is valid. Why the firmware does not show its volume is not known.
  - EFIESP has only 950 KB free, too little for Android's 7 MB kernel and ramdisk.
- **The route taken instead:**
  - The boot menu's LineageOS entry boots **the Linux shell's own kernel with `cityman.boot=android`**.
  - Its initramfs mounts XBOOTLDR read-only and jumps into Android's kernel with `kexec_file_load`. The tool is `cityman-kexec`, a static nolibc binary in the initramfs (`CONFIG_KEXEC_FILE`).
  - The files it boots are `/cityman/android/{Image,ramdisk.img,cmdline.txt}`.
  - Neither watchdog driver stops on reboot, so the APSS watchdog fed by the initramfs keeps running through the jump. Android's kernel (`qcom_wdt` built in) feeds it.
- **16:43:25 xbootldr reformatted** (`FORMAT=1 tools/phone/xbootldr-sync.sh`): `mkfs.fat -F 32 -n XBOOTLDR`, now over the first **120 MiB** only.
  - Why: `tools/lineage/logwrap` writes its kernel log raw at 128 MiB. It assumed an empty FAT, but FAT allocation moves forward with every rewrite and would reach the log area.
  - Written, and read back from a fresh mount: `Image 2355eb38…` (#100), `ramdisk.img 64944289…` (the normal one, not logwrap), `cmdline.txt c783e639…`, `vmlinuz.efi 9d61bb99…`, `cityman.dtb caf517d8…`.
- **16:44:11 RAM test of kernel #94** (`tools/phone/kexec-linux.sh go cityman.boot=android`, kexec from #93).
  - #94's initramfs ran the branch ("LineageOS kexec from /dev/mmcblk1p41, poff 02"), but `cityman-kexec` failed and the shell came up at 16:44:47.
  - Unfed, the PMIC watchdog (127 s) reset the phone at 16:46. The reason was on the SD card's diag log; the RTC is unset, so the boot was found by its command line.
- **16:51:53 #94 again, as a shell.** By hand, `cityman-kexec -n` gave **EBADF**. My bug:
  - nolibc's `my_syscallN` binds each argument to its register as it is evaluated.
  - The `strlen()` call in the argument list then clobbered x0, the kernel fd.
  - Fixed by computing the length first; checked in the disassembly. Loaded fine (`kexec_loaded` 1).
- **16:53:45 jump from #94 by hand → LineageOS.** adb 16:54:33, `boot_completed` 16:55:13 (the device tree is built by the kernel from #94's).
  - **~16:55:20 the screen went dark and USB vanished from the PC**, a few seconds after the lock screen showed. Keyguard's ~10 s timeout, then very likely suspend.
  - The owner pressed power and unlocked it: Android ran, but USB did not come back. No reset (no POFF change, no shell).
  - The owner restarted it from Android at ~17:02: Linux #93 at 17:03:48.
  - Android's kernel log copy (`/metadata/cityman/kmsg.txt`, read-only from the shell; `out/android-logs/boot-kexecfile-kmsg.txt`) stops at `boot_completed`, before the loss. It shows the gadget's first bind fail at 41 s ("couldn't find an available UDC or it's busy") and a retry succeed.
- **17:05:57 kernel #95 (Image `689491e7…`), RAM test of the whole chain:** #93 → #95 (kexec) → initramfs → `cityman-kexec` → LineageOS.
  - adb 17:07:18. `settings put global stay_on_while_plugged_in 7` before the lock screen (persists on /data).
  - With the screen kept on, adb held past `boot_completed`: the USB loss comes with the screen-off/suspend.
- **17:10:16 `adb reboot bootloader`** (no root needed; adb root is now off by LineageOS's setting):
  - Android's init wrote **`bootonce-bootloader`** into misc's bootloader message (`/dev/mmcblk1p42`).
  - The PON reboot-mode driver set PM8994 `SOFT_RB_SPARE` (`0x88F`) to **`0x08`**. The firmware ignored it: the boot menu, then Linux #93 at 17:11:24. POFF `0x02`.
- **Kernel #96** (`Image c272e36f…`, `vmlinuz.efi 46d0df76…`): the initramfs reads misc. `bootonce-bootloader` is cleared and the boot stays in the shell; `boot-recovery` stays in the shell and is left as is.
  - 17:13:09, #96 with the flag still in misc: **stayed in the shell** ("adb reboot bootloader (misc cleared)"), misc empty.
  - 17:14:03, #96 again: **LineageOS**, adb 17:15:11, `boot_completed` 17:15:51.
- **17:17:34–17:17:37 EFIESP written** with `dumps/wpinternals/efiesp-cityman-lineage.bin` **`f8d547bb…`** (base `7e736f31…` = live, read back OK). Repacked with `--kernel --loader`:
  - kernel #96 and `cityman.dtb caf517d8…`;
  - `loader.conf` `3b1b1309…`: `timeout 3`, `default lineage.conf`;
  - `entries/cityman.conf` `17da0d4c…`: "Linux shell", `50-linux`;
  - `entries/lineage.conf` `51f260ba…`: "LineageOS 24.0", `20-lineage`, the same options plus `cityman.boot=android`.
  - 153 other entries byte-identical to the base; `SbcpFlightPolicy.p7b` present.
- **17:17:47 `reboot.sh` → firmware → boot menu → LineageOS entry → #96 → LineageOS, nothing from the PC.**
  - adb 17:19:19 (92 s), **`boot_completed` 17:20:00**. The camera shows the bootstrap, the shell kernel's console, then Android's.
  - `screencap`: the lock screen, Wi-Fi up, USB charging.
  - Battery 75 %, 48.0 °C (healthd), hottest zone 82 °C during the boot. The USB input stays at the firmware's 500 mA in Android.
- **systemd-boot now defaults to LineageOS.** It comes after the Windows Boot Manager menu (10 s), which still defaults to "Linux 6.12 (BootShim Unsigned)"; pick "Windows Loader" there for W10M.
  - **To the Linux shell:** `adb reboot bootloader` from Android; the "Linux shell" entry (volume keys, 3 s); or `/cityman/boot-shell-once` on XBOOTLDR.
  - A crash (POFF `0x04`) also boots the shell once, so a crashing Android cannot loop.
- **The ways back, through the firmware (kernel #96 from EFIESP), all *Live*:**
  - 17:21:48 `adb reboot bootloader` from LineageOS → shell at 17:22:55, booted from the LineageOS entry ("adb reboot bootloader (misc cleared)", misc empty). Unfed until session-up ~2 min later, no reset: the PMIC watchdog is off after a reset.
  - 17:25:05 `reboot.sh shell` (new) → shell at 17:25:59 ("boot-shell-once (removed)").
  - 17:26:15 `reboot.sh` → LineageOS, adb 17:27:53, `boot_completed` 17:28:32. Left running for the owner.

## 17 Dec 2026, 17:34–17:50: Android frame rate, first measurements (#9)

The owner asked for faster UI and higher fps. Frames are measured from the PC with `tools/android/fps-bench.sh <label>` (new; non-root adb): Settings is opened, then flung 8 times down and 8 times up, then the launcher's app drawer gets 6 flings. hwui's statistics come from `dumpsys gfxinfo` and SurfaceFlinger's from `--timestats`, with clocks and temperatures before and after. Results go to `out/fps/`.

- **17:35 baseline** (LineageOS build 12, kernel #100; battery ~44 °C):
  - Settings: 260 frames; hwui p50 32 ms, p90 46 ms; 8.9 % janky.
  - SurfaceFlinger's present-to-present intervals were 33 ms in 221 of 258 frames, about **29 fps**. Every frame was client (GPU) composited, RenderEngine 6.4 ms.
  - App drawer: 103 frames, p50 29 ms.
- **The render rate was 30 Hz.** `dumpsys SurfaceFlinger` showed `renderRate=30.01 Hz` with the 60.01 Hz mode active: 9 min 22 s at 30 Hz, 24 s at 60 Hz since boot.
  - The display manager's render range is [0, 60]. With frame rate override and content detection on, SurfaceFlinger measured the slow app frames, voted 30 Hz for them and then kept rendering at 30 Hz.
  - **`settings put system min_refresh_rate 60.0`** (persists in /data) moved the render rate to 60.01 Hz and the app/SF durations from 33.3/32.3 ms to 16.7/15.7 ms.
- **17:38 rerun at 60 Hz:**
  - Settings: 422 frames in the same gestures. Present intervals mostly 16 ms (272), 33 ms (72), about **47 fps**. hwui p50 42 ms, because its deadline is now one 16.7 ms vsync.
  - App drawer: 141 frames.
- For the build: `ro.surface_flinger.enable_frame_rate_override=false` and `ro.surface_flinger.use_content_detection_for_refresh_rate=false` in the device's `vendor.prop` (as mainline's generic device sets the first one).
- **One Settings scroll, frame by frame** (`dumpsys gfxinfo framestats`, 120 frames, p50):
  - vsync → UI thread 9.6 ms; UI thread 0.8 ms; waiting for the RenderThread 15.8 ms;
  - RenderThread issue 19.7 ms, of which 8.9 ms is `dequeueBuffer` (waiting for a free buffer);
  - GPU 9.6 ms; vsync → GPU done 58 ms.
- **GPU and CPU clocks over a scroll:**
  - GPU: 303 or 628 MHz in 26 of 31 samples (devfreq simple_ondemand, 50 ms polling).
  - A53: 1478–1555 MHz; A57: 384–1958 MHz.
  - schedutil's rate limit follows the transition latencies (275/336 µs).
- **Every layer goes to the GPU.** drm_hwcomposer reported 154 of 154 frames "Flattened" over a scroll, composition efficiency 0.
  - The cause is upstream drm_hwcomposer's `LayersUseDifferentColorspaces()`: the status bar's buffer has an UNKNOWN dataspace (`kDefault`), the apps' V0_SRGB (`kBt709`).
  - Without a per-plane color pipeline (not in 6.12), it flattens any frame with both. Every frame has the status bar.
  - SurfaceFlinger composes UNKNOWN as sRGB, so `android/patches/external/drm_hwcomposer-upstream/0001-…` counts `kDefault` as `kBt709` there. `setup-tree.sh` now applies `android/patches/<project>/*.patch` to the tree.
- **17:46:4x `adb root` (refused: LineageOS's "Rooted debugging" is off) restarted adbd, and USB vanished from the PC for good.** The screen stayed on, and Settings was still shown (camera).
  - This is the second USB loss that came right after an `adb root`. The first (16:55, put down to screen-off in #36) came with one too.
  - The gadget's re-enumeration after an adbd restart may be what fails on this SuperSpeed-only link. **Do not run `adb root` on Android** until that is fixed.
  - The owner was asked to restart the phone from Android's power menu.
- Build 13 started (~17:49): the HWC patch and the two SurfaceFlinger properties.
- **Build 13** (17:53–17:54 UTC+2, incremental, 1:28; super raw **`3bbdc560…`**, other boot files unchanged):
  - drm_hwcomposer with the colorspace patch;
  - `ro.surface_flinger.enable_frame_rate_override=false`, `ro.surface_flinger.use_content_detection_for_refresh_rate=false`;
  - cpusets in `init.cityman.rc`: background, system-background and restricted on CPUs 0–3 (A53); top-app, foreground, foreground_window and camera-daemon on 0–7.
  - The first try stopped in `check_vintf`. The single-module build of the HWC service (17:47) had also installed its non-APEX copy and VINTF fragment into the product's `vendor/`, which clashed with the APEX's. Removed those three files and `vendor.img`/`super.img`, then rebuilt.
  - `make-boot-files.sh` deleted `~/android-boot` with build 12's raw super, so no `--base` this time. It now keeps the old image as `~/super-prev.img`.
- 17:57 the owner restarted the phone: LineageOS, adb 17:58:26, `boot_completed` 17:59:02. `min_refresh_rate` still 60.0. Battery 69 %, 47 °C.
- 17:59:22 `adb reboot bootloader` → Linux #96 at 18:00:23 (`super-speed`); session-up: 69 %, 46.2 °C, charger limits 950 mA / 4240 mV (the warm band, #34).
- **18:00:35–18:10:25 `write_block.py super <build 13>`** (full write): 6 GiB in 247 s (26 MB/s). **sha256 PC, streamed and read back: `3bbdc560…`**.
- 18:10:35 `reboot.sh` → firmware → LineageOS. **The camera at 18:15 showed the lock screen (both panel halves correct), but USB never enumerated**: no 045E/18D1 device on the PC.
  - This is the first Android boot of five without USB; this boot's kernel log is in `/metadata/cityman/kmsg.txt`.
  - The owner was asked to restart it from the power menu.
- 18:17 the owner restarted it: adb 18:18:59, `boot_completed` 18:19:36 (USB fine this time).
  - Build 13 on the phone: `enable_frame_rate_override` and `use_content_detection_for_refresh_rate` false.
  - cpusets: background 0-3, system-background 0-3, top-app 0-7.
  - renderRate 60.01 Hz all boot. Battery 61 %, 50 °C.
- **18:20 `fps-bench.sh b13`** (CPU zones 75–80 °C before it):
  - Settings **49.6 fps**, hwui p50 36 ms; drawer **53.8 fps**.
  - **drm_hwcomposer still flattened all 730 frames.** Since boot it had reached 0.85 efficiency, but only from the boot animation and lock screen.
  - The phone runs the patched binary: the APEX's service is `24793d64…`, the same on the phone and in the build.
- **Debug build 14** (`a4435c62…`, a log line every 30 validations): written 18:27–18:33 with `--base` (42 ranges, 101 MiB of 6144, read back OK).
  - Booted 18:33:51. adb came up at 18:35:26, **dropped, and came back at 18:37:17**; `boot_completed` 18:37:50.
  - The log during a Settings scroll: `layers=3 flatten=0 ctmgpu=0 diffcs=1 colorpipe=0 planes=9`. **Colorspaces 2, -695231088, 2.**
  - **The status bar's colorspace is uninitialized memory.** `HwcLayer` default-initializes its `LayerData`, whose `colorspace` and `transfer_func` have no initializers. `PopulateLayerData()` sets the colorspace only for a dataspace that is not UNKNOWN, so the status bar kept garbage and never matched an app.
  - The patch (`0001-layer-colorspace-initialized-and-unknown-is-srgb.patch`) now gives both fields defaults (`kDefault`, `kUnknown`) and still counts `kDefault` as `kBt709`.
- **Build 15** (`9a180fa1…`) written 18:42–18:48 with `--base` (101 MiB, read back OK; battery 56 %, 48.5 °C). `reboot.sh` 18:48:44 → `boot_completed` 18:50:54.
- **18:52 `fps-bench.sh b15`: no client composition at all.** drm_hwcomposer counted 776 frames, 0 flattened, 0 GPU pixels (efficiency 1); SurfaceFlinger's RenderEngine time went to 0.
  - Settings **53.5 fps** (423 of 486 intervals at 16 ms); hwui p50 30 ms, p90 42 ms, janky 15 %.
  - Drawer **56.7 fps** (130 of 139 at 16 ms); hwui p50 24 ms.
  - The camera showed the home screen composed by the planes: status bar, the scaled wallpaper, clock and dock correct, with no seam between the panel halves.
- **Settings scroll so far: 29 fps (30 Hz render rate) → 47 (60 Hz) → 53.5 (display planes).**
- **Per-frame breakdown on build 15** (`framestats`, Settings, p50):
  - vsync → UI 0.7 ms; waiting for the RenderThread 6.7 ms; RenderThread issue 14.3 ms (dequeueBuffer 5.2); GPU 9.4 ms; vsync → GPU done **32.7 ms** (58 before the planes).
- **Every CPU reported `cpu_capacity` 1024**, because the DT had no `capacity-dmips-mhz`. The scheduler took the A53s for as fast as the A57s, and Settings' RenderThread ran on an A53 in 9 of 10 samples.
  - `cityman-cpufreq.dtsi` now gives the A53s 578 and the A57s 1024 (Arm's Juno r0 figures). With the top rates that is capacity 459 against 1024. Shell kernel **#97** (Image `3239c3de…`, `vmlinuz.efi 00553f31…`, `cityman.dtb 82d1dda9…`; no other change from #96).
- **A new DT cannot be RAM-tested by kexec on this phone:**
  - kexec-tools (Alpine) now tries `kexec_file_load` first. On arm64 that passes on the running kernel's DT and ignores `--dtb`: 18:56 and 19:00, #97 booted, but with the old DT.
  - The `kexec_load` syscall (`-c --dtb`) did not boot. 19:07:45 with the plain new DTB and 19:10:07 with the live FDT plus the two properties (`fdtput`): both reset the phone (POFF `0x02`), then the firmware boot.
  - 19:01–19:02 my mistake: I ran a second kexec from a shell without session-up. Its handover stopped at the missing USB power supply, and at 19:02:13 the PMIC watchdog bit (POFF `0x04`): the safety net working.
  - The `DTB=` option I tried in `kexec-linux.sh` is gone; the header says why.
- **19:16:08–19:16:11 EFIESP written** (`write_efiesp.py`, base `f8d547bb…` = live) with `dumps/wpinternals/efiesp-cityman-cap.bin` **`f797916d…`**: kernel #97 + the capacity DTB, `--kernel` only. 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present; read back OK. #97 had booted by kexec at 19:00 (shell, `super-speed`). Battery 48 %, 48.5 °C.
- 19:16:20 `reboot.sh` → firmware → #97 → LineageOS, `boot_completed` 19:18:27. **`cpu_capacity` 459 (A53) / 1024 (A57)**. RenderThread on an A57 in 5 of 10 samples.
- **19:20 `fps-bench.sh cap`:**
  - **Settings 58.4 fps** (507 of 520 intervals at 16 ms), hwui p50 26 ms, p90 34 ms, janky 5.5 %.
  - Drawer 56.9 fps.
  - CPU zones 68–79 °C.
- **Settings scroll today: 29 → 47 (60 Hz) → 53.5 (planes) → 58.4 fps (capacities).**

## 17 Dec 2026, 19:30–20:15: GPU damage region, three resets in LineageOS, a reset log (#9)

- **Mesa: freedreno's damage region** (`android/patches/external/mesa/0001-…`), ported from the Lumia 830's Mesa 20.3 patch to Mesa 26.2.3.
  - With `EGL_KHR_partial_update`, a GMEM tile that lies wholly in the frame's damage region is not first loaded from memory ("restore"). In a full-window scroll, that saves reading the whole 1440×2560 buffer every frame.
  - Switches: `debug.mesa.fd.damage=0` turns it off. `debug.mesa.fd.damage.log=1` logs every 100 tiled batches.
  - The vendor's Mesa is `external/mesa` (built by `mesa3d_cross.mk`), not AOSP's `external/mesa3d`. My first build patched the wrong tree, and Mesa was not rebuilt.
- **Build 16** (super `da2bbe00…`).
  - 19:42–19:52: full write. My no-op first build had already rotated the delta base, so `super-prev.img` was a rebuild of build 15 and not the image the phone held (two builds of one tree differ in their bytes). The read-back matched.
  - Fix: `make-boot-files.sh` no longer rotates. After a verified write, `tools/lineage/super-written.sh <sha>` hard-links the image as `~/super-live.img`, the next `--base`.
- 19:52:59 `reboot.sh`, but Android came up only at 19:59:24. The first attempt reset before Android's system server started (no dropbox `SYSTEM_BOOT` for it); the cause is unknown.
- **The damage region works:** Settings scroll, `fd damage: 45 of 100 batches restore colour, 53 had a damage region: 636 of their 636 tiles not restored`.
- **Then three resets in LineageOS:**
  - ~20:01:45 during the first A/B bench run, and ~20:04:00 nearly idle, each followed by a boot into Android (boots 20:02:26, 20:04:44).
  - Not a panic or a hang: either one trips the PMIC watchdog (POFF `0x04`), which boots the shell.
  - Android's battery at 20:05 read **37 %, 3384 mV at −821 mA, 51.5 °C**. That is ~0.45 Ω inside: a 2–3 A spike (A57s + GPU, more of them on the A57s since the capacities) would take it below the PMIC's undervoltage lock-out. That is a reading, not a proof.
  - The A/B results of that run are void.
- 20:06 to the shell (`adb reboot bootloader`): 38 %, 50 °C, health **Warm**, discharging at −366 mA on the firmware's limit.
  - `chg-watch.sh` stopped itself on "health Warm", as designed.
  - Restarted at 20:09:48 once health read Good (47.7 °C): 500 mA until ≤ 40 °C, then 1200 mA.
- **Reset log:** the shell's initramfs now appends PM8994 `0x808`–`0x80f` (power-on, warm-reset and power-off reasons; POFF2 `0x20` = undervoltage) to XBOOTLDR's `/cityman/resets.log` on every boot. Shell kernel **#98** (Image `76f488ad…`, `vmlinuz.efi f261f14a…`).
  - 20:12:38 RAM-tested by `kexec-linux.sh go`, with `boot-shell-once` set so the kexec stayed in the shell. Its first line: `lineage pon/warm/poff 808-80f: 21 00 00 00 02 00 00 00` (PS_HOLD, from the 20:06 `adb reboot bootloader`).
  - The time field is the PMIC RTC's count, not wall time.
- **20:13:26–20:13:29 EFIESP written:** `efiesp-cityman-k98.bin` **`bf83e34c…`** (base `f797916d…` = live, `--kernel`). 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present; read back OK.
- In the next build: `init.cityman.rc` clock caps by property (`debug.cityman.a57_max`, `a53_max`, `gpu_max`), for A/B runs and a weak battery. `fps-bench.sh` gains shade, recents and cold-launch scenarios and samples the battery every 0.5 s; `tools/android/ab.sh` runs a switch both ways, in turns.
- **20:20:17–20:26:41 build 17** (`37b58057…`: `init.cityman.rc` clock caps), delta write against build 16: 44 ranges, 65 MiB, read back OK; `super-live.img` = build 17.
  - The read-back's sha256 drew up to **1009 mA** from the battery in the shell (34 %, 3444 mV, 49.7 °C), and `chg-watch` stopped on "health Warm" again.
- 20:28 in the shell, A57s offline (`cpu4`–`7`): idle draw on the 500 mA input went from −88 to −13 mA, i.e. ~75 mA less. The battery barely charges until it is ≤ 40 °C and the governor goes to 1200 mA. Left offline while it charges.
- Android's kernel log at boot showed **`msm_mdp … pp done time out, lm=2`** 13 times in 110 s (rate-limited).
  - Each one is a commit that waited mdp5's whole 50 ms for the command-mode transfer to finish. They likely match the 66 ms present intervals in the bench (3 per Settings run).
  - `fps-bench.sh` now counts them per scenario, along with the mean GPU/A53/A57 clocks.

## 17 Dec 2026, 20:40–22:35: undervoltage confirmed, the A57s capped, GPU and HWUI measurements (#9, #37)

- 20:43–21:33 in the shell, `chg-watch` at 1200 mA: ~+755 mA into the battery at 40.7 °C, **36 → 60 %**.
- **The display in the shell:** `kmscube -c 600` (Alpine chroot) ran at **59.77 fps** with **0** `pp done time out` and 1377 msm IRQs.
  - So the panel refreshes at 59.77 Hz, not the mode's 60.01 Hz, and the timeouts need Android's conditions.
  - `kmscube` and `modetest -v` stop as soon as stdin closes ("user interrupted!"): feed them `sleep 120 |`.
- 21:40 `reboot.sh` → build 17, `boot_completed` 21:42: 61 %, 3635 mV, 44.2 °C.
  - SurfaceFlinger's `VSyncTracker` has learned the real period, `ideal period 16.66ms: period = 16.73ms`, while its mode still says 60.01 Hz.
- **21:43 the phone reset under `fps-bench.sh`** as the Settings scroll began; it was back in Android at 21:44.
  - At 21:45:50, in the shell, `/cityman/resets.log` read **`22 00 00 00 00 20 00 00`**.
  - **POFF2 `0x20` = UVLO** (undervoltage lock-out); PON1 `0x22` = SMPL + PON1.
  - **The cause of #37 is confirmed: this battery collapses under Android's peak load, even at 61 %.**
- 21:47 the A57 cluster's draw in the shell (`out/a57-power.sh`: 4 busy loops on CPUs 4–7, the battery sampled every 0.5 s for 4 s, 500 mA input):

  | A57 | Battery current | Lowest voltage | Hottest zone |
  |---|---|---|---|
  | idle | −79 mA | 3880 mV | 56 °C |
  | 864 MHz | −1004 mA | 3596 mV | 82 °C |
  | 1248 MHz | −978 mA | 3574 mV | 77 °C |
  | 1536 MHz | −971 mA | 3561 mV | 90 °C |
  | 1728 MHz (1.225 V) | −1188 mA | 3430 mV | 88 °C |

  The cores reach 80–90 °C in seconds (leakage, throttling). The script stops below 3.45 V, so it stopped there. Posted on #37.
- **Build 18** (`7bf0bce7…`): `vendor.prop` sets **`debug.cityman.a57_max=1536000`** from the boot on (no 1.225 V corner).
  - 21:52:10–21:58:38 delta write, A57s offline during the read-back; read back OK.
  - 21:58:50 `reboot.sh`, `boot_completed` 22:00:56: 55 %, 46 °C. `scaling_max_freq` read 633600 at first (the boot's thermal limit) and 1536000 once the cores cooled.
- **22:02 `fps-bench.sh b18`, no reset:**

  | Scenario | fps | Janky | Battery mean | Lowest voltage | Mean GPU |
  |---|---|---|---|---|---|
  | Settings | 58.3 | 6.3 % | −926 mA | 3433 mV | 533 MHz |
  | Drawer | 53.8 | 9.7 % | −685 mA | 3476 mV | 419 MHz |
  | Shade | 52.5 | 14.9 % | −588 mA | 3403 mV | 289 MHz |
  | Recents | 58.5 | 6.6 % | −537 mA | 3556 mV | 218 MHz |

  0 pp-done timeouts in every scenario. The battery current is the load less the firmware's 500 mA USB input; the most drawn was −1585 mA.
- **A/B runs (`ab.sh`, 2 rounds each, Settings + drawer):**
  - **Damage region** (`debug.mesa.fd.damage` 0/1): no difference beyond the noise, in either fps or current (±50 mA). It stays on.
  - **Sysmem against GMEM** (`debug.mesa.fd.mesa.debug sysmem`): sysmem draws **~200 mA more** in Settings (−1277/−1307 against −1075/−1101 mA) for the same fps. GMEM stays.
  - **GPU capped at 388 MHz** (`debug.cityman.gpu_max`): Settings at **58.8/58.7 fps against 57.0/58.9** uncapped, and **−868/−911 against −952/−1060 mA**; mean GPU clock 350 against 537 MHz. The drawer was within the noise.
    - msm's devfreq (`simple_ondemand`, `upthreshold` 50) jumps to 628 MHz whenever a window is more than 50 % busy, which is more clock than a 60 Hz scroll needs.
- **Brightness:** Android's setting 102 puts **211/255** on the panel. drm_hwcomposer applies the HLG curve because the backlight has no `scale` of "linear".
  - On the dark Settings page, 255 against 1 is only 17 mA (AMOLED, dark theme).
  - `am compat disable 171228096` (the stretch overscroll) is refused: the build is not debuggable (`ro.debuggable=0`).
- **The shade's frames** (`tools/android/framestats.py`, new: the stages of each HWUI frame from `gfxinfo framestats`), SystemUI, 143 frames:
  - Medians: UI thread 8.5 ms, GL issue 7.2, GPU 7.9, total 27.4 ms. p90: UI thread 34.4 ms.
  - 130 frames over 16.7 ms; longest stage: UI thread 54, GL issue 43, GPU 26.
  - SystemUI's UI thread and Skia's GL issue cost (CPU) bound it.
- **Build 19:** `init.cityman.rc` sets msm's devfreq `upthreshold`/`downdifferential` from `debug.cityman.gpu_up`/`gpu_down`. Android does not mount debugfs, so init mounts it (mode 0700) only for the write.
  - The `gpu_max` comment is fixed: for devfreq, 9999999 Hz means the lowest rate; 999999999 lifts the cap.
- **Build 20** = build 19 + **`android/patches/frameworks/base/0001-hwui-stretch-as-scale-by-a-property.patch`**, the 830's patch.
  - `debug.hwui.stretch_as_scale=true` makes the overscroll stretch a plain matrix: no offscreen layer and no shader pass over the screen.
  - Default off.
- 22:24:45 `adb reboot bootloader` → shell 22:25:46: 51 %, 44 °C. This boot the firmware set the charger to a 300 mA input, 2000 mA FCC and 4350 mV (#34: it picks them at reset). `chg-watch` holds 500 mA until ≤ 40 °C.
- **22:26–22:32 build 20** (`6b7fba23…`), delta write against build 18, read back OK; `super-live.img` = build 20.
- 22:33 charging in the shell (`out/wait-charge.sh`, to 60 %).

## 17–18 Dec 2026, 22:35–00:25: builds 21–23, Android booted without USB (#38)

- **Build 21** (`a0f0f0c0…`): `init.cityman.rc` floors and a boost by property, for measuring what a power HAL would give before writing one: `debug.cityman.a57_min`/`a53_min` (`scaling_min_freq`) and `debug.cityman.topapp_uclamp_min` (`/dev/cpuctl/top-app/cpu.uclamp.min`). 22:37:14–22:43:45 delta write, read back OK.
- **Build 22** (`a2878134…`): `setprop debug.cityman.fw_restart 1` restarts SurfaceFlinger, and zygote with it (`surfaceflinger.rc`). SurfaceFlinger reads its `debug.sf.*` durations only as it starts, and `adb root` would take USB down. 22:47:28–22:53:58 delta write, read back OK; `super-live.img` = build 22.
- Notes from the shell and the tree:
  - schedutil's rate limit is **412 µs** (global `/sys/devices/system/cpu/cpufreq/schedutil/rate_limit_us`; transition latency 275 µs): not a factor.
  - The vendor's Mesa is a meson `--buildtype=release` build.
  - SystemUI, Settings and Launcher3 are preopted (odex/vdex in the image).
  - **No power HAL ships**: no touch or launch boost, no ADPF hint sessions. LineageOS's `power-libperfmgr` is in the tree; the 830 wrote its own small HAL (a speed floor at a touch and while an app starts).
  - SurfaceFlinger composed **no frame with the GPU** in any scenario (`clientCompositionFrames = 0`), so the 830's "earlyGl" duration gains do not apply here.
  - drm_hwcomposer waits for the previous frame's present fence before each commit (`WaitLastFrame`). In command mode that fence signals at the end of the panel transfer, ~15 ms after kickoff.
- 22:33–23:47 charged in the shell, 46 → 70 %. 1200 mA from 23:00, when the battery reached 40 °C: +710 to +740 mA, ~1 % every 2 min.
- 23:47:44 `reboot.sh` did nothing: this shell had booted at 22:25, after I pushed the script, and `/tmp` is RAM. Pushed again; 23:52:10 `reboot.sh`.
- **23:52 LineageOS (build 22) booted, but no USB device appeared on the PC.**
  - Windows listed no `18D1`/`045E` device and no failed one.
  - 23:59 the desk camera (`--exposure -6`, the office dark) showed the lock screen, "70 % • Charging".
  - **Nobody was at the office, so the phone stays like this until someone restarts it.** It is on the charger with the screen on, at the 500 mA the firmware allows.
  - The Linux shell's initramfs re-binds the gadget and alternates the HD3SS460 polarity every 30 s until a host enumerates it; Android's gadget HAL binds once and never retries.
  - Filed **#38**.
- **Build 23** (`363993bc…`, not written yet): **`cityman-usb-heal.sh`**, a vendor service started at `boot_completed`, which mirrors the shell's retry.
  - It acts when a host is on VBUS (SDP/CDP), `sys.usb.config` is not `none`, and the UDC has been neither `configured` nor `suspended` for 30 s. Then it re-binds the UDC; every second re-bind first flips the polarity.
  - It backs off to 120 s and logs to the kernel log.
  - Tests: `setprop debug.cityman.usb_rebind 1` / `2`.
  - The kernel-log copy (`cityman_klog`) now runs for the whole boot, at most 8 MiB.
- `fps-bench.sh` prints `framestats.py`'s stage breakdown for every scenario, and `ab.sh` shows it.
- Next, once the phone is reachable:
  - Read `kmsg-prev.txt` for this boot's USB.
  - Write build 23 and test both rebind switches.
  - Then the A/B runs: stretch, `gpu_up`, floors and uclamp, SurfaceFlinger durations.
- **Build 24** (`4529fb9c…`, not written yet) = build 23 plus a last resort in `cityman-usb-heal.sh`, off unless `persist.debug.cityman.usb_fallback_min` is set.
  - After that many minutes awake with a host on VBUS and no configured link, re-binds included, it reboots into the Linux shell (`sys.powerctl reboot,bootloader`, which is what `adb reboot bootloader` sets; init writes `bootonce-bootloader` to misc).
  - Off by default: a USB 2.0-only host can never enumerate this SuperSpeed-only phone.
- From the 830's tree, checked here and not needed:
  - Its lmkd patch (pidfd EPOLLHUP on 6.9+): our lmkd already sends a kill-wait hangup to `kill_done_handler`.
  - Its userfaultfd GC switch: our Android kernel has `CONFIG_USERFAULTFD=y`.
  - Its schedutil rate-limit fix (no `clock-latency-ns`): ours is 412 µs.
- **Build 25** (`83b5fdf2…`, not written yet): `cityman_usb_heal` starts `on boot`, not at `boot_completed`, so a boot that stalls before `boot_completed` is retried too.
  - From the survey, also checked and nothing to change: MGLRU on, zram 50 % lz4, the touch bus already at 400 kHz.
  - The power HAL waits: a declared HAL that fails to start can hold system_server, and an untested one should not go into an image that nobody can reach.

## 18 Dec 2026, 08:24–: LineageOS reset itself every 2 h 13 min overnight; build 25 written (#38)

- 08:24 adb answered: LineageOS (build 22) had been up since 06:33, with USB. Battery 57 %, charging, 45.7 °C. Nobody had touched the phone.
- `sys.boot.reason` `reboot`; `persist.sys.boot.reason.history` `reboot,72843`, `reboot,64850`, `reboot,56855`. Those are times on the PMIC RTC's clock (it counts from 1970 until Android gets the network time), 7995 s and 7993 s apart.
- Post-boot checks (`out/android-checks.sh`): SystemUI and Launcher3 are `speed`, but Settings is only `verify`. SystemUI was in the `foreground` cpuset at the lock screen. top-app `uclamp.min` 0.
- 08:24:45 `adb reboot bootloader` → shell 08:25:46, `session-up.sh`: 58 %, 3859 mV, 45.2 °C. This boot the firmware set the charger to 300 mA input, 950 mA FCC and 4240 mV.
- **XBOOTLDR `/cityman/resets.log`, with the RTC times converted to local time** (the 08:25:30 entry is RTC 22:06:29):

  | Local time | RTC | 808–80f | What |
  |---|---|---|---|
  | 23:52:45 | 13:33:44 | `21 00 00 00 02 00 00 00` | `reboot.sh` → build 22, the boot without USB |
  | 02:06:01 | 15:47:00 | `21 00 00 00 02 00 00 00` | by itself, 2 h 13 min 16 s later |
  | 04:19:16 | 18:00:15 | `21 00 00 00 02 00 00 00` | by itself, 2 h 13 min 15 s later |
  | 06:32:31 | 20:13:30 | `21 00 00 00 02 00 00 00` | by itself, 2 h 13 min 15 s later; USB came up |
  | 08:25:30 | 22:06:29 | `21 00 00 00 02 00 00 00` | my `adb reboot bootloader` |

  - Each of these resets is PS_HOLD (POFF1 `0x02`), the same signature as a normal reboot. It is not UVLO (`0x20` in POFF2, #37), and not the PMIC watchdog, which Android feeds (`watchdogd` interval 10 s, margin 20 s, on `pm8916-wdt`) and which leaves `0x04`.
  - That leaves an orderly reboot (by Android or the kernel) or a reset from TrustZone.
  - Every earlier Android run was shorter than 2 h 13 min (the longest was 88 min).
  - The 23:52 boot's kernel log is gone (it rotated out twice).
  - Build 22's kernel-log copy stops at `boot_completed` (77 s), so neither saved log shows the end of its boot.
- XBOOTLDR's Android files match build 25's (sha256), so only `super` changes. 08:28 the A57s offline, then `write_block.py super` (build 25 `83b5fdf2…` as a delta against build 22).
- 08:35:00 the write's read-back matched (`83b5fdf2…`); `super-written.sh`. 08:35:31 `reboot.sh` → adb 08:36:58, `boot_completed` 08:37:33.
  - `cityman_usb_heal` and `cityman_klog` running.
  - Android's own records: `dumpsys dropbox` has only `SYSTEM_BOOT` entries for the night's boots (00:07, 02:20, 04:33 UTC), and no tombstone or crash since 17 Dec 13:50 UTC.
  - `/data/system/shutdown-checkpoints` (Android records who asked for a shutdown) has none for them. The newest is 17 Dec 16:16 UTC, a reboot from SystemUI's power menu.
  - **So the framework did not ask for the night's reboots.** That leaves init, the kernel, or TrustZone.
- 08:37:53, 102 s after the boot: **−945 mA**, 3585 mV, 54 %, cores up to 83 °C, the A57s held at 864 MHz by the thermal trips. Launcher3 was at 37 % CPU and system_server at 25 %.
- **No swap: `SwapTotal 0`.** zram0 exists, but device/mainline's `zram.rc` runs `swapon_all` only on `persist.sys.zram_enabled=1`, and nothing sets that. device/mainline's own generic `vendor.prop` does set it, and the framework only manages zram when the property exists. So LineageOS has run with no swap since its first boot.
- `tools/android/watch.sh`: streams `logcat -b all` to the PC and samples uptime, memory, battery, temperatures and clocks every 60 s, for resets that leave nothing behind (`out/android/`).
- 08:38:56 `setprop debug.cityman.usb_rebind 1`: "cityman-usb: test: re-bind", adb back within 4 s.
- 08:39 `setprop debug.cityman.usb_rebind 2` (flip the polarity and re-bind): **the link never came back.** Windows showed no device from the phone at 08:45:58, 7 min later. The script should have re-bound after 30 s and flipped back after 60 s more.
  - 08:46 camera: LineageOS alive on its home screen.
  - The fallback reboot into the shell was not set, so it did not fire. My mistake: it should have been set before this test.
  - Asked the owner to restart the phone.
- Likely cause: the script took a UDC state of `suspended` for a healthy link with a sleeping host. With the lanes flipped, the controller can drop to the dead D+/D- pair and report a suspend.
  - The fix, for build 26: `suspended` counts only after `configured` since the last bind, and every change of state, host or functions goes to the kernel log.
  - The log of this boot (`/metadata/cityman/kmsg.txt`, the whole boot since build 23) will show which check misjudged it.
- Build 26, in the same build: `persist.sys.zram_enabled=1` in `vendor.prop`, and `/proc/sys/vm/page-cluster 0` (no swap read-ahead, which zram gains nothing from; the 830 measured it, its #65).
- 09:01 the owner restarted the phone. adb 09:02:05, `boot_completed` 09:02:40. Set `persist.debug.cityman.usb_fallback_min 10` (it persists) before anything else.
- 09:02:47 `adb reboot bootloader` → shell 09:03:50, 54 %, 44.5 °C.
- **The failed test's kernel log** (`kmsg-prev.txt`, the whole boot to the owner's restart at 1457 s):
  - 162.0 s "test: re-bind", then 173.5 s "test: POL low, re-bind". Both re-binds printed `dwc3: request … was not queued to ep0out`.
  - 0.09 s after the second unbind, `UDC core: g1: couldn't find an available UDC or it's busy`: adbd had reopened its functionfs, and Android's gadget HAL tried to bind while the unbind was still going on. The script's own bind 1 s later went through.
  - **After that the script logged nothing for 21 minutes:** for every 5 s check it saw a host, the `adb` function and a state it took for a link.
  - healthd's lines show the charger online the whole time (`chg=u`).
  - So the state was `configured` or `suspended`. `configured` is impossible with the lanes flipped and no device on the PC, which leaves `suspended`. Build 26 logs the state, which will confirm it.
- 09:04:27 the A57s offline, `write_block.py super` (build 26 `cca784bf…`, a delta against build 25).
- 09:11:19 the read-back matched (`cca784bf…`); `super-written.sh`. 09:11:33 `reboot.sh` → adb 09:13:05, `boot_completed` 09:13:40.
  - **zram on:** `SwapTotal 1441708 kB`, lz4, `page-cluster 0`.
  - The USB script logged `'not attached'`, then `'configured'`.
- 09:14:00 `usb_rebind 2` again, with the 10-minute fallback set: **no USB, and no fallback either.** At 09:30 the camera showed LineageOS alive on its home screen. The owner restarted the phone.
- **09:36 that restart came up with no USB at all**, before any test: the 23:52 failure again. That is about one Android boot in three (23:52 and 09:36; fine at 06:32, 08:37, 09:02, 09:13). No fallback after 15 minutes.
  - The owner restarted it again at 10:02, with USB this time. 10:03:11 `adb reboot bootloader` → shell 10:04:10, 57 %.
- **The 09:36 boot's kernel log** (`kmsg-prev.txt`, the whole boot to 1388 s):
  - 31.3 s init starts `cityman_usb_heal` (pid 687).
  - 35.3 s the gadget HAL starts (`sys.usb.configfs=2`: the HAL binds the UDC, not init).
  - 36.9 s the script logs `'not attached', host 1, adb`.
  - 37.5 s `usbd` starts adbd and calls the HAL. 39.4 s `UDC core: g1: couldn't find an available UDC or it's busy`, then 40.2 s `dwc3: request … was not queued to ep0out` (a disconnect or an unbind).
  - **After that the script logged nothing for 23 minutes**: no re-bind and no fallback, yet init only stopped it at shutdown. With that state, host and functions every pass is "bad", so after 30 s it must re-bind and log. So it was blocked in something it reads or writes.
  - No suspend (healthd's line every 60 s), and no hung-task report.
  - The good 10:02 boot has the same "busy" line at 37.0 s (the HAL binds twice, the second bind fails, harmless), but no disconnect after it, and `'configured'` at 40.8 s.
  - So both failing tests and both failing boots end the same way: after an unbind or disconnect, the link never comes back and the script stops acting.
  - The `usb` power supply that the script reads is our FG driver's (plain SMBCHG register reads), and healthd kept reading it, so those reads are not the block.
- **Build 27** (`cityman-usb-heal.sh`): a watcher beside the loop that reads no USB file. The loop leaves a heartbeat in `/dev` every pass.
  - When the loop has not beaten for 60 s, the watcher logs the wchan and kernel stack of the loop and all its descendants, once.
  - The fallback moved into the watcher: a host on VBUS with no good link for N minutes reboots into the shell even when the loop is stuck.
  - Tested off the phone with `tools/android/usb-heal-test.sh` (WSL, root): stand-ins for `getprop`/`setprop`/`kmsg`, and the UDC state as a FIFO, so the loop blocks as it did on the phone. The watcher logged `cat …/state: wait_for_partner` / `fifo_open`, then fell back after the minute set. With `MODE=link` (a state that only says `not attached`): re-bind at 30 s, fallback at 60 s.
- 10:19:24 the A57s offline, `write_block.py super` (build 27 `74ab5b55…`, a delta against build 26). 10:26:04 the read-back matched; `super-written.sh`. 63 % after charging in the shell.
- 10:26:15 `reboot.sh` → `boot_completed` 10:30:06 (the kernel up at ~10:28:56).
  - The script's watcher was running, and its heartbeat in `/dev`. `'configured'` 40 s into the boot.
  - `tools/android/watch.sh` running from 10:30 for the 2 h 13 min question (#39): a reset would come at ~12:42.
- **A/B, the overscroll stretch as a plain scale** (`debug.hwui.stretch_as_scale` 0 vs 1, Settings, 2 rounds each, 10:33–10:35):

  | | Stock stretch (A1, A2) | As a scale (B1, B2) |
  |---|---|---|
  | fps while animating | 57.2, 57.4 | 57.6, 56.8 |
  | current, mean | −1008, −1043 mA | −748, −706 mA |
  | lowest voltage | 3440, 3410 mV | 3596, 3633 mV |
  | GPU, mean | 498, 527 MHz | 307, 302 MHz |
  | frame time p50 / p90 | 26 / 34, 26 / 36 ms | 22 / 31, 22 / 32 ms |
  | janky (hwui) | 6.7, 6.5 % | 6.9, 7.2 % |
  | framestats median: issue / gpu | 13.9 / 9.3, 14.4 / 9.3 ms | 14.0 / 5.9, 14.3 / 5.9 ms |

  - The same fps for about 300 mA less, and 190 mV more headroom above the battery's undervoltage (#37). **It becomes the default** (`vendor.prop`, `debug.hwui.stretch_as_scale=true`, from build 28).
  - The longest stage of almost every frame is **issue**: the RenderThread's GL calls into Mesa, 14 ms at the median. The CPU is the limit, not the GPU.
- **A/B, the GPU governor's up-threshold** (`debug.cityman.gpu_up` 50 vs 80, stretch as a scale on both sides, Settings and the drawer, 2 rounds, 10:35–10:38):
  - 80 did take effect: mean GPU 300/307 → 183/190 MHz in Settings, 317/310 → 254/233 in the drawer.
  - But frames got slower: Settings p50/p90 22/30, 23/31 → 25/32, 27/36 ms; the drawer's p90 32, 38 → 48, 53 ms.
  - The current did not drop (Settings −787/−751 vs −819/−708 mA; the drawer within noise).
  - **50 (msm's default) stays.**
- **A/B, top-app `uclamp.min`** (`debug.cityman.topapp_uclamp_min` 0 vs 50, Settings, drawer and shade, 2 rounds, 10:39–10:43). The A53s' capacity is 459 of 1024, so 50 % moves the app's threads to the A57s and holds them at ≥ ~1.25 GHz.

  | | 0 (A1, A2) | 50 (B1, B2) |
  |---|---|---|
  | Settings p50 / p90 | 22 / 32, 22 / 29 ms | 16 / 25, 18 / 25 ms |
  | Settings, issue (median) | 13.3, 14.0 ms | 6.4, 8.3 ms |
  | Settings, current | −796, −850 mA | −857, −897 mA |
  | drawer p50 / p90 | 22 / 40, 25 / 42 ms | 24 / 42, 24 / 36 ms |
  | shade fps | 53.2, 51.4 | 50.6, 49.3 |
  | shade, current | −723, −814 mA | −844, −899 mA |

  - A permanent boost halves the RenderThread's issue stage in Settings, but changes nothing in the drawer and makes the shade a little worse, for 50 to 100 mA more. **Off stays the default.**
  - A boost on touch (a power HAL, as the 830 has) is the way to get the Settings gain without the cost.
- **Apps are never compiled on this phone.** 116 of 125 packages were `verify` (interpreted and JIT), Settings among them. LineageOS speed-compiles only SystemUI and Launcher3QuickStep; the rest is left to ART's background dexopt job, which runs during idle maintenance (screen off and charging). With "stay awake while charging" on (#36), this phone never reaches idle.
  - 10:44:18 `cmd package bg-dexopt-job` (13 s): `speed-profile` for the 4 apps that had profiles (Settings, SettingsIntelligence, the phone app, the settings provider). The rest have none until they are used.
- **Baseline, build 27** (stretch as a scale, Settings compiled; `fps-bench.sh b27-base`, 10:45, 56 %):

  | | fps | janky | p50 / p90 | current | lowest |
  |---|---|---|---|---|---|
  | settings | 57.7 | 7.0 % | 22 / 31 ms | −714 mA | 3534 mV |
  | drawer | 59.2 | 12.0 % | 18 / 34 ms | −620 mA | 3549 mV |
  | shade | 53.0 | 27.6 % | 38 / 73 ms | −784 mA | 3478 mV |
  | recents | 59.1 | 7.0 % | 14 / 25 ms | −703 mA | **3322 mV** |

  - Against build 18 (17 Dec 22:02):
    - the drawer went from 53.8 to 59.2 fps;
    - Settings frames over 16.7 ms fell from 117 to 82, and the issue median from 14 to 10.6 ms;
    - the shade stayed at 52.5 → 53.0. Its limit is SystemUI's main thread (ui median 15.6 ms).
  - **Recents drew a −2078 mA burst, and the battery fell to 3322 mV at 55 %,** close to the undervoltage reset (#37). No heavy runs until it is charged.
- **The #39 run was stopped** (owner, ~11:00): Android build 27 ran 37 min (booted 10:28:56) without a reset; the overnight 2 h 13 min test moves to tonight, with build 28.
- **A power HAL of our own, build 28** (`android/device/microsoft/cityman/power/`, after the 830's, see `Power.h`). It lifts the CPUs at a touch (Boost `INTERACTION`, held `debug.cityman.boost_ms`, 600 ms, after the last) and while an app starts (Mode `LAUNCH`, until its first frame + 250 ms, 3 s at most), never with the screen off or in battery saver. A lift is read from properties when it starts, so adb's shell can A/B it without a build: `debug.cityman.boost_uclamp` (top-app `cpu.uclamp.min`, %), `boost_a53_khz` and `boost_a57_khz` (`scaling_min_freq` floors); unset or 0 leaves a knob alone, and the end of a lift writes back the rest values (`topapp_uclamp_min`, `a53_min`, `a57_min`, or 0 and the lowest speed). Unset by default until the A/B settles them. No hint sessions. `TARGET_POWER_HAL := cityman` drops device/mainline's example APEX (`com.android.hardware.power`, which answered every call and did nothing).
  - Build 28 (13:39, a full Soong analysis for the new module; super sha256 `0eb8e95048c6e3a1…`): the HAL, `debug.hwui.stretch_as_scale=true`.
  - 11:06:27 `adb reboot bootloader` (54 %, 3867 mV) → shell at 11:07:28; `session-up.sh` (54 %, 43.5 °C); resets.log: no new reset. A57s offline, `write_block.py super … --base super-live.img`.
- 11:14:32 **super written: build 28** (42 ranges, 95 MiB; read back `0eb8e950…`, OK); `super-written.sh`. Charging in the shell: chg-watch held 500 mA (break-even) until the battery cooled from 45.5 to 40.0 °C (11:29; the owner raised the phone onto an SSD heatsink), then 1200 mA, +730 mA.
- **The kernel has no energy model** (`# CONFIG_ENERGY_MODEL is not set`, no `/proc/sys/kernel/sched_energy_aware`): the scheduler is not energy-aware, and a light task wakes on any idle CPU it fits, the A57s included. Prepared (not on the phone yet):
  - `tools/linux/android.config`: `CONFIG_ENERGY_MODEL=y`. Android's kernel build (`ANDROID=1`, 11:28, 5 min): `vmlinuz.efi` `ad2d1f1a…`. It adds `em_pd` to `struct device`, so its modules are not interchangeable with the old kernel's: kernel and modules (super) go out together.
  - `cityman-cpufreq.dtsi`: `dynamic-power-coefficient` 140 (A53) and 530 (A57), Juno r0's (*Pre-arrival*), from which cpufreq-dt registers the model with the OPPs' voltages. The DT Android gets is EFIESP's (`kexec_file_load` hands on the running DT), so it needs an EFIESP write: `repack-efiesp.sh` with `SRC_DIR=out/android-kernel`, DTB only, base `efiesp-cityman-k98.bin` (`bf83e34c…` = live): `dumps/wpinternals/efiesp-cityman-eas.bin` **`4d098203…`**, DTB `3a39022b…`, 157 other entries byte-identical, `SbcpFlightPolicy.p7b` present. The shell kernel (#98, no energy model) does not read the property.
  - `init.cityman.rc`: `debug.cityman.eas` writes `sched_energy_aware`, for an A/B.
- 11:52:15 65 % (4220 mV, 40.0 °C), A57s online, `reboot.sh` → LineageOS build 28, adb at 11:54:19, boot completed 11:54:53. **The power HAL runs** (`android.hardware.power-service.cityman`, pid 636): by boot completion it had been told 5 touches and 1 app start; init handed it `policy0/4 scaling_min_freq` and top-app's `cpu.uclamp.min` (system 0664). With `boost_uclamp 50` and `boost_a57_khz 1248000` a swipe lifted the files to 50.00 and 1248000 (read 0.3 s in), and 1.5 s later they were back at 0.00 and 384000.
- **A/B, a touch's lift: top-app `uclamp.min` 0 vs 50** (`ab.sh boost-uc 2 'setprop debug.cityman.boost_uclamp 0' '… 50'`, settings drawer shade, 11:55–11:59, 65 → 61 %):

  | | nothing (A1, A2) | uclamp 50 at a touch (B1, B2) |
  |---|---|---|
  | Settings p50 / p90 | 22 / 29, 22 / 28 ms | **15 / 25, 14 / 26 ms** |
  | Settings, frames over 16.7 ms (framestats, of 120) | 51, 95 | 47, 45 |
  | Settings, issue (median) | 7.0, 14.1 ms | 5.6, 5.6 ms |
  | Settings, current | −830, −659 mA | −701, −756 mA |
  | drawer p50 / p90 | 26 / 42, 25 / 38 ms | 23 / 48, 24 / 40 ms |
  | shade fps; p50 / p90 | 50.7, 49.5; 29 / 73, 27 / 69 ms | 51.2, 50.4; 30 / 73, 27 / 65 ms |

  - The held boost of 10:39 got the same in Settings for 50 to 100 mA; at a touch only it costs nothing measurable. The HAL lifted 83 times, 181 s in all. **Adopted: `debug.cityman.boost_uclamp=50`.**
  - The shade does not move: **SystemUI is in the `foreground` cpu cgroup, also with the shade open** (`/proc/<pid>/cgroup`), so top-app's clamp never reaches it; its main thread was on cpu5, its RenderThread on cpu2 (an A53). For build 29 the HAL gets a `foreground` knob (`debug.cityman.boost_fg_uclamp`).
- **A/B, CPU floors at a touch on top of it** (`boost-fl`: uclamp 50 vs uclamp 50 + `boost_a53_khz` and `boost_a57_khz` 1248000, 12:00–12:05):

  | | uclamp 50 (A1, A2) | + floors 1248 MHz (B1, B2) |
  |---|---|---|
  | Settings p50 / p90; current | 14 / 26, 15 / 25 ms; −753, −792 mA | 16 / 27, 15 / 27 ms; −921, −960 mA |
  | drawer p90, fps; current | 53, 53 ms; 56.3, 57.1; −600, −634 mA | 36, 44 ms; 56.7, 57.5; −870, −669 mA |
  | shade fps, p90; current | 51.2, 47.0; 61, 73 ms; −532, −640 mA | 52.5, 49.9; 81, 69 ms; −643, −890 mA |

  - 150 to 250 mA more for nothing beyond the noise. **No floors.** The battery came out at 59 %, 47.0 °C.
- **Build 29** (12:08, 1:32): the energy-model kernel (`vmlinuz.efi` `ad2d1f1a…`, `Image` `f75ca908…`, 36 modules), `debug.cityman.boost_uclamp=50`, the HAL's `foreground` knob, init's `debug.cityman.eas` and `fg_uclamp_min` switches; super `d893c045…`. Build 28's Android kernel and modules are kept in WSL `~/cityman-kernel-b28` (`9d61bb99…`) for a way back.
  - 12:08:58 `adb reboot bootloader` (59 %, 44.0 °C) → shell 12:09:59, `session-up.sh`.
  - **12:10:12 EFIESP written** (`write_efiesp.py efiesp-cityman-eas.bin --expect-current bf83e34c…`): read back **`4d098203…`**, OK. It is k98's image with the DTB carrying `dynamic-power-coefficient`.
  - 12:10:20 XBOOTLDR (`xbootldr-sync.sh`): `Image f75ca908…`, `cityman.dtb 3a39022b…`, `cmdline.txt c783e639…`, `ramdisk.img 64944289…`, `vmlinuz.efi ad2d1f1a…`, all read back OK.
  - A57s offline, `write_block.py super … --base super-live.img` (build 28).
  - 12:17:09 super written: build 29 (43 ranges, 68 MiB; read back `d893c045…`, OK); `super-written.sh`. 59 %, 45.2 °C.
  - 12:17:20 `reboot.sh` → adb 12:18:50. **Android runs on the energy-model kernel** (`#10 … Fri Dec 18 09:26:17 UTC`): `cpu0: EM: created perf domain`, `cpu4: EM: created perf domain`, `sched_energy_aware` 1. ("starting EAS" prints only with `sched_verbose`.) The HAL has its `foreground` knob (file system 0664) and lifts top-app to 50 by default. The boot left the battery at 57 %, **48.0 °C**.
- **Idle A/B of EAS** (`tools/android/idle-ab.sh`, new: 90 s of the battery's current every 2 s and each core's busy share from `/proc/stat`, after 20 s on the home screen; 2 rounds, alternating):
  - 12:19–12:27, by mistake on the **lock screen** (build 29 booted to the swipe keyguard, and HOME does not dismiss it): EAS on −274, −292 mA, off −287, −255 mA; CPUs 38 to 44 % busy (sum of 8). **On the lock screen SystemUI redraws its `NotificationShade` layer ~13 times a second** (RenderThread 13.4 % of a core, SurfaceFlinger 4.5 %, the composer 3.2 %, `sugov:0` 4.9 %); on the home screen it draws nothing. Filed **#40**.
  - 12:31–12:38 on the home screen (`wm dismiss-keyguard` first): EAS on −115, −115 mA, A57 busy 3.2, 2.8 %; off −118, −120 mA, A57 3.7, 4.1 %. **EAS moves the idle work to the A53s and saves ~4 mA**, the same way in both rounds. It stays on. The lock screen costs ~160 mA over the home screen (#40).
- **SurfaceFlinger's durations** (A/B prepared). By default SF uses phase offsets (1 ms each), which at 60 Hz come to an app window of 16.66 ms and SF waking 15.66 ms before the frame is shown. The `debug.sf.late.*.duration` properties count only with `debug.sf.use_phase_offsets_as_durations=1` (read by the factory as SF starts): with it and late.sf 10.5 ms / late.app 20.5 ms (Pixel's values) and `debug.cityman.fw_restart 1`, SF showed app 20500000 ns, SF 10500000 ns (the early and GL-early ones follow the late ones). Setting them at runtime (`service call SurfaceFlinger 1047`) is refused from adb's shell (root only), so each arm restarts the framework (~45 s); after a restart the swipe keyguard is back (`wm dismiss-keyguard`).
  - 12:42 the battery read 53 %, **49.0 °C** after two framework restarts: too hot for benches. 12:42:08 `adb reboot bootloader` → shell 12:43:11 (54 %, 46.2 °C; the firmware's warm limits, 950 mA and 4.24 V), cooling and charging to 65 %.
- 13:30:20 65 % (42.0 °C) → `reboot.sh` → boot completed 13:32:22 (63 %, 46.0 °C).
- **A/B, SurfaceFlinger's durations: defaults (SF 15.66 ms, app 16.66 ms) vs Pixel's (late.sf 10.5 ms, late.app 20.5 ms)**, in duration mode, a framework restart per arm (`ab.sh sfdur` and `sfdur2`, one round each, the second in reverse order; 13:33–13:42):

  | | defaults (A1, B2) | 10.5 / 20.5 (B1, A2) |
  |---|---|---|
  | Settings p50 / p90 | 15 / 25, 19 / 27 ms | 14 / 24, 13 / 21 ms |
  | Settings, frames over 16.7 ms (framestats, of 120) | 45, 56 | **18, 18** |
  | drawer p50 / p90; fps | 18 / 32, 23 / 42 ms; 57.2, 57.4 | 16 / 34, 16 / 34 ms; **55.9, 55.3** |
  | shade fps; p50 / p90 | 50.1, 50.6; 27 / 69, 26 / 73 ms | **47.0, 49.0**; 27 / 73, 23 / 65 ms |

  - The app's longer window takes most late frames out of Settings, but SF waking only 10.5 ms ahead loses ~2 fps in the drawer and the shade, both rounds. SF composites nothing on the GPU (all layers `DEVICE`, `usesClientComposition=false`): its time is the composer's commit to the command-mode panel, which must land before the TE. **Not adopted**; next: SF at its default and only the app at 20.5 ms (+4 ms of latency).
  - The battery: 58 %, **50.7 °C** at the end; the lowest voltage 3382 mV (shade, −1822 mA). The current during the runs was −950 to −1110 mA in Settings, against −700 to −800 mA in the morning: a fresh boot and framework restarts leave background work running.
- **A/B, only the app's window widened: defaults vs late.app 20.5 ms with SF at its default 15.66 ms** (`ab.sh sfapp 2`, framework restart per arm, 14:14–14:22, 64 → 58 %, 43 → 50.5 °C):

  | | defaults (A1, A2) | app 20.5 ms (B1, B2) |
  |---|---|---|
  | Settings p50 / p90 | 20 / 26, 16 / 25 ms | **13 / 20, 13 / 20 ms** |
  | Settings, late frames (of 120); fps | 61, 26; 56.9, 57.7 | **13, 14; 59.2, 59.0** |
  | drawer p50 / p90; fps | 23 / 34, 18 / 38 ms; 57.9, 57.1 | 15 / 28, 17 / 31 ms; 58.1, 59.6 |
  | shade p50; late frames; fps | 25, 30 ms; 133, 137; 50.1, 51.0 | 21, 18 ms; 99, 91; 49.2, 53.6 |

  - **Adopted** (vendor.prop, build 30): `debug.sf.use_phase_offsets_as_durations=1`, `debug.sf.late.app.duration=20500000`. About 4 ms more from input to screen.
- **Build 30** (14:24, 1:31): the SurfaceFlinger durations above in vendor.prop; super `4107b115…`. 14:22:35 `adb reboot bootloader` (58 %, 50.5 °C) → shell 14:23:36 (48.0 °C); A57s offline; 14:31:27 super written (read back `4107b115…`, OK), `super-written.sh`. 57 %, 46.7 °C: cooling and charging to 65 % before the Mesa A/B.
- 15:04:30 65 % (41 °C) → `reboot.sh` → build 30, boot completed 15:06:29: SF app duration 20500000 ns, SF 15663569 ns, `boost_uclamp` 50, `sched_energy_aware` 1. 63 %, 46.0 °C.
- **A/B, Mesa's `KHR_no_error`** (`debug.mesa.no.error` 0 vs 1, Mesa's Android option lookup: `MESA_NO_ERROR` → `debug.mesa.no.error`, read as a GL context is made; `ab.sh noerr 2`, Settings and the drawer, 15:06–15:09):

  | | off (A1, A2) | on (B1, B2) |
  |---|---|---|
  | Settings p50 / p90; late frames; fps | 13 / 20, 12 / 20 ms; 12, 7; 59.2, 58.4 | 13 / 20, 13 / 21 ms; 14, 18; 58.4, 58.6 |
  | Settings, issue (median) | 5.0, 4.7 ms | 4.9, 5.0 ms |
  | drawer p50 / p90; fps | 15 / 27, 15 / 27 ms; 59.0, 58.4 | 16 / 30, 15 / 26 ms; 55.0, 57.5 |

  - Nothing to gain: with the touch's lift the issue stage is 5 ms (14 ms this morning). **Not adopted.** The off arms are build 30's baseline: **Settings 58.4–59.2 fps, p50 12–13 ms, p90 20 ms; the drawer 58.4–59.0 fps, p50 15 ms, p90 27 ms** (this morning: Settings p50 22 ms, the drawer 18–26 ms).
- **A/B, SystemUI's lift at a touch** (`debug.cityman.boost_fg_uclamp` 0 vs 50, the HAL's `foreground` knob; `ab.sh fgboost 2`, shade only, 15:10–15:12): fps 48.7, 52.4 vs 49.9, 50.7; p50 22, 25 vs 21, 21 ms; late frames 100, 80 vs 85, 83; RenderThread issue 5.3, 4.8 vs 3.8, 3.7 ms, but **the UI thread 8.9, 7.7 vs 9.9, 9.4 ms**; current −521, −518 vs −588, −550 mA. The shade waits on SystemUI's UI thread, which a higher clock does not speed up. **Off stays** (the knob is kept for a later look). Next for the shade: a perfetto trace of that thread.
- **A/B mode checks** (15:13–15:27, `debug.*` props, framework restarts): HWUI's buffer age is fine.
  - Settings search's blinking cursor draws only the search box (`Drawing 364 189 1132 315`). That holds with SF in phase-offset mode (3 BLAST buffers per window) and in build 30's duration mode (4 buffers: app 20.5 + SF 15.66 ms is 3 vsyncs, so 2 acquired).
- **#40 explained and closed.** The lock screen's indication line rotates between "Charging" and "Unlock for all features and data" (`lockscreen_storage_locked`, shown while `STRONG_AUTH_REQUIRED_AFTER_BOOT` holds, until the first unlock after a boot or a framework restart).
  - Each fade runs ~2 s at 60 fps, and HWUI draws the whole window on every frame (`Drawing 0 0 1440 2560`, 65 of 65 frames; Mesa's damage log agrees).
  - After one `wm dismiss-keyguard`, the lock screen is static: 0 frames in 6 s, −90 mA (−277 mA while rotating).
  - Tools: `debug.hwui.show_dirty_regions`, `atrace gfx view`, `debug.mesa.fd.damage.log`, and a screencap diff (nothing saved).
- ART: SystemUI and Launcher3 `speed` (prebuilt), Settings `speed-profile` (bg-dexopt). Nothing to gain from compiling.
- **The shade, traced** (`atrace gfx view input sched freq idle am wm`, 2 pulls, 15:29; analysed per frame from the sched_switch events):
  - The first frames of each pull run SystemUI's UI thread on an **A53** at ~1.4 GHz: 25 and 30 ms (`traversal` 19.7 and 12.8 ms; the first `Record View#draw()` 16.3 ms). It reaches an A57 (1536 MHz) only ~100 ms in.
  - Then 9–21 ms frames: `input` 2–5 ms (the MOVE), `traversal` 5–15 ms. Up to 11.5 ms of a frame is spent asleep in `postAndWait`, while SystemUI's one RenderThread finishes the other window (`draw-VRI[StatusBar]` waited 5.5 ms).
  - No display timeouts in any bench run (`pp done`: 0 in all 12). The 54 since boot all came at the framework restarts.
  - **The GPU starts every pull at 27 MHz:** sampled, 148 MHz ~110 ms after the pull, 628 MHz at ~220 ms; again 303 → 628 MHz ~110 ms after the push. simple_ondemand polls every 50 ms.
- **Build 31 (in progress):** two switches, off until an A/B sets them:
  - The power HAL gets a fifth knob, the GPU's lowest speed (devfreq `min_freq`, Hz), lifted at a touch to `debug.cityman.boost_gpu_hz`. Its rest value is `debug.cityman.gpu_min` (0 is none); the `gpu_max` cap and thermal still win.
  - `debug.cityman.gpu_poll`: the devfreq polling interval (ms; msm's default 50).
- **Build 31** (15:34, 1:39): super `970fa70f…`. 15:34:33 `adb reboot bootloader` (58 %, 43.5 °C) → shell 15:35:35; A57s offline; 15:42:26 super written (read back `970fa70f…`, OK), `super-written.sh`. 56 %, 45.0 °C; charging to 65 %.
- 16:11:35 65 % → `reboot.sh` → build 31, boot completed 16:13:36 (63 %, 46.0 °C). `min_freq` is system's, 0664. A touch with `boost_gpu_hz` 303000000 sets the floor to 303 MHz (the GPU at 388); 1.5 s later it is back to 27 MHz.
- **A/B, the GPU floor at a touch** (`debug.cityman.boost_gpu_hz` 0 vs 303000000; `ab.sh gpufloor 2`, shade and drawer, 16:14–16:17):

  | | off (A1, A2) | 303 MHz (B1, B2) |
  |---|---|---|
  | shade fps; p50 / p90 | 46.9, 48.4; 26 / 77, 21 / 69 ms | 50.1, 47.7; 21 / 61, 21 / 61 ms |
  | shade late frames (the GPU's longest) | 102 (27), 88 (16) | 81 (14), 87 (4) |
  | drawer fps; p90 | 56.5, 58.7; 22, 29 ms | 58.2, 59.9; 18, 20 ms |
  | current, shade / drawer | −817 / −772, −662 / −760 mA | −726 / −634, −706 / −660 mA |

  - Better p90 in both scenarios and fewer GPU-bound late frames, at no extra current. **Adopted** (vendor.prop in the next build).
- **A/B, GPU polling** (`debug.cityman.gpu_poll` 50 vs 20 ms, floor on in both; `ab.sh gpupoll 2`, shade and drawer, 16:17–16:20): shade 49.5, 50.3 vs 47.8, 48.0 fps (p90 69, 65 vs 65, 61 ms); drawer 58.6, 60.5 vs 59.4, 60.7 fps. The current can't be compared (the charger pulsed in both B arms). **50 stays.**
- **The shade's long frames, traced** (16:21, the bench's gestures with the quick settings; GPU floor on):
  - SystemUI's frames over 50 ms: 124, 83, 57 and 53 ms, most of it asleep. The 124 ms one slept 76.8 ms in `traversal` until its RenderThread woke it.
  - That RenderThread frame took 81 ms: `flush layers` (offscreen layers, as the quick settings expand) 53 ms, `eglSwapBuffersWithDamageKHR` 22 ms, **63.5 ms of it running on an A53 at 1.2 GHz**.
  - Over all of its frames, SystemUI's RenderThread runs 6.1 ms per frame on the A53s and 2.9 ms on the A57s; the UI thread 2.0 and 0.9 ms.
  - Both threads stay in the `foreground` cpu and cpuset groups with the shade open or closed. So the HAL's `boost_fg_uclamp` reaches them, and it gets a 3-round A/B with the GPU floor on.
- **A/B, SystemUI's lift at a touch, again** (`boost_fg_uclamp` 0 vs 50, GPU floor on in both; `ab.sh fgboost2 3`, shade only, 16:22–16:25):

  | | 0 (A1–A3) | 50 (B1–B3) |
  |---|---|---|
  | fps | 49.2, 50.6, 50.4 | 52.1, 51.8, 53.1 |
  | p50 / p90 | 21 / 57, 21 / 61, 22 / 61 ms | 17 / 57, 19 / 57, 16 / 57 ms |
  | late frames | 85, 79, 80 | 64, 66, 76 |
  | RenderThread issue (median) | 4.6, 4.4, 5.0 ms | 3.2, 3.3, 3.4 ms |
  | current | −614, −776, −819 mA | −820, −853, −751 mA |

  - Every lifted round beat every unlifted one. The first A/B (2 rounds, GPU starting at 27 MHz) hid it. **Adopted**, ~70 mA more while a finger is down.
  - vendor.prop for build 32: `debug.cityman.boost_fg_uclamp=50`, `debug.cityman.boost_gpu_hz=303000000`. 59 %, 48.2 °C.
- **Build 32** (16:26, 1:36): the two lifts in vendor.prop; super `5cc50214…`. 16:27:49 `adb reboot bootloader` → shell 16:28:48 (60 %, 45.0 °C); A57s offline; 16:35:41 super written (read back `5cc50214…`, OK), `super-written.sh`. 58 %, 45.2 °C; charging to 65 %.
- **Mesa's threaded context on the a4xx (patch `external/mesa` 0002).** Freedreno has Gallium's threaded context in its core (`fd_context_init_tc`), but only a6xx calls it. So on the Adreno 430 every app's RenderThread runs the whole driver itself: the "issue" stage, and 53 ms of one SystemUI frame on an A53. The patch calls it from `fd4_context_create` when `FD_TC=1` (`debug.mesa.fd.tc=1`, read as a context is made). Build 33 = build 32 + the patch, off by default, for an A/B.
- **Build 33** (16:38–16:42, 4:23: Mesa rebuilt whole, 1221 steps; meson's wrap fallback warns that it can't download libarchive, harmlessly): super `7af7f1e8…`, written in the same shell session over build 32 (never booted): 16:49:14 read back `7af7f1e8…`, OK, `super-written.sh`. 59 %, 40.5 °C.
- 17:12:51 65 % → `reboot.sh` → build 33, boot completed 17:14:52 (63 %, 45.5 °C); `boost_fg_uclamp` 50 and `boost_gpu_hz` 303000000 from vendor.prop.
- **The threaded context on the a4xx, first try** (`debug.mesa.fd.tc 1`, Settings restarted):
  - Settings gets the driver thread (`com.andr:gdrv0`) but draws garbled text (bars), no icons, a black search bar, and doesn't scroll. The same with the damage region off (`debug.mesa.fd.damage 0`).
  - Off again, Settings is fine. Screenshots deleted after viewing.
  - Cause, from the code: `threaded_context_create` asserts the driver sets `prefer_real_buffer_in_constbuf0` ("drivers must set this"). Freedreno sets it only for a6xx, so on a4xx the threaded context got the state tracker's user constant buffers.
- **glthread** (`debug.mesa.mesa.glthread true`) makes no worker thread: `_mesa_glthread_init` refuses a driver without `map_unsynchronized_thread_safe` and `allow_mapped_buffers_during_execution`, and freedreno sets neither.
- **Mesa patch 0003, build 34:** `FD_TC=1` also sets `prefer_real_buffer_in_constbuf0` on a4xx. `FD_GLTHREAD=1` (`debug.mesa.fd.glthread`) sets glthread's two caps: a BO's mapping is its own for its life (`fd_bo_map`). Both off by default.
- **Build 34** (17:18–17:22, 4:21): super `983dc587…`. 17:23:04 `adb reboot bootloader` → shell 17:24:03 (64 %, 42.0 °C); A57s offline; 17:30:57 super written (read back `983dc587…`, OK), `super-written.sh`. 65 %, 44.5 °C.
- 17:31:06 → build 34, boot completed 17:33:10.
  - **The threaded context now draws correctly** (`debug.mesa.fd.tc 1`, Settings restarted: text, icons and scrolling fine; `com.andr:gdrv0`).
  - **glthread works too** (`debug.mesa.fd.glthread 1` + `debug.mesa.mesa.glthread true`: `com.androi:gl0`, Settings fine).
  - With the threaded context on and a framework restart, SystemUI and the launcher each get a `gdrv` thread. But **the boot animation never ends**: `service.bootanim.exit` is 1, yet its `BootAnimation` thread keeps running and its window covers the screen. `setprop ctl.stop bootanim` from adb's shell stops it. To solve before the threaded context could be a default.
- **A/B, the threaded context** (`debug.mesa.fd.tc` 0 vs 1, a framework restart per arm with the boot animation stopped by hand; `ab.sh mesatc 2`, Settings, drawer and shade, 17:37–17:46):

  | | off (A1, A2) | on (B1, B2) |
  |---|---|---|
  | Settings fps; p50 / p90; issue (median) | 58.7, 59.1; 13 / 18, 14 / 18 ms; 5.4, 5.6 ms | 58.5, 57.7; 15 / 20, 15 / 22 ms; 5.6, 5.2 ms |
  | Settings current | −966, −903 mA | −1219, −1287 mA |
  | drawer fps; p90 | 55.9, 57.5; 27, 22 ms | 60.1, 58.1; 22, 24 ms |
  | shade fps; p90 | 45.5, 47.0; 81, 77 ms | 46.8, 45.4; 69, 65 ms |

  - The issue stage does not shrink: it is Skia and Mesa's GL frontend, not the gallium driver the threaded context moves away. It costs ~300 mA more in Settings. **Not adopted** (`FD_TC` stays off by default).
  - The battery reached 51.2 °C (58 %). The shade ran slow in both arms (45–47 fps vs 52 at 16:25; its UI thread at 10.5–12 ms median vs 6–9): heat, very likely. To the shell to cool.
- 18:21:01 65 % (39.0 °C) → `reboot.sh` → build 34, boot completed 18:23:00.
- **A/B, glthread** (`debug.mesa.fd.glthread` + `debug.mesa.mesa.glthread` off vs on, a framework restart per arm; `ab.sh glthread 2`, Settings, drawer and shade, 18:24–18:33):

  | | off (A1, A2) | on (B1, B2) |
  |---|---|---|
  | Settings fps; p90; issue (median) | 58.9, 59.4; 16, 18 ms; 4.9, 4.9 ms | 59.8, 58.5; 17, 17 ms; 4.9, 5.2 ms |
  | drawer fps; p90 | 60.1, 58.3; 23, 24 ms | 59.0, 57.7; 26, 25 ms |
  | shade fps; p90 | 50.3, 49.4; 65, 97 ms | 48.4, 50.2; 77, 65 ms |
  | current, Settings | −771, −815 mA | −807, −815 mA |

  - No change: a frame's GL work has to be done by its swap either way, so moving it to another thread doesn't shorten the frame. **Not adopted.** Both Mesa switches stay off, and the patches stay for later tries.
  - Build 34's baseline at 63–59 %: Settings 58.9–59.4 fps (p50 13 ms, p90 16–18 ms, 5–6 late frames); drawer 58.3–60.1 fps; shade 49.4–50.3 fps.
- 18:34 → the shell (60 %, 45.2 °C) → charged to 85 % by ~20:25 (`chg-wait.sh 85`; chg-watch: 1200 mA once ≤40 °C).
- **#39 overnight run, the second try.** 20:26:25 `reboot.sh` → build 34 (super `983dc587…`), boot completed 20:28:27.
  - The keyguard dismissed at once (`wm dismiss-keyguard`; #40), so it idles on the home screen with the screen on ("Stay awake while charging", `stay_on_while_plugged_in` 7). On the PC's charger.
  - PC side: `tools/android/watch.sh 60` (logcat `-b all` and a minute sample to `out/android/`) and `out/reset-watch.sh` (exits when the uptime goes back or adb is gone 5 min).
  - The last run's resets came 2 h 13 min 15 s apart: ~22:41, ~00:54 and ~03:08 if they recur.
- **The memory bus is already at its fastest** (from the 6.12 source): `clk-smd-rpm` votes msm8994's bus clocks (BIMC, the NoCs, OCMEM) `INT_MAX` in the RPM's active and sleep sets at probe, and with no msm8994 interconnect driver nothing ever lowers them. Not an FPS lead; filed as an idle-power issue, #41.
- **The UI at 1080p, scaled by the display engine** (20:28–20:37, Android up since 20:28).
  - `dumpsys SurfaceFlinger`: drm_hwcomposer puts every layer on a display plane ("DEVICE", "Pixel operations ... GPU: 0" since the boot, no failed test commits). The wallpaper is already scaled by its plane.
  - `wm size 1080x1920; wm density 420`: apps draw 1080×1920 buffers, and the planes scale them to 1440×2560, still all "DEVICE".
  - `input` takes logical coordinates (a tap at the 1080p position of the dialer opened it). `tools/android/fps-bench.sh` now scales its gestures to `wm size`'s width.
  - **A/B** (`ab.sh res1080 2`, 1440p vs 1080p, 20:31–20:36, 83 → 81 %, 39.0 → 43.5 °C):

    | | 1440p (A1, A2) | 1080p (B1, B2) |
    |---|---|---|
    | Settings fps; p50 / p90; GPU stage (median) | 59.0, 59.4; 12 / 17, 12 / 18 ms; 5.7, 5.8 ms | 58.3, 58.9; 10 / 15, 10 / 15 ms; 3.6, 3.6 ms |
    | Settings late frames | 3, 6 | 2, 2 |
    | drawer fps; p90; GPU stage; late frames | 59.1, 57.2; 23, 23 ms; 7.8, 8.0 ms; 29, 37 | 57.6, 58.6; 20, 18 ms; 4.9, 4.9 ms; 16, 14 |
    | shade fps; p90 | 49.9, 48.6; 65, 85 ms | 49.0, 47.6; 53, 53 ms |

  - The GPU's part of a frame drops ~38 %, the frames ~2 ms, and the drawer's late frames halve. The shade is held by SystemUI's UI thread (10–12 ms median), so it stays at ~48–50 fps.
  - The desk camera (Settings at 1080p) shows no seam where the two DSI halves meet; it is too far and angled to judge sharpness (1080p on 5.7" is 386 ppi). Frames deleted.
  - **Adopted for build 35** as the device's default: `config_maxUiWidth` 1080 (`overlay/CitymanFrameworksOverlay`; WindowManager scales the density with it, 560 → 420). Back to 1440p: `wm size 1440x2560; wm density 560`.
  - 20:39 `wm size reset; wm density reset`: the overnight run goes on at 1440p.
- **A CPU profile needs root:** the Android kernel has perf events (`armv8_cortex_a53`, `perf_event_paranoid` −1), but simpleperf refuses `-a` when not root, there is no `su`, and adb root would take USB down. Build 35 adds `cityman-prof.sh`: `setprop debug.cityman.prof 1` makes init run simpleperf as root in the debug `su` domain (`allow init su:process transition` on userdebug).
- **Build 35** (super `f22e567b…`, built 20:56, not written yet: the overnight run comes first): `CitymanFrameworksOverlay` (`config_maxUiWidth` 1080) and `cityman-prof.sh` with its init hook.
  - That first build 35 took CRLF line endings from my edit of `device.mk`, `init/Android.bp` and `init.cityman.rc` (Python text mode on Windows; the build rsyncs the working copy; the commit itself is LF). Its vendor `init.cityman.rc` had 184 CRLF lines, so it is discarded. Rebuilt with LF files at 21:12: **super `64f785a0…`** (CRLF 0, the overlay and the hook in).
- **A/B, SystemUI's touch boost at uclamp 100 vs 50** (`debug.cityman.boost_fg_uclamp`, `ab.sh fgu100 3 ... shade`, 21:13–21:16, 78 → 77 %, 37.0 → 42.2 °C): 50: 49.7, 49.2, 48.8 fps, p90 57/61/61 ms; 100: 47.7, 49.1, 53.3 fps, p90 69/65/77 ms; UI thread 9.2–10.2 vs 9.5–10.7 ms median. No gain; 50 stays.
  - The A53s' capacity is 459, so uclamp 50 (512) already puts a boosted thread on an A57, and both runs hit the A57s' 1536 MHz cap (#37). The shade is SystemUI's own CPU work at that clock: next, profile it (build 35's hook), and lift the cap with the new battery.
- `tools/android/prof.sh <label> <scenario> [s]` (PC side of build 35's hook): records every CPU while one fps-bench scenario runs, then reports per thread and the app's UI thread and RenderThreads by function. Mesa's library on the phone has no symbol table, so `prof-sym.sh` makes a copy without debug info (23 MB, build id `6c3e5a54…`, unchanged since build 34), pushed 21:18 to `/data/local/tmp/symfs`.
- 21:20 `settings put system screen_brightness 20` (backlight 211 → 121 of 255) for the night: −56…−65 mA from the battery on the home screen with the 500 mA USB input (−70…−170 before).
- **#39, the first mark passed:** 22:47:47 uptime 8434 s (2 h 20 min), no reset at ~22:41 (the last run reset every 2 h 13 min 15 s). Battery 75 %, −36 mA, 36.5 °C; A53s at 768 MHz, load 0.13. This run differs from the last one: build 34 not 22, and the home screen with the keyguard dismissed (the last run sat at the lock screen, which redraws, #40). The next marks are ~00:54 and ~03:08.
- **#39 parked (owner, 19 Dec 00:08):** build 34 ran 3 h 39 min on the home screen with no reset (00:06:47, uptime 13174 s, 72 %, 36.7 °C), past the last run's 2 h 13 min mark. Watchers stopped; the hunt is parked in favour of performance work. Untested: the lock screen (the last run's state) for that long.
- 00:08:31 `adb reboot bootloader` → the Linux shell (up 00:09:31), `session-up.sh`: 72 %, 37.0 °C. XBOOTLDR `resets.log` ends at the planned reboot, 3 h 42 min after the boot before it: no reset in between.
- 00:09:57 `write_block.py super` build 35 (`64f785a0…`, delta against build 34's `super-live.img`), log `out/write-b35.log`.
  - 00:16:01 OK: 44 changed ranges, 66 MiB; read back `64f785a0…` = the image. `super-written.sh`: `~/super-live.img` is build 35.
- 00:47 the charge target lowered to 90 % (the cell at its 4.35 V float, the current tapering); stopped at 89 % (01:06).
- 01:07:01 `reboot.sh` → LineageOS **build 35**, adb 01:08:26, boot completed 01:09:04.
  - `wm size`: physical 1440x2560, **override 1080x1920**, density 420: the overlay works.
  - `wm size 1440x2560` still gives 1080x1920: WindowManager applies `config_maxUiWidth` on top of any forced size (`DisplayContent.updateBaseDisplayMetrics`), so the overlay's comment and CLAUDE.md no longer claim a one-command way back to 1440p.
  - The boot heats it: A57s 76–84 °C, battery 41 °C at 01:10; 61–68 °C and 40 °C at 01:11.
- **Wi-Fi in Android (owner: "I think Wi-Fi is broken in Android"):** the stack is there (the mainline common tree's `com.android.hardware.wpa_supplicant` APEX, `android.hardware.wifi.xml`, NL80211), `wifi_on` is 1, but **there is no `wlan0`**, so `cmd wifi status` says disabled.
  - `ath10k_pci`, `ath10k_core`, `mac80211`, `cfg80211` and the PCIe PHY module are loaded. `dmesg`: PHY ready 11.156 s, "PCIe Gen.1 x1 link up" 11.356 s, the root port `17cb:0300` at 11.358, but **no endpoint on bus `0001:01`** (in the shell `168c:003e` appears there), so ath10k never binds.
  - The difference from the shell, where it works: `hci_uart` loads right after `ath10k_pci` and starts the same QCA6174's Bluetooth half at 10.947 s ("setting up ROME/QCA6390", BT_EN), 0.2 s before WLAN_EN (11.148 s) and the link; the bus scan runs 1–2 ms after link-up. Next: in the Linux shell, Bluetooth first then the PCIe PHY, and a PCI rescan, to tell a Bluetooth/power-up interaction from a too-early scan.
- **A/B, the A57 cap 1536 vs 1958.4 MHz** (`debug.cityman.a57_max` 1536000 vs 9999999, `ab.sh a57top 2 ... shade settings drawer`, 01:11–01:16, 87 %, 40–44 °C; the cap back at 1536000 after):

  | | 1536 MHz (A1, A2) | 1958 MHz (B1, B2) |
  |---|---|---|
  | shade fps; ui median; A57 mean | 46.4, 47.8; 9.4, 9.9 ms; 1115, 1140 MHz | 49.9, 49.0; 10.0, 9.4 ms; 1334, 1249 MHz |
  | Settings fps | 58.7, 58.4 | 58.0, 57.8 |
  | drawer fps | 59.1, 58.9 | 59.8, 56.8 |
  | lowest battery voltage; most drawn | 3821–3919 mV; 1130 mA | 3757–3881 mV; 1326 mA |

  About +2 fps in the shade, inside its usual spread (47–53), and nothing elsewhere. The A57s average only 1.1–1.3 GHz in the shade either way (schedutil with the touch boost's uclamp 50 floor), so the cap is not what holds it back. No reset at 87 % (lowest 3757 mV at 1.33 A). Not a reason to lift the cap.
- **CPU profile of the shade** (`prof.sh shade1 shade 20`, 01:16, build 35; `out/prof/shade1-1219-011620.txt`): SystemUI's own CPU time splits UI thread 44 %, RenderThread 24 %, **HeapTaskDaemon (the GC) 22 %**.
  - The UI thread by library: SystemUI.odex 36 % (Compose runtime, coroutines), libart 17 % (allocation, some nterp for uncompiled framework code, exception unwinding: `StackVisitor::WalkStack`, `QuickExceptionHandler`), kernel 14 %, boot-framework 12 %, boot 7 %. No single hotspot. SystemUI is compiled `speed` (prebuilt); Settings `speed-profile`.
  - The GC is ART's userfaultfd mark-compact (`ro.dalvik.vm.enable_uffd_gc` true): `MarkRoots` 32 %, `CompactPage` 20 %, `move_pages` 9 %.
  - The heap settings are the 2 GB template's (`phone-xhdpi-2048-dalvik-heap.mk`: `heapminfree` 512k, `heapmaxfree` 8m, `heaptargetutilization` 0.75) on a 3 GB phone (MemTotal 2.88 GB, 1.7 GB available).
  - RenderThread: kernel 37 %, about 10 % of it zeroing and cache-cleaning new pages (`__pi_clear_page`, `dcache_clean_poc`, `shmem_get_folio_gfp`, memcg charging): new GPU buffers every frame, a later lead.
- **A/B, the heap settings of a 4 GB phone** (`dalvik.vm.heapminfree` 512k → 8m, `heapmaxfree` 8m → 16m, `heaptargetutilization` 0.75 → 0.6: `phone-xhdpi-4096-dalvik-heap.mk`; setprop works from adb's shell with SELinux permissive, then a framework restart per arm; `ab.sh heap4g 3 ... shade`, 01:19–01:28, 84 → ~75 %):
  - 2 GB settings: 45.5, 47.0, 45.5 fps, UI median 10.8, 11.1, 14.6 ms. 4 GB settings: 45.8, 43.4, 43.2 fps, UI median 11.1, 11.4, 12.2 ms. No gain; not adopted, the defaults restored. (Lower than the A57 run's ~48: each arm runs 50 s after a framework restart, with the system's start-up work still drawing 700–870 mA.)
- From the 01:16 profile, by cluster (`simpleperf report --cpu`): SystemUI's UI thread 95 % on the A57s (2460 of 2591 samples), RenderThread and the GC 99 %. So the boost places them right; the UI thread's frame time just does not follow the clock (uclamp 100 on 18 Dec, 1958 MHz tonight): its Compose/Kotlin work looks bound by memory latency or waits, not by compute. The shade's ~48 fps is SystemUI's own work; clock, boost and heap settings are ruled out.
- 01:32–01:46 **build 36** (14:04): `init.cityman.rc` rescans the PCI bus after the modules load (Wi-Fi, #12) and gets a root hook for adb's shell (`debug.cityman.root`, `cityman-root.sh`, the debug su domain; PC side `tools/android/root.sh`). super `324f6b3c…`; the XBOOTLDR files unchanged.
  - 01:47:04–01:53:09 `write_block.py super` build 36: 83 MiB changed, read back `324f6b3c…` = the image, OK; `super-written.sh`.
- 01:57–02:04 `reboot.sh` → **build 36**, boot completed 02:04:00.
  - **The root hook works** (`tools/android/root.sh`: root in the su domain from adb's shell, USB stays up).
  - **Still no Wi-Fi endpoint.** The post-fs rescan (13.09 s), another at ~84 s and a remove of the root port + rescan at ~88 s (`tools/android/root/wifi-diag.sh`) all find only the root port. `wlan-en` enabled (3.3 V, 1 user), L12/L28 on.
  - The root port's config space (`root/pcie-state.sh`): Link Status `0x3011` (Gen1 x1, DLL link active), Device Status: correctable error detected, secondary status clear, bus 01–ff. So the link is up at the data link layer, but the endpoint answers no configuration request. qcom-pcie has no unbind (suppress_bind_attrs), so the link can't be retrained from Android.
  - Android's live device tree saved (`out/dt/fdt-android.dtb`, gitignored); its XBOOTLDR DTB `3a39022b…` is the one written together with the shell's EFIESP on 18 Dec 12:10.
  - My 01:30 shell test did not really copy Android's order: `bt-up.sh` loads a dozen crypto modules first, so the PCIe link most likely trained before BT_EN went up. `wifi-bt-race.sh patch` now waits for "setting up ROME" first.
- ~02:05–02:10, Linux shell (#98), clean boots, `session-up.sh` only: the shell finds the endpoint in every arrangement tried. Bluetooth first (`wifi-bt-race.sh patch`: "setting up ROME" 26.44 s, the PCIe PHY 26.57, link 26.78): found. After `display-up.sh` (display and GPU up): found at 32 s. The shell's root port then: Device Status `0x0000`, Link Control `0x0040` (common clock, set once the endpoint is found). PCI/PCIe kernel options identical in both kernels (only `ATH10K_LEDS` differs among the Wi-Fi ones); the command lines differ in nothing PCIe-related.
- **Wi-Fi in Android, the bisection (#12), 02:10–02:42.** Test kernels started with `kexec` from the shell (Alpine `kexec-tools` in `/tmp/alt`), the PMIC watchdog armed at 127 s each time:
  - 02:10:49 `reboot.sh shell`; 02:12:13 `kexec-linux.sh go` (#98 → #98): the PHY at 21.7 s, endpoint found.
  - `out/android-kernel/initramfs-shell.cpio` (2,062,336 B, gitignored): the shell's initramfs as a standalone cpio (busybox, `init`, `cityman-kexec`, built in Docker like `build-day1-efi.sh` step 1), to run Android's kernel (#10, `f75ca908…`) with the shell's userspace.
  - 02:14:25 `reboot.sh shell`; 02:15:32 kexec of Android's kernel with that cpio (`out/kexec-akernel.sh`), up at 9.7 s; Android's own PHY module at 15.7 s: **endpoint found**. So not the kernel build.
  - Android's last kernel log (`/metadata/cityman/kmsg.txt`, MAC-masked copy in `out/android-logs/kmsg-b36.txt`): before the PHY (11.144 s) come fg 9.15, haptics 9.47, OCMEM 9.61, the DRM stack, msm 10.12 (GPU bind, TrustZone's page-table pool at 10.86) and the panel 10.65. Link up 11.358, no endpoint.
  - 02:18–02:20: two reboots refused by `reboot.sh` (missing from the fresh `/tmp`, then no battery driver: the shell's modules don't load into kernel #10; Android's `qcom_pmi8994_fg.ko` does), then the shell (#98).
  - 02:21 Android's module order in the shell (`out/wifi-after-display.sh`: DRM stack, OCMEM, msm, panel, then the PHY at once): panel 29.05 s, link up 29.60, **endpoint found**. Not the display or GPU.
  - 02:21 XBOOTLDR `/cityman/android/ramdisk.img` renamed to `ramdisk.img.b36`, the shell cpio (`6598eb5f…`) put in its place (`out/xbl-ramdisk.sh swap`): the LineageOS entry then boots Android's kernel, from Android's own boot path and command line, with the shell's userspace.
  - 02:22:17 `reboot.sh` (that path): the PHY at 10.38 s, link up 10.60, **no endpoint**, nor at rescans at 28.5 and 39.9 s. Reproduced without Android's userspace: it is timing.
  - 02:25:49 the same path, the PHY at 20.15 s: **found**. The deferred-probe timeout fired at 15.84 s in that boot. rpmpd is the only `sync_state` supplier; 02:30:02 the same path with rpmpd already synced (`state_synced` 1 at 8.86 s), the PHY at 8.88 s: no endpoint, so not rpmpd.
  - 02:31:34 `reboot.sh shell`; an early-PHY test and a first kexec test did not run (my script's empty pre-command made `; ;`, a shell syntax error).
  - 02:37:06 kexec (#10) from a kernel up ~150 s that never powered the chip, the PHY at 12.97 s: **found**.
  - 02:38:26 kexec from that kernel, with the chip powered (and bound) until the jump, the PHY at 13.32 s: **no endpoint**. A secondary bus reset from the root port (Bridge Control `0x0042` for 20 ms) and a rescan: still none.
  - 02:40:43 kexec from that kernel (chip powered, stuck) with the PHY at 25.05 s: **found**.
  - ~02:42 `xbl-ramdisk.sh restore`: `ramdisk.img` `64944289…` (build 36's) again.
  - **Cause:** the QCA6174 must have been off (WLAN_EN low) for more than ~13 s before it is powered (12.6 s too short, 24.3 s enough); powered sooner, it trains the PCIe link but never answers a configuration request, until it is off that long again. WLAN_EN stays high through a reset and the firmware: the first kernel's `regulator-fixed` drives it low ~0.7 s into its boot. Android's path (the shell kernel kexecs Android's ~3 s in, which loads the PHY at ~11 s) gave it ~14 s; every shell test loaded it later.
  - **Fix (build 37):** the PHY module leaves `modules.load`; `cityman-wlan.sh` (a vendor service started at post-fs) loads it at 30 s of uptime (`debug.cityman.wlan_at`) and logs the outcome to the kernel log (`cityman-wlan:`); the post-fs rescan is gone. Zygote starts at 26.4 s, so `wlan0` still comes before the Wi-Fi service. The shell's `wifi-up.sh` waits for 30 s of uptime too.
- 02:43–02:56 **build 37** (#12): the Wi-Fi power-up delay above; super `0614061d…`, the XBOOTLDR files unchanged.
  - ~02:58–03:03 `write_block.py super` build 37: 44 changed ranges, 66 MiB, read back `0614061d…` = the image, OK; `super-written.sh`. Battery 84–86 %, 36.5 °C, the A57s offline during the write.
- 03:03:43 `reboot.sh` → **build 37**: adb 03:05:11, boot completed 03:05:46.
  - **Wi-Fi works in Android.** `cityman-wlan:` the PHY at ~32 s, `ath10k_pci` qca6174 hw3.2 with `firmware-6.bin` (WLAN.RM.4.4.1-00309) and `board.bin`, **`wlan0` after 2 s** (34.3 s). `cmd wifi status`: enabled.
  - A scan: 39 networks (2.4 and 5 GHz).
  - Android joined a network already saved on the phone by itself at 78.7 s: 802.11ac, link 866 Mbit/s (Rx 780–866), RSSI −40 dBm, IPv4 address, default route.
  - Ping 8.8.8.8 4/4 (26 ms); DNS works; ConnectivityService: VALIDATED.
  - `curl` 50 MB from a public speed test server: 1.40 s = **35.6 MB/s ≈ 285 Mbit/s**.
  - `tools/android/root/wlan-log.sh` (root hook) prints the power-up's kernel messages, MACs masked.
- **Bluetooth in Android (#12), build 37, 03:07–03:20:** stuck in `BLE_TURNING_ON` since the boot (the setting is on). The kernel side was fine: `hci_uart`/`btqca` set the controller up at 12.7 s (rampatch and NVM). Android's HAL is AOSP's default (`android.hardware.bluetooth-service.default`): it opens hci0 through the HCI user channel once hci0 is in the management interface's index list, and waits for that indefinitely (`waitHciDev`). With the NVM's placeholder BD address the kernel keeps hci0 *unconfigured*, which that list leaves out: the HAL waited in `poll` forever. (`CONFIG_RFKILL` is off, so its rfkill unblock fails; harmless.) Logcat's main buffer (256 KiB) had rotated past the HAL's start, mostly `WifiThroughputPredictor` lines.
  - 03:10 `hcitest hci0 setaddr` (a random test address, not printed) through the root hook (`tools/android/root/bt-setaddr-test.sh`): the kernel set the controller up again (390 s), the HAL opened hci0, and the stack then **aborted at every enable**: `hci_layer.cc:256 Waiting for LE_ADV_FILTER(0xfd57), got Unknown OpCode(0x0157)`. The controller advertises Android's LE vendor capabilities, but its Command Complete for the vendor command LE_ADV_FILTER carries the opcode without its vendor group bits.
  - 03:12 `setprop bluetooth.core.le.vendor_capabilities.enabled false` (the stack then skips the vendor capabilities) and `cmd bluetooth_manager enable`: **Bluetooth ON**; Bluetooth settings' scan: discovering, 9 devices.
  - For build 38: the property in `vendor.prop`, and `cityman-btaddr` (vendor binary, started at post-fs): sets hci0's public address through MGMT Set Public Address, derived from a salted hash of the eMMC's CID (stable across boots, locally administered, never printed; not the unit's factory address).
- 03:21–03:29 **build 38** (#12): `bluetooth.core.le.vendor_capabilities.enabled=false` in `vendor.prop` and `cityman-btaddr` (above); super `0e0cb04a…`, the XBOOTLDR files unchanged.
  - 03:29:40 `adb reboot bootloader` → the shell (battery 76 %, 48.0 °C when Android left: the charger firmware had cut to 950 mA / 4.24 V); the A57s offline, waited to 41.5 °C (03:34).
  - 03:34–03:40 `write_block.py super` build 38: 42 changed ranges, 84 MiB, read back `0e0cb04a…`, OK; `super-written.sh`.
- 03:41:13 `reboot.sh` → **build 38**, boot completed 03:43:17.
  - **Bluetooth ON at boot**, crashed 0 times: `cityman-btaddr: hci0 has its public address` at 15.6 s. Bluetooth settings: discovering, 6 devices.
  - Wi-Fi: `cityman-wlan` PHY at 30.6 s, `wlan0` after 2 s, connected (780 Mbit/s link), ping OK.
- 03:44:17 `adb reboot` from Android **with Wi-Fi up** (the case that failed before build 37: the chip powered until the reset), boot completed 03:46:31. `wlan0` after 5 s (PHY at 30.4 s), connected (585 Mbit/s link). Bluetooth ON; the address's hash (`tools/android/root/bt-state.sh`, 8 hex characters, never the address) equals the previous boot's: stable.
  - Builds 37 and 38's first boots came from a shell that had not powered the chip, so this is the first check of the delay in the failing case. Battery 72 %, 45.7 °C after the Bluetooth scans.
- 03:48:30 `adb reboot bootloader` → the shell (71 %), `session-up` (input limit 1200 mA), the A57s offline: charging while NFC for Android is written.

### NFC for Android (#15): `/dev/pn54x` (19 Dec, 03:50–04:10)

Android's NFC stack speaks NCI from userspace through NXP's HAL, which wants the downstream character device (`/dev/pn54x`: read/write/poll, `PN544_SET_PWR`). This Android's framework matrix takes only the AIDL NFC HAL. NXP's AIDL HAL (`snxxx`) does not recognise the PN547C2 and would treat it as a PN81T. Its HIDL HAL (`pn8x`) knows it, so build 39 wraps pn8x in an AIDL service.
- **`pn54x_i2c`** (`tools/phone/kmod/pn54x_i2c`, built for both kernels; Android loads it instead of `nxp-nci_i2c`, same DT node and compatible, no module alias). VEN, FW_DL and BB_CLK2 as for nxp-nci; the IRQ level-high, masked by the handler and unmasked by each read, so a frame read in two parts (header, payload) works.
- 04:00 the shell (kernel #98), `insmod pn54x_i2c.ko`: `/dev/pn54x`, IRQ 54 (`msmgpio 29 Level`). `tools/phone/pn54xtest` (static): power cycle, CORE_RESET → `40 00 03 00 10 01` (NCI 1.0) after 31 ms, CORE_INIT → status 0; manufacturer 0x04 (NXP), info `05 08 01 22` (firmware 08.01.22). **Live.**
- 04:01 `pn54xtest poll 6`: RF_DISCOVER_MAP and RF_DISCOVER (NFC-A/B/F/V) accepted, no tag held, RF_DEACTIVATE OK; 14 IRQs in all.
- 04:03 `pn54xtest conf`: NXP proprietary extensions on (`2f 02 00` → OK). CORE_GET_CONFIG: **A002 = 0x01, A003 = 0x11 (PLL at 19.2 MHz), A004 = 0x01** (clock request timeout). That is the BB_CLK2 reference. A00D (in NXP's example config) does not exist on this firmware (status 0x09).
- Android's config (`nfc/libnfc-nxp.conf`) gives the HAL exactly those clock values, so it has no reason to change them. It leaves out the example's EEPROM-writing blocks (`NXP_CORE_CONF_EXTN`, `NXP_CORE_RF_FIELD`), so the RF and SWP settings stay as Windows left them. NCI packet logs are off, since they would carry tag IDs.
- 04:10–04:23 **build 39** (#15): `pn54x_i2c` in `modules.load` in place of `nxp-nci_i2c`; `android.hardware.nfc-service.cityman` (`nfc/`: an AIDL INfc V1 service over pn8x's `nfc_nci_nxp`), `libnfc-nxp.conf` and `libnfc-nci.conf`, the NFC, HCE and MIFARE features, `/dev/pn54x` for `nfc` (ueventd) as `nfc_device`, and `/data/vendor/nfc`. The first try stopped on INfc V1's `NfcEvent`, which has no REQUEST/RELEASE_CONTROL: pn8x's are dropped (only eSE/HCI handovers send them). super `4ec4f860…`, XBOOTLDR unchanged.
  - 04:24–04:30 `write_block.py super`: 42 ranges, 85 MiB, read back `4ec4f860…`, OK; `super-written.sh`.
- 04:30:52 `reboot.sh` → build 39, boot completed 04:32:59. `pn54x_i2c` bound (`/dev/pn54x` `nfc nfc`, `nfc_device`), the HAL running as `nfc`, `com.android.nfc` up. **The NFC service stayed at "turning on"**; the HAL's reader thread logged pn8x's 2 s idle timeouts.
  - `tools/android/root/nfc-restart.sh` (the HAL and the service restarted with pn8x's debug logs, no tag near the phone): open OK (CORE_RESET, CORE_INIT, firmware 8.1.22; no firmware library, so pn8x rejects a download: "Wrong FW Version >>> Firmware download not allowed", as intended).
  - **Cause 1:** pn8x's `phNxpNciHal_core_initialized()` sends POST_INIT_CPLT only when given at least one byte of the stack's recovery state; HIDL passed it, the AIDL wrapper passed none. pn8x then took its recovery path and replayed the last response (CORE_SET_CONFIG's) to the stack ("unexpected rsp: gid=0x0, oid=0x2"), and the stack waited forever. Fix: one byte, 0.
  - **Cause 2, a write to the chip:** pn8x took the chip for a **PN80T**: its CORE_INIT_RSP offset 24 assumes a PN553's eight RF interfaces; this one lists six, so offset 24 is the firmware's major number. As a PN553-family chip, `check_config_parameter()` expected A003 = 0x01. Its `set_clock()` drops the PLL bits for every chip (a second `param_clock_src` declared inside the branch) and wrote 0x01. **The PN547's clock setting changed from 0x11 (PLL at 19.2 MHz, Windows') to 0x01**: `tools/android/root/nfc-conf.sh` (HAL stopped, `pn54xtest conf`) read A003 = 0x01.
  - 04:39 **restored**: `tools/android/root/nfc-setclk.sh` (HAL stopped; `pn54xtest setclk`, pn8x's own `set_clock` command with 0x11): A003 0x01 → **0x11**, A004 0x01, read back after a power cycle: 0x11. The HAL stays stopped (`ctl.stop`) until build 40.
  - pn8x also always writes A007 = 0x03 (VEN pull-down), A091 = 0x01 (AID matching) and A0F3 (SWP switch timeout), NXP's standard settings. Their earlier values were not read.
  - Fix, `android/patches/hardware/nxp/nfc/0001`: NXP_NFC_CHIP from `libnfc-nxp.conf` (0x01, the PN547C2) wins over the detection, and `set_clock()` keeps the source bits (writes 0x11 here).
- 04:31–04:43 **build 40** (super `52680d74…`): the pn8x patch and the wrapper passes one recovery-state byte (0) to `core_initialized`. 04:43–04:48 `write_block.py super` (shell; 85 %, 40 °C): 44 ranges, 68 MiB, read back OK.
- 04:49:31 → build 40, boot completed 04:51:57. **The NFC service reaches `mState=on`**; pn8x: "getChipType Product : PN547C2 (NXP_NFC_CHIP)"; its clock check now finds A003 = 0x11 and writes it again (`20 02 09 02 A0 03 01 11 …`, the same value).
  - **RF discovery never starts:** "startRfDiscovery: Wait for NFA_RF_DISCOVERY_xxxx_EVT timeout. Restart NFC service..." at every enable. The service recovers, so the state says `on`, but it isn't polling. NCI log (`nfc-restart.sh`, no tag near): the stack's configs all succeed and it never sends RF_DISCOVER. Cause: under AIDL, `NfcAdaptation::HalPrediscover()` takes an OK from `preDiscover()` as "wait for PRE_DISCOVER_CPLT"; HIDL's stack sent RF_DISCOVER straight away, and pn8x's empty `pre_discover` sends no event. Fix: the wrapper sends PRE_DISCOVER_CPLT itself.
  - **The listen-mode routing table is refused** (RF_SET_LISTEN_MODE_ROUTING → 0x09), and so is LF_T3T_IDENTIFIERS (SET_CONFIG 0x51 → 0x09). 04:58 `pn54xtest route` (HAL stopped, as root): every table holding the **T3T protocol** entry gets 0x09; ISO-DEP and technology A, B and F entries pass. The stack routes T3T to the host because its default host listen mask is A|F. `libnfc-nci.conf`: `HOST_LISTEN_TECH_MASK=0x03` (A|B). HCE-F (FeliCa card emulation) is off on this chip.
- 04:59–05:01 **build 41** (super `37a1662a…`): the wrapper's `preDiscover()` sends PRE_DISCOVER_CPLT; `HOST_LISTEN_TECH_MASK=0x03`. 05:02–05:08 `write_block.py super` (shell; 83 %, 40.5 °C): 44 ranges, 67 MiB, read back OK; `super-written.sh`.
- 05:09:01 → build 41, boot completed 05:11:02. **NFC works in Android (screen on):** `mState=on`. `nfc-restart.sh` (no tag near): the routing table is accepted (`41 01 01 00`), RF_DISCOVER (`21 03 …`: poll A, B, F and V, listen A and B) gets `41 03 01 00`, "NFA_RF_DISCOVERY_STARTED_EVT: status = 0", no timeouts.
  - Toggle: `svc nfc disable` dies for the shell user on this Android ("SecurityException: Package android does not belong to 2000", AOSP's, not ours); `cmd nfc disable-nfc` / `enable-nfc` works: 3 cycles, off → `off`, on → `on`, discovery started each time, 0 timeouts.
  - Not tried yet: a tag or card (needs the owner).
- 05:12 **A reset after screen-off.** During a toggle test, `input keyevent KEYCODE_SLEEP` turned the screen off; USB went at once (#36), and the phone **reset ~80 s later**. The camera showed the shell kernel's console at ~05:14; Android was back at 05:14:58 (`sys.boot.reason` `reboot`). XBOOTLDR `resets.log`: `25 00 00 00 02 00 00 00`, PS_HOLD (not undervoltage, not the PMIC watchdog); no crash report in Android's dropbox. #36's screen-off (17 Dec, kernel #100, no Wi-Fi, BT or NFC drivers) left Android running, and #39's resets come every 2 h 13 min with the screen on. New since then: Wi-Fi over PCIe (build 37), Bluetooth (38) and NFC (39–41), all in suspend for the first time. Next: s2idle in the shell with each loaded (`suspend-test.sh`, its dead man's switch).
- 05:20–05:46 **s2idle in the shell (kernel #98), one driver at a time** (`suspend-test.sh s2idle 15`, PMIC watchdog kept in suspend as the dead man's switch; `out/susp-run.sh` pings meanwhile):
  - nothing extra: rc=0, USB back in 19 s.
  - `pn54x_i2c` + the PN547 RF-polling (`pn54xtest poll 240` running): rc=0, back in 19 s. **NFC is not it.**
  - Bluetooth (`bt-up.sh`, hci0) + Wi-Fi (`wifi-up.sh`, wlan0 up) + NFC: **the phone hung in suspend** and the PMIC watchdog reset it (POFF1 `0x04`); back as a fresh boot after 103 s.
  - Wi-Fi alone: the same hang.
  - **The PCIe link alone** (`PHYONLY=1 wifi-up.sh`: PHY, link, bus scan, endpoint `168c:003e` with no driver): the same hang. So neither ath10k nor Bluetooth is needed.
  - Cause: `gcc-msm8994`'s PCIe GDSCs are `PWRSTS_OFF_ON`, so genpd collapses PCIE_1_GDSC in suspend's noirq phase. pcie-qcom keeps the link and its clocks up when an endpoint is present, and the next access (MSI masking, config space) hangs the bus. Patch 0504 fixed the same trap for USB30. **Patch 0102**: both PCIe GDSCs `PWRSTS_RET_ON`, as gcc-sc7280 and others have.
- 05:31–05:33 **shell kernel #99** = #98 + patch 0102 (Image `db753b17…`), RAM-tested: `boot-shell-once` set on XBOOTLDR, `kexec-linux.sh go` from #98 at 05:33:20, up at 05:33:49, session-up.
  - PCIe link only (`PHYONLY=1`) + s2idle 15: **rc=0, USB back in 19 s** (#98 hung every time).
  - Then ath10k (`wifi-up.sh`, wlan0 up) + Bluetooth (`bt-up.sh`, hci0) + NFC (`pn54x_i2c`, `pn54xtest poll 300`) + s2idle 15: **rc=0, back in 19 s**. After resume, `wifiscan`: 46 BSS (23 at 2.4 GHz, 23 at 5 GHz), ath10k's MSI still counting.
- 05:36–05:43 Android kernel **#11** = #10 + that first 0102 (`PWRSTS_RET_ON`), Image `e5b987ff…` on XBOOTLDR (`xbootldr-sync.sh`, read back), modules unchanged. **Wi-Fi never came up in Android on #11**: link up, then "cityman-wlan: no endpoint on the bus (the chip did not answer)", three boots of three (from the shell twice, from Android once). #10 brought it up in all three earlier boots (builds 39–41).
  - 05:45 the shell (#98) found the endpoint at 30.6 s on the next boot, so the chip was fine.
  - Cause, most likely: with `RET_ON`, pcie-qcom's first deferred probe (~1 s; the PHY module comes at 30 s) turns the GDSC on, and genpd's power-off leaves it on. The controller and PHY are then powered through the chip's WLAN_EN-low window (it needs >13 s off to reset). #99 had only worked because the chip had been off for minutes, with #98's GDSC off.
- **0102 rewritten:** the PCIe GDSCs stay `PWRSTS_OFF_ON` and get `GENPD_FLAG_ACTIVE_WAKEUP`. `qcom_pcie_suspend_noirq()` calls `device_set_awake_path()` when it keeps the link up, and genpd then leaves the domain on through that suspend only. Shell **#100** (Image `46cd7465…`), Android **#12** (Image `61c3eefe…`).
  - 05:53 #100 RAM-tested (`kexec-linux.sh go`): endpoint at boot. PCIe link only + s2idle: rc=0, USB back in 19 s. ath10k + BT + NFC + s2idle: rc=0, 19 s; `wifiscan` after resume: 51 BSS.
  - 05:55 #12 on XBOOTLDR (read back `61c3eefe…`), → Android: **wlan0 3 s after the PHY**, after the same shell Wi-Fi + suspend session that preceded #11's first failure.
- **Screen-off tests in Android (#12, build 41)**, `tools/android/root/screen-off-test.sh` (as root: PM8994 RTC alarm in 60 s, `KEYCODE_SLEEP`, then `KEYCODE_WAKEUP` once the wall clock passes the alarm; log in `/data/local/tmp`). `persist.debug.cityman.usb_fallback_min 3`.
  - 05:58, Wi-Fi on: **the one suspend attempt in 60 s was aborted.** "ath10k_pci 0001:01:00.0: timed out while waiting for suspend completion", then "Some devices failed to suspend, or early wake event detected"; `suspend_stats`: errno -16, step `suspend`, **no failed device**. Android stayed awake with the screen off, USB stayed up, and the screen came back at the alarm.
    - Read in the 6.12 source: -EBUSY with no device name is `pm_wakeup_pending()`, an early wake event, not ath10k's callback. When the WoW enable times out (3 s), `ath10k_wow_op_suspend()` returns 1 and cfg80211 retries with no WoWLAN: a plain stop.
    - Why WoW at all: AOSP's `wpa_supplicant_template.conf` sets `wowlan_triggers=magic_pkt`, so every suspend with Wi-Fi on costs the 3 s timeout before that plain stop (#43).
  - 06:00, Wi-Fi off (`cmd wifi set-wifi-enabled disabled`; ath10k bound, link up; the case that hung #10): adb gone between +25 and +75 s. **At +75 s the camera showed Android's lock screen, back on by the alarm; no reset.** USB did not come back (#36), and the 3-minute fallback had not rebooted it to the shell by 06:05.
- 06:16–15:18 the phone sat in Android with no USB (the camera: alive on its lock screen, 77 % → 71 % with the screen on at the firmware's 500 mA). The 3-minute fallback never fired. The owner restarted it at 15:18 (adb 15:18:48, `boot_completed` 15:19:26).
- **The stranded boot's kernel log** (`tools/android/root/usb-prev.sh` → `/metadata/cityman/kmsg-prev.txt`, copy in `out/android-logs/`, gitignored):
  - 114.5 s, the Wi-Fi-on attempt: aborted (above).
  - 295.8 s, the Wi-Fi-off one, a real s2idle: "dwc3-qcom: port-1 HS-PHY not in L2" and the `gcc_usb30_master_clk` stuck-on WARN (#26) in `dwc3_qcom_suspend`. The QMP PHY came back up as at boot (`pcs_status=a6a6a6a6` both times). 296.7 s: "dwc3: request … was not queued to ep0out", the same line as in every earlier loss (FunctionFS taking its ep0 request back as adbd goes down).
  - **After that the heal script logged nothing for 9.3 h.** It logs every change of state, host or functions, so it read `'configured', host 1, adb` on every pass, called the link good and refreshed its last-good time, and the watcher's fallback never came due.
  - Mainline dwc3 soft-disconnects the gadget at every system suspend (`dwc3_gadget_suspend()`), and the UDC state file keeps saying `configured` while no host enumerates it: the shell's `suspend-test.sh` already warns about this.
- **`cityman-usb-heal.sh` for build 42**, tested off the phone with `tools/android/usb-heal-test.sh` (WSL, new modes):
  - While a USB host is on VBUS it holds a kernel wakelock (`cityman-usb-host` in `/sys/power/wake_lock`), as Qualcomm's dwc3-msm does, so Android does not suspend while plugged into a computer. It lets go within 5 s on a wall charger or unplugged.
  - After a resume (`suspend_stats/success` went up) `configured` counts again only once 8 or more dwc3 interrupts prove the host enumerated the gadget. Until then the link is bad, so the re-binds start after 30 s and the fallback can come due.
  - Harness results: `resume` (a suspend counted at 12 s, no interrupts after it): re-bind at ~45 s, the fallback at 60 s. `resume-ok` (40 interrupts 8 s after it): "the host enumerated", no re-bind, no reboot. `unplug` (DCP at 12 s): "wakelock released". `link` and the stuck-loop FIFO mode: as before.
  - On the phone: awk is in `/system/bin`; the dwc3 IRQ line sums to a few hundred after boot; `/sys/power/wake_lock` exists (radio:wakelock 0660, the service runs as root, SELinux permissive).
  - The screen-off test that proves it live waits until the owner is at the phone. A stranded phone costs the owner a trip to the office.
- **Build 42** (15:29–15:31, 1:28): `cityman-usb-heal.sh` only; super `6f4324a3…`. The ramdisk is unchanged since 17 Dec; the kernel stays Android #12.
  - 15:32:45 `adb reboot bootloader` (66 %, 39.5 °C) → shell 15:33:46, `session-up.sh`; POFF 0x02 (the reboot).
  - 15:34:08 A57s offline, `write_block.py super … --base super-live.img` (build 41): 42 changed ranges, 85 MiB; read back `6f4324a3…`, OK at 15:40:41. `super-written.sh`.
  - Shell kernel #100 to EFIESP: `repack-efiesp.sh efiesp-cityman-eas.bin efiesp-cityman-k100.bin --kernel` (`vmlinuz.efi` `afe884b5…`, Image `46cd7465…`; the DTB `3a39022b…` is the live one). 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present; out `adf58ceb…`.
  - 15:40:53 `write_efiesp.py efiesp-cityman-k100.bin --expect-current 4d098203…` (the full hash; a prefix is refused): read back `adf58ceb…`, OK.
  - 15:41:04 `reboot.sh` → adb 15:42:28, `boot_completed` 15:43:04 (#100 → kexec → Android #12).
  - **The wakelock is held:** "cityman-usb: a host on VBUS: wakelock held, no system suspend" at 28.2 s, wakeup source `cityman-usb-host` active; `'configured'` at 38.9 s.
  - wlan0 2 s after the PHY (30.8 s), BT on, NFC on. Wi-Fi had been left disabled by the 06:00 test: re-enabled, connected.
- **#43 in the shell** (kernel #100 from EFIESP for the first time: 15:45:13 `adb reboot bootloader` → shell 15:46:16, `uname` #100; `session-up.sh`, 65 %, 1200 mA).
  - `fw-push.sh`, Debian's `wpa_supplicant` bundle (`out/wpa` → `/tmp/t/wpa`), new `tools/phone/wow-test.sh`. `wifi-up.sh`: ath10k at 37.9 s, firmware WLAN.RM.4.4.1-00309 with `wowlan` among its features.
  - `wow-test.sh setup`: `wpa_supplicant` with only `ctrl_interface` and `wowlan_triggers=magic_pkt` (AOSP's template), no network: "nl80211: Setting wowlan".
  - 15:47:02 `wow-test.sh debug` (ath10k debug_mask 0x26: WMI, HTC, BOOT), `susp-run.sh 15`: **rc=0, success=1, USB back after 1 s.** ath10k cleared the old wakeup events and patterns, then 57.1036 "wmi tlv wow enable" → 57.1041 **"boot suspend complete"** (0.5 ms), `wiphy_suspend` returned 0 after 25 ms. **So the firmware does WoW, at least with no network joined.** (The HTC debug kept logging after the resume and pushed the suspend out of dmesg; mask 0 right after a test.)
- **The Android failure, re-read in the saved log** (`kmsg-0600-screenoff.txt`, 114.5 s, associated): **"ignoring unsolicited htc ep0 event"**, then "timed out while waiting for suspend completion", "failed to start wow: -110", "deauthenticating … DEAUTH_LEAVING" (cfg80211's fallback), then the abort.
  - The firmware did answer, with a control message ath10k does not know. ath10k's enum stops at SEND_SUSPEND_COMPLETE (6); Qualcomm's `htc.h` has **NACK_SUSPEND = 7**, which ath11k handles (and retries WoW enable 3 times, 200 ms apart).
  - So with a connection, the firmware most likely refused the suspend (frames pending for the host), and ath10k dropped the refusal and waited out 3 s.
- **Patch 0103** (`wifi: ath10k: handle the firmware's suspend NACK and retry WoW enable`), ported from ath11k: NACK_SUSPEND is flagged and completes the wait; WOW_ENABLE is sent again after 200 ms, up to 3 times, then -EBUSY (the caller falls back as before, without the 3 s wait). The warning for any other unsolicited message prints its ID, so the next Android trace says which message it was.
- 15:50 shell kernel build with 0103 (40 s, incremental; `ath10k_core.ko`, `ath10k_pci.ko`). RAM-only: `wow-test.sh stop`, `rmmod ath10k_pci ath10k_core`, the new modules pushed, `wifi-up.sh` again: firmware up at 280 s.
- 15:51:11 the same WoW test, debug mask 0x20: **rc=0, success=2, USB back after 1 s**; "boot suspend complete" 23 ms into `wiphy_suspend` (returned 0), `wiphy_resume` returned 0. Then a scan: 41 BSS. No change to the acknowledged path. A NACK needs a connection (pending frames), so the retry itself waits for an Android test with the owner at the phone.
- **Build 43** (15:53–15:55): Android kernel #13 built with 0103 (`Image` `54f39a9c…`; only the ath10k modules differ, no module signing, MODVERSIONS from the same source), 37 modules into super `789d1646…`. **XBOOTLDR keeps #12's Image** (the modules load into it).
  - 15:56:03 A57s offline, `write_block.py super … --base super-live.img` (build 42): read back `789d1646…`, OK at 16:02:33; `super-written.sh`.
  - 16:02:42 `sh /tmp/t/reboot.sh` did nothing: this shell session had no `/tmp/t/reboot.sh` (pushed in the earlier one). Pushed; 16:04:47 `reboot.sh`.
- **16:05 that Android boot came up with no USB (#38), and the build-42 fallback brought the phone back to the shell by itself (16:10:45).** The camera at ~16:09 showed init's shutdown at 222 s, waiting on `cityman_usb_heal`. POFF 0x02. The boot's kernel log, read in the shell from `/metadata/cityman/kmsg.txt` (ro mount; copy in `out/android-logs/kmsg-1605-noUSB.txt`, gitignored):
  - 35.3 s the gadget HAL starts; 35.5 s `'not attached'`; 37.7 s `usbd`; 39.0 s `adbd`.
  - 39.2 s "UDC core: g1: couldn't find an available UDC or it's busy" (the HAL's second bind; good boots have it too).
  - 40.3 s "dwc3: request … was not queued to ep0out": the gadget unbound or disconnected, which good boots don't do.
  - ~61 s the loop's first re-bind step reads `g1/UDC` and blocks: the watcher at 130.9 s showed `cat /config/usb_gadget/g1/UDC` waiting in `gadget_dev_desc_UDC_show` (it takes the gadget's mutex), so another task held that mutex for good.
  - 212.5 s "no configured link for 182 s with a host on VBUS (the loop ran 151 s ago): rebooting into the Linux shell". init's shutdown then waited on the heal script's process group (the `cat` can't be killed while it waits on the mutex) until its timeout.
  - **So the 18 Dec "blocked loop" of #38 is a stuck configfs gadget lock, held since the unbind at 40.3 s.** Android's `llkd` sets `khungtask.enable=false`, so the hung-task detector stayed silent.
- `cityman-usb-heal.sh` (for the next build): when the loop is stuck, the watcher also writes `w` to `/proc/sysrq-trigger`, so every blocked task's kernel stack (the mutex's holder too) lands in the saved kernel log. Harness FIFO mode: "sysrq: 'w'", then the fallback.
- **RAM-only DT tests, and the ADSP boots (#14), 19 Dec 16:24–16:28.**
  - **Shell kernel #102** = #100 + 0103 + `CONFIG_OF_OVERLAY=y` and the remoteproc core; `qcom_q6v5_pas`, `qcom_sysmon`, `qrtr`, `qrtr-smd` as modules (Image `d0940fdb…`). The DTB is unchanged (`3a39022b…`, = EFIESP's).
  - With `CONFIG_OF_DYNAMIC`, `of_node_get/put` become real exports, so #102's modules don't load into #100 and back.
  - 16:24:24 `kexec-linux.sh go` from #100 (boot-shell-once set on XBOOTLDR); #102 up at 16:24:59; session-up OK.
  - **`tools/phone/kmod/dtov`**: applies DT overlays (`echo <firmware name> > /sys/module/dtov/parameters/apply`) to the running kernel. kexec hands the running DT on, so before this a new DT block needed an EFIESP write.
  - Two catches, both handled:
    - The EFIESP DTB has no `__symbols__`. `build-day1-efi.sh` now makes `cityman-symbols.dtbo` (the same source with `dtc -@`, its `/__symbols__` as a plain node), applied first.
    - Only referenced nodes have phandles, so the first try failed: "find target, node: /fragment@1, phandle 0x0 not found". dtov now gives each node named in the overlay's `__fixups__` a new phandle when it has none (here `adsp_smp2p_in`, `adsp_smp2p_out`, `adsp_mem`). Overlays target `/soc@0` by path.
  - `tools/linux/dtso/cityman-adsp.dtso`:
    - `qcom,msm8996-adsp-pil`, whose data matches downstream's msm8994 lpass node (PAS 1, SMEM 423, SSCTL 0x14, CX proxy).
    - Watchdog SPI 162, smp2p-lpass 0–3, stop on master-kernel bit 0. SMD edge 1, SPI 156, APCS bit 8.
    - `adsp_mem` 0x0ca00000 (24 MiB).
    - A `cityman-ce1-vote` node holds RPM CE1 at 85.71 MHz (downstream's proxy vote while TZ checks the image), turned on by dtov's `clk_on`.
  - **16:27:22 `insmod qcom_q6v5_pas`: "remote processor adsp is now up" 165 ms after "Booting fw image cityman/qcadsp8994.mbn"** (Windows' file, unmodified). Ready and handover arrived over SMP2P; the watchdog stayed silent.
    - SMD channels: `apr_audio_svc`, `apr`, `apr_apps2`, `IPCRTR`, `sys_mon`, `DIAG`, `DIAG_CNTL`, `fastrpcsmd-apps-dsp`.
    - QRTR services (`tools/phone/qrtr-lookup`, node 5): 0x301 **SLIMbus**, 0x18 TMD, 0x303, 0xf (×2), 0x100, 0x10d, 0x12c. No service registry (0x40), so no PDR, as on the 830's 2014 ADSP.
  - 0x100/0x10d/0x12c look like Qualcomm's sensor services (SNS_SMGR = 0x100). Windows' sensors go through the ADSP (`SEN1`), so with the ADSP up it may drive the sensor I2C bus (BLSP1 QUP5) itself. **Don't load our sensor drivers alongside it until that is checked.**
  - `tools/phone/adsp-up.sh` does it all. The kernel log was streamed to the PC (`kmsg_stream.py`) throughout.
- **16:28–16:31 SLIMbus, first look** (`tools/phone/slimprobe.c`, the Lumia 830's user-space tool with this board's defaults: reset gpio68, WCD9330 addresses).
  - `slimprobe --ro qmi ver down`: the SLIMbus QMI service (0x301, node 5 port 2) took "select instance 0, ADSP as master" and "power active". Controller version **0x0104**, so the NGD is at +0x1000 (mainline's v1.5.0 layout); its status names message-queue pipes rx 3, tx 4.
  - 16:31 `slimprobe qmi ver bam reset up query id dump down`: **the phone reset (TrustZone, POFF 0x02 in XBOOTLDR's resets.log)** with nothing in the streamed kernel log. The cause is the BAM step's read of `0xfe104000`. ACPI gives Windows' SLIMbus driver only `0xFE12F000`+0x2C000 and SPI 163, no BAM. **The SLIMbus BAM is the ADSP's (XPU): never touch it from the apps side.** So mainline `qcom-ngd-ctrl`, which sends and receives its messages through BAM pipes, needs a register-mode path here, as Windows evidently has.
  - Back via Android (booted fine, `adb reboot bootloader`).
- **16:34:57 EFIESP written: `efiesp-cityman-k102.bin` `bf5d4724…`** (base `adf58cee…` = live k100, `--kernel`; 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present; read back OK). Shell kernel #102 (`vmlinuz.efi` `76e6c526…`), DTB unchanged. Reason: #102's modules don't load into #100 (`chg_icl: Unknown symbol of_node_put`), and every ADSP test needs #102. 16:35:33 `reboot.sh shell` (the first try refused: no battery driver yet, so no input-limit file) → #102 at 16:36:27, session-up OK.
- **16:37:11 the WCD9330 answers (#14):** `adsp-up.sh`, then `slimprobe qmi ver reset up query id dump down` (no BAM step), all in register access mode:
  - The master's capability message came 1 ms after the NGD's enable; our "report satellite" was taken (CFG 1, STATUS 0x240e).
  - Address queries: **00:01:30:01:17:02 (the codec) → logical address 0xcd; 00:00:30:01:17:02 (its interface device) → 0xcc.** The 830's WCD9306 addresses and the 0xd0 product codes are not on the bus.
  - Codec registers 0x04–0x08 (chip ID, version): **01 00 05 01, 01**. The bus works from the apps CPU without the BAM.
- **The kernel drives the SLIMbus (#14), 16:45 and again 16:47 after a reboot (shell #102 + modules of build #104, same code).**
  - **Patch 0400** (`slimbus: qcom-ngd-ctrl: register access mode when the NGD has no BAM pipes`):
    - A controller node without `dmas` sends through `NGD_TX_MSG`, with "sent" or an error as an interrupt. The handler reads a received message from `NGD_RX_MSG`, then clears.
    - From the Lumia 830's port: the SLIMbus QMI service appearing starts the bus too (no PDR on this ADSP); `enable()` and the up worker are idempotent; the NGD's base is set before its device is added; an NGD that kept its address gets its interrupts set.
    - The 830's own 0400–0402 didn't apply to 6.12 (its probe/remove differ), so this is one patch for 6.12.
  - `CONFIG_SLIMBUS=m`, `CONFIG_SLIM_QCOM_NGD_CTRL=m`.
  - `tools/linux/dtso/cityman-slimbus.dtso`: `qcom,slim-ngd-v1.5.0` at `fe12f000`, SPI 163, no `dmas`, `ngd@1` with `slim217,130` at 0,0 (interface) and 1,0 (codec, reset gpio68).
  - `tools/phone/kmod/slim_id`: a test driver that releases the reset, then logs the address and the chip ID from `device_status`.
  - `tools/phone/slim-up.sh`: the controller and slim_id first, then `adsp-up.sh`.
  - Result, both runs:
    - "no BAM pipes: messages through the NGD's registers".
    - 1.4 s later "SLIM SAT: Rcvd master capability".
    - **slim_id 217:130:1:0 "status up, logical address 0xcd", "chip ID 01 00 05 01, version 01"** (the kernel's `slim_readb`); 217:130:0:0 at 0xcc.
    - "SLIM controller Registered (register access mode)".
  - The first build also logged "QMI wait timeout" 1 s later: the "lpass" SSR notification's second start, waiting for a completion the first had used. Since #104 the up worker returns when the controller is registered; gone in the 16:47 run.
- `tools/session-up.sh` also pushes `reboot.sh` (it was missing in every new shell session).
- **APR works (#14), 16:57–17:00.** Shell kernel **#105** = #102 + patch 0400 + ALSA/ASoC and `SND_SOC_QDSP6`, all modules (Image `b0627f1c…`, DTB unchanged).
  - Its `snd.ko` needs `xa_store_range`, which `CONFIG_SND` builds into the kernel (`XARRAY_MULTI`), so sound needs #105 itself, not #102: RAM-tested by `kexec-linux.sh go` from #102 at 16:57:41 (boot-shell-once), up at 16:58:13.
  - `cityman-adsp.dtso` now has the `apr` node on the SMD edge (`apr_audio_svc`, ADSP domain) with q6core (3), q6afe (4, dais), q6asm (7, dais with dai@0 = MultiMedia1) and q6adm (8, routing), as msm8996 and the 830.
  - `tools/phone/apr-up.sh` loads the stack after `slim-up.sh`. "Adding APR/GPR dev" for services 3, 4, 7 and 8 at 38.5 s; all four bound (`qcom-q6core`, `-q6afe`, `-q6asm`, `-q6adm`), no errors.
  - **`tools/phone/kmod/q6_ping`: "ADSP ready (0 ms)"**: `q6core_is_adsp_ready()`, one AVCS request answered over APR in under 1 ms. A missing answer takes the 100 ms timeout.
  - So mainline's remoteproc, SLIMbus (with 0400) and qdsp6 all work with Windows' ADSP firmware. Left for sound: the WCD9330 codec driver (none in mainline), the codec's MCLK (ACPI: PM8994 GPIO15 on RPM DIV_CLK1, 9.6 MHz), the sound card, and the TAS2552 loudspeaker amplifier (I2C2 0x40).
- **The modem boots and answers QMI (#18), 17:14–17:30, RAM-only in shell #102 with #106's modules.**
  - **Patch 0505** (`remoteproc: qcom_q6v5_mss: MSM8994`). The QDSP6v55 reset is downstream's `__pil_q6v55_reset` (the Sony msm8994 kernel's `pil-q6v5.c`): mainline's MSM8909 path plus the ACC override and the QMC clamp removed last. Resources as downstream's `qcom,mss@fc880000`. The MBA is `mba.b00`: the one segment of Windows' `qcdsp1v28994.mbn` (file offset `0x1000`, `0x59cd0` bytes), whose secure boot header points the PBL at `0xfcc08000`. The modem is Windows' `qcdsp28994.mbn`, unmodified (plain ELF, 24 segments, `0x07000000`–`0x0ca00000`).
  - `tools/linux/dtso/cityman-modem.dtso`:
    - the MSS node, the AXI halt syscon at `0xfd485000` (`0x180`/`0x200`/`0x280`) and SMD edge 0 (SPI 25, APCS bit 12);
    - the EFS buffer: octagon's `mba_mem` (`0x06e80000`+`0x180000`, "MPSS_EFS" in its comment) becomes `qcom,rmtfs-mem` client 1;
    - octagon's `rfsa_mpss_mem` (64 KiB, which matches ACPI's RFSA buffer, wrongly tagged rmtfs) is disabled.
  - `dtov` gained `populate=` (a reserved-memory node becomes a device only at boot).
  - Config: `QCOM_Q6V5_MSS`, `QCOM_RMTFS_MEM`, `WWAN`, `RPMSG_WWAN_CTRL` as modules.
  - Userspace: `tools/modem/` (the Lumia 830's rmtfs/qrtr-lookup/qmi-peek/rpmsg-ept build for arm64; qmi-peek gained `dpm`). `tools/phone/modem-up.sh up|start|look|down`: the EFS partitions are copied into `/tmp/efs` (only read; the copies never leave the phone), and rmtfs runs with `-o`.
  - **17:15:01, first start, MBA in `mpss_mem`'s first MiB:** "MBA booted without debug policy, loading mpss" 140 ms after power-up, then a reset within a second (PS_HOLD `0x02`, TrustZone). The first segment's copy overwrote the MBA's buffer, which downstream keeps until the whole image is authenticated. `boot-shell-once` (set before) brought the shell back.
  - **17:17:55, MBA moved to `venus_mem` (`0x0e200000`):**
    - the headers authenticated, then 24 segments loaded with RMB status 3 throughout (debug build of the module with a line per segment);
    - **"remote processor fc880000.remoteproc is now up" 1.1 s after start**;
    - QRTR services from node 0: SSCTL, Time, TMD, thermal sensors, PDC, IPA control, SAR, coexistence, QCHAT, RFRPE, then Data Port Mapper, Location, DSD, DFS. Our rmtfs on node 1 opened all four copies, and the modem wrote to its `modem_fs2` copy.
    - SMD channels DATA1–4, DIAG*, IPCRTR, SSM_RTR_MODEM_APPS, `apr_voice_svc`, sys_mon. `rpmsg_wwan_ctrl`: `wwan0at0`/`wwan0at1`.
  - **No QMUX control channel until asked:** `qmi-peek dpm DATA5_CNTL` (DPM Open Port, one control port, endpoint type 4 "embedded", interface 1) answered success, and DATA5_CNTL appeared at once as `/dev/wwan0qmi0`.
  - **QMI over it (17:22):**
    - DMS: manufacturer Microsoft, model Lumia, revision `MPSS.BO.2.5.c4.3-00024-M8994FAAAANAZM-1` (May 2016, product CITYMAN_LTE).
    - Operating mode **5 ("shutting down")** at first; `lowpower` took it to 1, `online` to 0, `lowpower` back to 1 (the change shows after a second or two).
    - UIM: both slots "card error, error 3" (no ATR): **most likely no SIM in the phone** (to ask the owner).
    - NAS: serving system and system info "information unavailable" (`0x4a`), online for ~2 min too; mode preference GSM/UMTS/LTE.
  - Left in low power. Battery 87%, charging.
  - Next: a SIM (owner), then the 830's steps (provision, subscription OK, attach), the data path (IPA v2, not in mainline), and voice (`apr_voice_svc`).

- **The loudspeaker plays (#14), 19 Dec 17:39–20:13, RAM-only (shell kernels #106–#109 by kexec, modules).**
  - **Amplifier.** The loudspeaker amp is a **TI TAS2553** at I2C2 (BLSP1 QUP2) `0x40`, enabled by PM8994 GPIO12 (the PEP's only ADSP resource). It needs the `cityman-sound.dtso` pin config (pull-ups) and an `i2c_qup` rebind, then it ACKs (`0x16` = `0x08`). Mainline `tas2552` drives it.
  - **Which port** (`tools/phone/amp-probe.sh`, `tools/phone/kmod/mi2s_clk`: the ADSP starts one MI2S port's clocks, the amp's PLL status tells if it sees them): PRI and SEC toggle their pins but leave status `0x20`; **QUAT MI2S (gpio58/59) locks the amp's PLL (status `0x00`)**.
  - **Sound card:** patch 0401 (`qcom,msm8994-sndcard`, `snd-soc-msm8994`: QUAT MI2S at 48 kHz, the amp's PLL on BCLK), 0402 (q6routing probes after the DAI components; the card's routes failed with -19 before), 0403 (q6asm-dai looks its front ends up by id; the overlay's order reversed them). Overlay `cityman-sound.dtso`; `tools/phone/sound-up.sh` brings the card up (`card 0 ready`). PCM device 3 = MultiMedia1, 2 = MultiMedia2. Kernel #109 = #102 + 0401–0403 (`vmlinuz.efi` `f4b7b2d2…`, DTB unchanged); `tools/phone/kexec-up.sh` kexecs it with `KARGS`.
  - **Playback reset the phone** (POFF `0x02`, TrustZone; it booted Android each time), every run within milliseconds of the stream's start: 18:03 and 18:14 (CMA ~`0xd4c00000`), 18:26 (`0x0e900000`, `dma_carve`), 18:38 and 18:42 (low CMA `0x38000000`, kexec `cma=128M@0x10000000-0x40000000`), 18:47 (a capture), 18:58 (ADSP_EFS `0x06e60000`), 19:02 (silence: so not the amp or speaker), 19:15 (SD-card log `tools/phone/klogsync`: the kernel log ends at the trigger; no watchdog), 19:34 (one 4-byte write), 19:41 (`0x0e300000`), 19:45 (`0x0fd60000`, the firmware's RFSA pool).
  - **Bisection** (`out/kmod-test` builds of q6asm-dai: `nodata`, `first_len`, `probe_phys`, which has the DSP map and read any address while ALSA's buffer stays put):
    - 19:08 RUN with no buffer: RUN_DONE in 1 ms, no reset. 19:33 a 0-byte write: WRITE_DONE, no reset. 19:34 a 4-byte write: reset. **The reset is the DSP's first read of the buffer.**
    - 19:39 and 19:45 (control) **buffer in SMEM**: WRITE_DONE in 1.4 ms, no reset. **SMEM is readable, nothing else in DDR is.**
    - TrustZone's DDR MPU table (TZ.bin): SMEM is the one static partition every VMID may read; the rest is unpartitioned and closed to the ADSP. There is no LPASS SMMU in TrustZone's tables and the hypervisor has no assign call.
    - 19:27, ADSP image at its native address `0x0C800000` (test build of `qcom_q6v5_pas`, `PAS_ARGS` in `adsp-up.sh`): reset at the image copy. That is the modem's span (`0x07000000`–`0x0CA00000`); **never touch `0x0C800000`–`0x0CA00000` from the apps side.**
  - **First sound, 19:53–19:57:** the card's buffers in SMEM's free heap (`dma_carve` `0x06a90000`+512 KB, 128 KB buffers). `tinyplay` of a 1 kHz tone at −18 dBFS, gain 8, played in full.
    - Proof 1: the amp's own I/V sense (CFG_2 bit 1, which mainline `tas2552` never sets) captured on QUAT MI2S TX while MM2 played: a clean 1 kHz on V (290 counts, harmonics < 0.1 %) and I (218) for the tone's duration only.
    - Proof 2 (owner OK, 20:00: "feel free to test the sound using the webcam"): the C920's microphone (`tools/mic.py`) heard a 700/1100/1700 Hz sequence in order, each 35–60 dB above the room's floor at its frequency. The recording was deleted after analysis.
  - **The fix, Windows' way (20:00–20:13).** Windows' `qcpil8994.sys` has a "share subsystem memory" request: the SiP call **PIL (svc 2) command 0xb, SMC32 `0x0200020b`**, four arguments. TrustZone's handler (`0xfe836ebc`):
    - `(start, size, 1, perms)` adds one of **two** dynamic DDR MPU partitions, `[start, start+size)`: VMID 3 (the OS) reads and writes, VMID 5 (LPASS) reads with perms bit 0 and writes with bit 1. Page-aligned; an overlap or a third partition is refused (a1 −1 / −0x76).
    - `(start, size, 1, 0)` removes it; `(0, 0, 1, perms)` would set the unpartitioned DDR's permissions (not tried).
    - `tools/phone/kmod/lpass_share` makes the call. 20:09 `(0x0fd60000, 64 KB, 1, 1)` → 0; 20:11 the DSP read `0x0fd60000` (the 19:45 reset address): **no reset**.
    - 20:12: `(0x0ef00000, 2 MB, 1, 3)` → 0 (UEFI's CNSS_DEBUG region, unused by Linux), the card's buffers there (`dma_carve`, stock buffer sizes): **the three tones played from ordinary RAM and the mic heard them; no reset.**
  - 20:15–20:17, owner's suggestion ("play a longer song … and have a listen via the webcam"): a 64 s synthesized Ode to Joy (public domain) from the shared region: the mic heard **116 of 124 notes at their own pitch** (the misses are the lowest notes, which the speaker barely makes), ~22 dB above the room; no reset, no underrun. Recording deleted.
  - **In the kernel: patches 0404 (`qcom_scm_pil_share_mem()`) and 0405 (q6asm-dai: PCM buffers from `memory-region`, shared with the LPASS at probe with `qcom,tz-share-memory-region`, unsharing first for kexec), `tools/linux/dts/cityman-audio.dtsi` (octagon's unused `cnss_mem`, 3 MiB at `0x0ef00000`, becomes a `shared-dma-pool`), `cityman-adsp.dtso` points q6asm-dais at it.** Kernel #110 (`vmlinuz.efi` `a5ee88ef…`), DTB `52148ad5…`: against the live `3a39022b…` the one change is that compatible.
  - **20:21:22–20:21:25 EFIESP written:** `dumps/wpinternals/efiesp-cityman-k102-audio.bin` **`cc4366af…`** (`write_efiesp.py`, base `bf5d4724…` = live k102; `repack-efiesp.sh` without `--kernel`: DTB only, 157 other entries byte-identical, `SbcpFlightPolicy.p7b` present; read back OK). Battery 92 %, 37.5 °C. Reason: `kexec_file_load` hands on the boot DT, so a reserved-memory pool can't be RAM-tested; the change is inert for anything that doesn't use the pool.
  - 20:21:33 `reboot.sh shell` → shell #102 at 20:22:26 on the new DTB: "Reserved memory: created DMA memory pool at 0x0ef00000, size 3 MiB". session-up OK.
  - 20:22:45 `kexec-up.sh` (no `KARGS`) → #110; `sound-push.sh`, `sound-up.sh`: "q6asm-dai …: PCM buffers in 0x0ef00000+0x300000, shared with the DSP", card 0 ready.
  - **20:24:30–20:25:34: the tune with `tinyplay`'s default periods, no test modules: the mic heard 122 of 124 notes; no reset.** The loudspeaker works with in-tree code (RAM-only kernel #110 on EFIESP's #102 + the new DTB).
  - 20:27:57 `reboot.sh` (default: LineageOS) to check Android on the new DTB: **boot_completed at 20:30:00**, kernel #12, Wi-Fi on, battery 90 %; `cnss_mem` shows `shared-dma-pool`, unused there.
  - 20:33:43 back in the shell (`adb reboot bootloader`). Kernel #111 = #110 + 0401 sorting the card's front-end links first by stream id (a DT overlay reverses the link nodes): **MultiMedia1 is now PCM device 0**, which AOSP's default audio HAL opens. Kexec'd ~20:36; DTB unchanged.
  - **The ADSP and the IIO sensors coexist:** `sensors-up.sh` (IMU, magnetometer, barometer on BLSP1 I2C5, prox/ALS on BLSP2 I2C1), then `sound-up.sh` booting the ADSP while `out/sns-loop.sh` read the I2C5 sensors every 2 s for 90 s: **0 failed reads, no I2C errors**. So Android's sensors (#13) should survive an ADSP boot there.
  - ~20:39 the three tones on `-d 0`: the mic heard them in order.
  - Battery 87–92 %, 37–40 °C throughout.
- **The audio nodes move into the boot DT (#14), 19 Dec 20:40–20:55.**
  - 20:40:42 `reboot.sh shell` → shell 20:41:36, session-up, kexec #111. **The ADSP boots without the CE1 vote:** `CE1=0 adsp-up.sh` → "remote processor adsp is now up" 184 ms after "Booting fw image", the same as with the vote. Both command lines (shell and Android) carry `clk_ignore_unused`, so rpmcc's boot handoff keeps every RPM clock on, CE1 included; without it, CE1 would need a vote again.
  - `tools/linux/dts/cityman-audio.dtsi` now holds what `cityman-adsp.dtso` and `cityman-sound.dtso` held (both deleted): the ADSP remoteproc and its SMD edge, APR with q6core/q6afe (QUAT MI2S RX/TX dais)/q6asm (the pool)/q6adm, the TAS2553's dai cells, the QUAT MI2S pins and the card; I2C2's internal pull-ups now replace `bias-disable` (`/delete-property/`). No CE1 node. `adsp-up.sh`, `sound-up.sh`, `slim-up.sh` require the nodes in the boot DT; `sound-push.sh` pushes no overlays.
  - Shell kernel #112 = #111, built with it: DTB `08c798d8…`. Decompiled diff against EFIESP's `52148ad5…`: only these nodes, the two pull-ups and phandle renumbering. Android's module set has no `qcom_q6v5_pas` and its ueventd does not autoload, so there the nodes stay inert.
  - `repack-efiesp.sh` (DTB only) from `efiesp-cityman-k102-audio.bin` → `efiesp-cityman-k102-adsp.bin` `6c94753b…`. **20:46:34–36 `write_efiesp.py --expect-current cc4366af…`: written, read back OK.**
  - 20:46:42 `reboot.sh shell` → shell (#102) at 20:47:32 on the new DT (`remoteproc@fe200000` and `sound` present), session-up OK, kexec #112. `sound-up.sh` with no overlays: card 0 up, "PCM buffers in 0x0ef00000+0x300000, shared with the DSP". **The 64 s tune played (`setsid tinyplay ode.wav -D 0 -d 0`): the mic matched 31 of the last 32 notes, no reset.** (A first try ran tinyplay through `shell.py`, which cuts off at ~10 s.)
- **Android audio, build 44 (#14), 19 Dec 20:53–.**
  - 20:53:56 `reboot.sh` → LineageOS on the new DTB: boot_completed 20:55:58, Wi-Fi on, 91 %; `sound` and `remoteproc@fe200000` present and inert.
  - Android kernel **#14** (`ANDROID=1 docker-build.sh`, 20:53–21:00): 0401–0405 and the audio modules; `vmlinuz.efi` `bbcc35a2…`. It has `CONFIG_OF_OVERLAY` (from the day-1 config) where #12/#13 had none, so its modules and #13's don't mix: super gets #14's.
  - The HAL (read in AOSP's sources first, wrongly: see 21:44 below): the phone runs **Lineage's mainline AIDL HAL** (`android.hardware.audio.service-aidl.mainline`, alsa-lib), which plays the speaker on card 0, `hw:0,0` (= MultiMedia1 since 0401's sort), and waits up to 30 s for card 0 at start (`vendor.audio.mainline.cards=0`, `wait_for_cards_ms=30000`, from the mainline tree).
  - `android/device/microsoft/cityman/init/cityman-audio.sh` (vendor, started at post-fs after modules.load; as built in 44): modprobes `qcom_q6v5_pas qrtr-smd apr q6core q6afe q6afe-dai q6asm q6asm-dai q6adm q6routing snd-soc-tas2552 snd-soc-msm8994`, waits for the card (30 s), routes MultiMedia1 to QUAT_MI2S_RX and sets the amp's gain to 8 with `/vendor/bin/tinymix` (`tinymix.vendor`), restarts the HAL if it started first. **Guard:** `/metadata/cityman/audio-state` is `trying` from the start until 90 s after the card came up (`ok`); a boot that finds `trying` skips the audio once (`skipped`), so a reset during audio bring-up cannot loop. `/metadata/cityman/audio-off` turns it off.
  - `setup-tree.sh`: W10M's `qcadsp8994.mbn` into the local vendor tree (`/vendor/firmware/cityman/`); our bring-up modules (`dtov lpass_share dma_carve mi2s_clk q6_ping slim_id`) stay out of Android.
  - 21:01 build 44 started (build-limited.sh). 21:04:44 back in the shell (`adb reboot bootloader`), kexec #112, sound-up: **`tinyplay seq3.wav -D 0 -d 0 -p 6000 -n 4` (the HAL's geometry) played the three tones in order** (mic).
  - 21:18:16–21:24:51 `write_block.py super … --base super-live.img` (build 43): 41 changed ranges, 121 MiB; read back `6d9a8614…`, OK; `super-written.sh`. 21:25:01 XBOOTLDR (`xbootldr-sync.sh`): Android kernel #14 (`Image` `c6b8f39c…`, `vmlinuz.efi` `bbcc35a2…`, DTB `08c798d8…`; ramdisk and cmdline unchanged).
  - 21:25:10 `reboot.sh` → boot_completed only at 21:28:28 (3:18): **the first boot reset** and the second found `audio-state` = `trying` and skipped the audio ("the last boot did not finish the audio bring-up") — the guard worked, the phone stayed reachable. The first boot's saved kernel log stops at `start cityman_audio` (the rest was unflushed). XBOOTLDR's `resets.log`: POFF 0x02, as for any reboot.
  - Manual bring-up as root (`root.sh`), `dmesg -w` to the PC: `modprobe qcom_q6v5_pas` first → **"qcom_q6v5_pas fe200000.remoteproc: failed to initialize qmi handle"** (qcom_sysmon's QMI socket needs `qrtr`, not loaded yet) → the device sat in `devices_deferred`. After `modprobe qrtr qrtr-smd`, `echo fe200000.remoteproc > drivers_probe` → **the phone reset** (21:31; the next boot skipped the audio again). So in boot 1 too: the failed probe, then a deferred-probe retry that booted the ADSP, then the reset.
  - `/metadata/cityman/audio-off` set (as root) before anything else. 21:34–21:36 in the shell: with display-up (msm, the GPU bound: TrustZone has its secure page-table pool) the ADSP still boots fine (`adsp-up.sh`), so that is not the difference.
  - 21:36:53 Android (audio off), as root: **`modprobe qrtr qrtr-smd qcom_q6v5_pas` → the ADSP runs, all SMD channels, no reset**; then apr, q6core/afe/afe-dai/asm/asm-dai/adm/routing, tas2552, msm8994: card 0 up, "PCM buffers in 0x0ef00000+0x300000, shared with the DSP", the route and gain 8 by `/vendor/bin/tinymix`. **`/system/bin/tinyplay2 seq3.wav -D 0 -d 0`: the three tones, heard by the mic.** Every reset came after a failed first probe and its retry; the shell's probe never failed (adsp-up.sh loads qrtr first). Why the retry resets is not known yet (#44).
  - Through Android's stack (Twelve, `am start -a VIEW file:///sdcard/Music/ode.wav`) after an HAL restart (it had started before the card): silence. The HAL's log: `hw:0,0 does not accept {S16_LE 2ch 48000Hz period=512 buffer=2048} in any configuration`; the kernel's: **"qcom-q6adm: cmd = 0x10327 return error = 0x2" (ADM_CMD_DEVICE_OPEN_V5, bad parameter), "q6asm_dai_prepare: stream reg failed"** (alsa-lib's hw_params includes the prepare). Cause: **the HAL's mixer init** (no UCM profile for the card → "unmute the mixer and apply default volumes"): **`Speaker Driver Playback Volume` 31 (+24 dB, the maximum)**, `WSA_CODEC_DMA_RX_1 Audio Mixer MultiMedia1–8` on and our QUAT route off. MultiMedia1 to a port this ADSP lacks is the ADM's bad parameter. Put back by hand (gain 8, WSA off, QUAT on); `setprop vendor.audio.mainline.mixer.init false`, HAL restarted: it leaves the mixer alone.
  - The HAL asks q6asm-dai's 480-frame period steps right (`set_period_size_near`, a period count): its open then works (`closing hw:0,0 (PLAYBACK), xruns=0`). Still no sound at first: **Android's music volume was 0 of 25** (`mutedState:streamVolume`; `cmd media_session volume --set` does not hold; volume keys do), then −28 dB at 10/25, under this mic's gate (the C920 or Windows turns a quiet room into digital zero; a 3 s check at 21:50 heard the room again at −57 dB).
  - **21:55 at 25/25 (track gain 0 dB, amp 8): the 64 s tune through Twelve → audioflinger → the mainline HAL → ALSA → ADSP → TAS2553: the mic matched 122 of 124 notes** (15 15 16 15 15 15 16 15 per 8 s), room level −125 dBFS at the same pitches after it. Uptime 1223 s, no reset, battery 82 %.
  - For build 45: qrtr before `qcom_q6v5_pas` in the script; `vendor.audio.mainline.mixer.init=false` (device.mk); the script restarts the HAL only if the HAL started >25 s before the card (its own 30 s wait covers the rest).

## 19–20 Dec 2026, 22:02–: build 45, and the ADSP boot that resets the phone under load (#14, #44)

- 22:02–22:09: build 45's super written (`tools/write_block.py super … --base`, 45 changed ranges, 66 MiB; read back `114bed27e21214c3b426c07af59e61171ac1cee3706975820c6189c699397cf1`), `super-written.sh`. Build 45 = 44 + `cityman-audio.sh` loading `qrtr qrtr-smd` before `qcom_q6v5_pas`, `vendor.audio.mainline.mixer.init=false`, `tinymix.vendor`, the HAL restarted only if it started >25 s before the card.
- 22:09 first boot: **reset** while the script booted the ADSP (qrtr first this time, so not the failed-probe retry of #44). The next boot skipped the audio (guard file `trying`), as designed. `/metadata/cityman/audio-off` set again (still set).
- 22:18–23:32, as root in Android (`tools/android/root.sh`, `qrtr qrtr-smd qcom_q6v5_pas` by hand): **the phone reset in about 10 of 12 tries**, within a second of the boot; two ran (21:39 `aud2`, 22:18 `t2`). Every reset: PON `0x21`, POFF1 `0x02` (PS_HOLD, as any reboot), POFF2 `0x00` (no UVLO). Each still reset with:
  - the sensor I2C bus's drivers unbound;
  - Bluetooth and Wi-Fi off;
  - the GPU and MDSS held on (`power/control=on`, so no GPU runtime PM and no `restore_sec_cfg(18)` SCM calls);
  - NFC off (`cmd nfc disable-nfc`, 23:29:55).
- Traces streamed to `/metadata` with a sync every 0.15 s (kprobes on `__scm_smc_call` and its return, `rproc_report_crash`, the q6v5 interrupts; `printk:console`): PIL init image (svc 2 cmd 1, 42 ms), mem setup (cmd 2), auth_and_reset (cmd 5, ~85 ms when it returns), then ready, handover, "now up". With a 0.08 s uptime heartbeat to `/metadata` (t8): the last heartbeat at 150.34 s, auth_and_reset entered at 150.357 s, nothing after. **The reset comes during auth_and_reset or within ~60 ms of it**; in other traces, after "now up" with no apps-side SCM call in between. No `rproc_report_crash`, no q6v5 wdog/fatal interrupt.
- Nothing in Android's userspace starts a remoteproc by itself: Lineage's `init.mainline.qcom.rc` has `start_remoteproc.sh` only on `start_all_remoteproc` or `vendor.remoteproc.trigger_start`, neither set here; no pd-mapper, tqftp or rmtfs runs.
- **In the shell the ADSP boot never reset in these** (one try each unless said): A57s capped at 1536 MHz (MX_AO at 0); 2.5 GB of tmpfs filled; display + GPU up, 600 frames after the boot; PCIe and ath10k (wlan0) up before it; GPU bursts (gltest 40 frames, 0.6 s pauses) before and during it; **Android's own kernel #14 and modules**, kexec'd with the shell's initramfs (`INITRD=` in `kexec-up.sh`, 23:18, ADSP up 45+ s); 23:35 page-cache churn; 23:38 RAM filled to 450 MB free with churn into CMA (CmaFree 97–126 MB during the boot); 23:47 the SoC heated to 74–78 °C by the eight-core load, then the boot right after the load stopped; 23:49 all eight cores busy at 384 MHz (−557 mA).
- **In the shell it did reset twice under load:** 23:41 eight busy loops at schedutil's clocks + GPU bursts + backlight 255 at 500 mA input (−155 mA before the boot); 23:55 eight busy loops alone (display on, GPU idle): **−1818 mA, 3289 mV on the battery (OCV 3901 mV), 54 %**, the A57s hopping 864–1958 MHz under the 80 °C trip; the shell stopped answering within 20 s of the start, then Android booted (POFF1 `0x02`, POFF2 `0x00`). So Android's userspace is not needed: high load at the moment of the boot is. Left: the current (VPH sag) or the cpufreq transitions that come with it (both absent at 384 MHz and on an idle shell). Android at boot is both (the A57s at 1536 MHz, the keyguard redrawing).
- The charge limits the firmware set at boot read 950 mA / 4240 mV (23:45) and 300 mA / 3600 mV (23:51, 23:57 in Android, battery 42–45 °C, after the 78 °C load): no charging at all. A boot at 41.7 °C (23:59) had 2000 mA / 4350 mV again, +674 mA at the governor's 1200 mA.
- 20 Dec 00:05, shell, trial D: cpufreq transitions alone (userspace governor flipping A53 384↔1555.2 and A57 384↔1536 MHz, ~920 transitions/s per cluster, +549 mA charging) through the whole ADSP boot: ran. 00:17 trial E (eight busy loops with the clocks pinned, the thermal trip still moving them a few times): **reset**, −1472 mA, 3510 mV.
- 00:19 Android, CPUs and GPU held at their lowest clocks (384 MHz, GPU floor) for the boot: **reset** (`out/aud-cap.sh`).
- **The PAS metadata is not it.** Mainline's `qcom_scm_pas_init_image()` says TrustZone protects the metadata blob (a `dma_alloc_coherent()` buffer in ordinary RAM, so its cacheable linear alias stays mapped); octagon's DT even reserves a `pil_metadata_mem` (0x0e700000, 16 KiB). `tools/phone/kmod/pas_meta` (kretprobe on `qcom_scm_pas_init_image`, on Android's kernel #14 kexec'd into the shell, which has kprobes; the shell's #102 has none) read the blob through the linear map right after init_image: `464c457f` (the ELF magic), no reset (00:33). The ADSP's metadata is 7708 bytes (19 segments).
- **TrustZone's diag area:** ACPI's CDI device (QCOM245B) lists shared IMEM at 0xfe87f000 with a TZ_LOG pointer at +0x720 → **0xfe87b000** (magic `tzda`, version 5.0, 8 CPUs) and a HYP_LOG pointer at +0xb30 → DDR 0x06c0b000 (the hypervisor's region, not read). Read-only dumps with `tools/phone/kmod/imem_dump`: the release TZ keeps no text log (ring empty), but it counts its secure interrupts per CPU: SPI 227/228 "XPU", 36 "WDO", 213 "WDo" (periodic), 191 "LPA", 269/206 "RPM", 230–233 "VMI". TrustZone clears the area at every boot, so it shows nothing of a reset. `tools/phone/kmod/tz_irqmon` polls the counters every 1 ms and logs each change: a good ADSP boot shows only SPI 191 (LPASS) 0 → 1 about 4 ms after "now up".
- Shell trials 00:41–00:50 with the kernel log streamed to the PC (`tools/kmsg_stream.py`) and the battery sampled every 0.25 s: all **ran**, at 1200 mA input (3801 mV, −457 mA; 3712–3850 mV, −260…−744 mA) and at the firmware's 500 mA (3488–3591 mV, −1022…−1383 mA, the operating point of E's reset), with and without `tz_irqmon`. So neither the battery voltage nor the current decides it.
- 00:54 Android with the framework stopped (`stop`: zygote, system_server, SurfaceFlinger) and the trace streamed: **reset**. auth_and_reset returned at 95.820 s, the RPM edge interrupt at 95.821, the ADSP's first smp2p-lpass interrupt at 95.844, and the trace ends there.
- 00:58–01:11 Android, `out/aud-t11.sh` (the kernel log to the PC through `adb forward`; qrtr and the helpers first, the PAS 6 s later): with `tz_irqmon` 2 of 2 ran (3603 mV −814 mA 43 °C; 3521 mV −1042 mA 47 °C, at 86 s of uptime); without it (control) 2 of 3 ran, one **reset**. No TZ counter moved before a good boot but SPI 191.
- Tally since 21:20: Android 6 of 18 ADSP boots ran (2 of 13 before 00:58, 4 of 5 since); the shell 4 resets in 7 tries under heavy CPU load and none in about 20 tries idle or lightly loaded. A random event whose rate moves with something not yet identified; load raises it. Not the framework, the metadata, the battery's operating point, cpufreq transitions, memory pressure, GPU use or Android's kernel itself.
- Battery 49 % and 47.5 °C after the Android cycles: back to the shell at 01:12 to cool and charge (a warm boot again: 950 mA / 4240 mV). `/metadata/cityman/audio-off` stays set.
- 01:14 shell, trial D-MX: VDD_MX_AO votes through the ADSP boot (A57 flipping 1536 ↔ 1632 MHz, so clk-cpu-8994 votes MX up and down on each of ~1000 transitions/s): ran. So heavy apps-side RPM traffic is not it. 01:17 shell, eight busy loops at schedutil's clocks with `tz_irqmon` (3754 mV, −297 mA): ran.
- **CX after the handover:** `pm_genpd_summary` shows `cx` off, with the remoteproc its only consumer. Nothing on the apps side votes VDD_CX but the PAS proxy vote (INT_MAX, clamped to super turbo, from start to handover), and rpmpd's `sync_state` (done at boot, `state_synced 1` in Android too) had already sent the apps' CX corner 0. So the handover only puts CX back where it was before the boot.
- `tools/phone/kmod/cx_hold` (new): a consumer of rpmpd's VDDCX at a chosen corner (`of_genpd_add_device()` on a platform device), so the domain stays on through the handover. In Android with `cx_hold corner=4` (nominal) loaded before the PAS (`out/aud-t12.sh`), **3 of 3 boots reset**: one within 15 s of "now up", and two **late**, ~30–60 s and ~2.5 min after the ADSP was running (I did not reboot them). Without it, every boot that ran was still up 60+ s later. In the shell at idle, the ADSP plus `cx_hold corner=4` ran 9.5 min (02:05–02:15).
- Windows does no proxy voting at all: the ADSP's PEP entry (`\_SB.ADSP`) only sets a PMIC GPIO (the amp's enable), and `qcpil8994.sys`'s strings name only TrustZone calls: "define relocatable subsystem memory", "share subsystem memory", "unlock subsystem memory", and the TrEE ELF init and authentication. ACPI's `PILC` adds a 9 MiB range `PGCM` (0x07000000–0x07900000) and the IMEM reloc area (0xfe87f000, 0x94c).
- **The PAS mapping:** mainline `qcom_q6v5_pas` maps the whole 24 MiB carveout write-combine (Normal NC) at probe and keeps it for good, with no barrier between the copy and `auth_and_reset`. TrustZone locks the carveout at authentication, an OS access to it is then an MPU violation that resets the phone, and Normal memory may be read speculatively. Downstream PIL mapped each segment only while copying it, and mainline's MSS driver does the same. Test build `out/pas-unmap/` maps the carveout in start(), copies, `mb()`, unmaps it before `auth_and_reset`. Android A/B, each on a fresh boot (`out/ab-batch.sh`, 01:36–02:01): patched **3 of 3 ran**, stock 2 of 3 (one reset during the boot). Since 00:58 the stock driver has run 6 of 8 times in Android, too few resets to tell the two apart yet.
- Battery 37 % and 48 °C after the batch (Android draws ~1 A with the screen on): back to the shell at 02:03 to cool and charge (governor back at 1200 mA at 40 °C, +693 mA).
- 02:57–03:18 Android, `cx_hold corner=4` with the unmapping PAS (Y, `out/aud-t14.sh`) and with the stock PAS (X, `out/aud-t12.sh`), each on a fresh boot with a 150 s check for late resets (`LATE=150 out/ab-batch.sh`): Y ran twice, X once (it survived the 150 s). So the 3 of 3 with `cx_hold` did not repeat. After the third trial's reboot Android came up without USB (#38), and the fallback put it in the shell at 03:16:50 (6 min).
- Android tally since 00:58: stock PAS 7 of 12 ran (5 resets), unmapping PAS 5 of 5. Upstream has the same change under review for the same mechanism (Mukesh Ojha, "remoteproc: qcom: pas: Map/unmap subsystem region before auth_and_reset", v1 March to v5 July 2026: speculative OS accesses to a mapped subsystem region are XPU violations wherever no hypervisor stage-2 table hides the region). So it goes into the series as **patch 0406** (`qcom_q6v5_pas` maps the carveout in start(), copies, `mb()`, unmaps before `auth_and_reset`) and the real test is the condition that reset 10 of 12 boots: build 45's audio at boot.
- 03:27 Android kernel build with 0406 (`ANDROID=1 docker-build.sh`; only `qcom_q6v5_pas.ko` changes, so XBOOTLDR keeps Image #14); `setup-tree.sh` (77 modules; the hunt's `pas_meta imem_dump tz_irqmon cx_hold` stay out of Android). Build 46 started (`build-limited.sh`, `SWAP_GB=0`).
- 03:29 build 46 done (1.5 min, incremental); `make-boot-files.sh`: only super changed (ramdisk `64944289…` as before, so XBOOTLDR keeps Image #14: only `qcom_q6v5_pas.ko` differs, same vermagic and symbol CRCs). 03:39 shell kernel and modules rebuilt with 0406 too (`docker-build.sh`).
- 03:40–03:43 `write_block.py super … --base super-live.img` (shell, 54 %): 45 changed ranges, 67 MiB; read back `1e8b59d874aae7ede2dc5ee11003d39b26b59192f18e7e9811316e5593ac8032`, OK; `super-written.sh`. 03:44 in the shell, `/metadata` (mmcblk1p43) mounted: `audio-state` said `skipped`; removed it and `audio-off`, so Android brings the audio up at boot again.
- 03:46–03:57 `out/b46-boots.sh`, Android boots of build 46 each checked to 150 s of uptime: **boots 1–3 brought the audio up by themselves (card 0 at 14.7–15.4 s of uptime, ADSP running) and ran on** (build 45: 2 of 12). After boot 3's `adb reboot` (03:56:35) the phone never came back: no adb, no RNDIS, no USB device at all, dark screen (desk camera) for 20+ min, and the #38 fallback never put it in the shell. Owner notified at 04:18 (a forced restart, power key ~10 s); after it, `audio-state` on `/metadata` tells whether the hang came during the audio bring-up (`trying` left) or after it (`ok`).
- **What the hang left (20 Dec 05:26–05:35).** A power-on brought Android back at 05:26:28 (not the power key: see the PON reason below, so perhaps not the owner). The PMIC's RTC runs 1 h 08 m 49 s behind the PC (04:24:35 at 05:33:24), so XBOOTLDR's `resets.log` reads:
  - RTC 02:37:59, 02:41:36, 02:45:07: boots 1–3 (POFF1 `0x02`), each ~55 s after the previous `adb reboot`.
  - **RTC 02:49:18 = 03:58:07: boot 4 started** (POFF1 `0x02`) and reached the shell kernel's initramfs, 92 s after boot 3's `adb reboot` (55 s for the others). So boot 3's reboot did not hang for good; boot 4 hung later, in the boot chain, with no USB ever and a dark screen.
  - RTC 04:16:02 = 05:24:51: a power-on, PON `0x20` (PON1, the PMI8994's trigger, e.g. the charger; the power key would be `0x80`) with every warm-reset and power-off reason `0x00`.
  - RTC 04:16:46 = 05:25:35: PON `0x22` (SMPL), **POFF2 `0x20` (undervoltage)**. The 05:24:51 boot browned out: its saved kernel log ends at 11.8 s with `start cityman_audio`, and it had written `trying`. The 05:25:35 boot found it and skipped the audio ("the last boot did not finish the audio bring-up").
  - So boot 4 did not hang during an audio bring-up: had it left `trying`, the 05:24:51 boot would have skipped the audio and the 05:25:35 boot run it. Boot 4's own kernel log is gone (two boots since, and `kmsg-prev.txt` keeps one).
  - **The hang drained the battery from 51 % (03:56) to ~10 % (05:25) on the 500 mA USB input:** the hung phone drew roughly 1 A, so its CPUs were spinning. In Android at 05:27 (9–10 %, screen on) the battery still lost 290–740 mA.
- 05:29:31 `adb reboot bootloader` → shell at 05:30:14; session-up, governor at 1200 mA: +706 mA at 11 %, 38 °C.
- **The gap:** the normal LineageOS boot (systemd-boot → the shell kernel's initramfs → `cityman-kexec`) arms only the APSS watchdog. (Corrected later: qcom-wdt does not stop on reboot, so the APSS watchdog runs on through the kexec, and Android's kernel finds it running and feeds it itself, `CONFIG_WATCHDOG_HANDLE_BOOT_ENABLED=y` with no open timeout, for as long as the kernel lives. So it bites only when the kernel itself stops, and a boot whose userspace hangs is fed for good, as boot 4 was for 1.5 h.) The PMIC watchdog is a module in the shell kernel and nothing loads it on that path, so nothing resets a phone whose kernel lives on but whose boot never gets anywhere. `kexec-android.sh` (used for RAM tests) does arm the PMIC watchdog at 127 s before its jump, and Android's kernel finds it running and feeds it.
- **The change (not deployed):** the initramfs's Android branch loads `pm8916_wdt.ko` (now in the initramfs: `build-day1-efi.sh` puts the build's module in and links the kernel again) and feeds it at 127 s before `cityman-kexec`; Android's kernel finds it running and feeds it. In Android, `cityman-wdfeed` (vendor, started at post-fs after the module load) opens it by driver name (`pm8916-wdt`), sets 60 s and pings every 10 s; on SIGTERM it sets 127 s and leaves it armed. `watchdog.open_timeout=180` on Android's command line ends the kernel's own feeding, so a boot stuck before post-fs bites. Without the userspace feeder, a running-but-unopened PMIC watchdog would also bite in any Android suspend (`pm8916_wdt_suspend` stops it only when it is open). Shell kernel #115 built (05:39, `vmlinuz.efi` `17357269…`, initramfs with the module).
- **Patch 0015 in the shell (module, kernel #102), 05:40–:**
  - 05:40:22 `reboot.sh shell` (15 %): back at 05:41:21, POFF1 `0x02`. So the 5 s bite armed in the restart handler does not outlive a good reset. The line before it, RTC 04:21:18 = 05:30:07, is the Android → shell reboot of 05:29:31: PON `0x22`, POFF2 `0x20`. **That one was an undervoltage too** (9 %, during Android's shutdown); misc's bootloader message still took the next boot to the shell.
  - 05:42:15 `restart_test_hang=1`, governor stopped (500 mA, `chg_icl` unloaded), the session feeder (60 s) left running, `reboot -f`. **The phone did not come back: it went into a boot loop.** Each ~44 s cycle (desk camera, 05:47–06:05): the Windows boot menu, systemd-boot, the shell kernel's console stopping at ~1.9 s of uptime (`phy init failed -517`, before USB), ~15 s later dark, ~13 s dark, the menu again. No USB device appeared at any point (Windows PnP, 90 s). From ~06:05 the screen stayed dark with no USB. Owner notified 06:12.
  - Not understood yet. The handler writes what 0014's panic bite writes (S2 timer 0, S1, pet) plus S2_CTL hard reset and the enable, and the 1 s panic bites of 16 Dec each came back on the first boot. Candidates: the bite leaves the watchdog enabled with S1 = 5 s and the firmware feeds it until ExitBootServices (the kernel then dies ~5 s later, its last frame left on the command-mode panel); or undervoltage at 15 % (two this morning at 9–10 %), each boot's load sagging the battery until it stayed off. `resets.log` should tell (one line per boot that reached `log_reset`, at ~3 s). Until then 0015 stays out of Android and the initramfs change stays off EFIESP.
- **~10:00 (owner at the phone):** pressing power shows the battery icon flashing a few times, then nothing: the battery is too flat to boot after ~4 h on the PC's port since the loop ended (~06:05), so it charged little or not at all while off. The desk camera is no longer on the phone.
- **~10:05:** the icon is a flashing plug. The owner moved the phone to a MacBook USB-C charger (off the PC, so no USB to it until it is back).
- **~10:15:** on the MacBook charger the phone booted (Windows menu → LineageOS by default) after ~10 min there, so it does charge while off on that charger; Android up, not on the PC. Advised the owner to turn the screen off (owner present, so a suspend is allowed): with the screen on Android loses 300–700 mA at the firmware's 500 mA input.
- **~10:20–10:30:** the owner put the phone back on the PC and booted W10M. The PC saw nothing until the plug was flipped; now W10M is on USB (MTP). `tools/mtp_info.py`: battery 14 % at 10:27, "power source 0 (battery)", yet the owner saw 15 % a few minutes later, so W10M charges from this port and the power-source flag is wrong. Plan: charge in W10M to 20 %, then restart (default entry → Android), `adb reboot bootloader` → shell, charge to 60–70 % at 1200 mA.
- 10:28–10:32 W10M charged 15 → 20 % (MTP, one reading a minute, ~1 %/min; the 'power source' flag still 0). 10:32 owner asked to restart from W10M (no menus).
- 10:33–10:40 restart from W10M at 20 %: two or more cycles of boot menu → shell kernel → kexec → Android, which died between ~5 and ~15 s of Android's uptime (camera: second-stage init parsing rc files at 4.4 s, the MS logo again at 10:38:17); the shell's initramfs printed "poff 02" (PS_HOLD, not UVLO) for the reset before it. A later boot got through: adb at 10:40:05 for a few seconds, then no USB device at all (lock screen up, charging icon). Waiting for the #38 fallback to reboot it into the shell.
- **10:48 (camera):** Android's lock screen says "24 % • Charging" (no USB since 10:40:05). The #38 fallback had not fired after 8 min. Its host test (`cityman-usb-heal.sh`, `host_now`) counts a host only when the charger's `usb_type` is not DCP; with this phone's dead D+/D- the charger's detection may call the PC port a DCP (it now charges net positive in Android, unlike this morning), so the loop may think it is on a wall charger and never fall back. Not checked yet.
- **What the two loops have in common (hypothesis, from the camera).** The 10:36–10:40 cycles: shell kernel at 10:37:48, kexec at ~10:38:01, Android's console to 4.4 s (second-stage init parsing rc files) at 10:38:05, then dark (msm taking the display, normal), then the Microsoft logo again at 10:38:17, so Android reset at ≲10 s of its uptime; the next shell boot printed `poff 02` (PS_HOLD, no UVLO). That is the same screen pattern as the 05:42–06:05 loop (console ~15–19 s, then ~13 s dark), which I had read as the shell kernel freezing at ~1.9 s. Both loops ran at low charge (15 % and 20 %) on the PC's 500 mA; the boot on the MacBook charger at ~10 % went through. On 19 Dec at 23:55 eight busy cores at 54 % reset the shell with POFF1 `0x02` and POFF2 `0x00` (−1818 mA, 3289 mV), so a load reset at low battery shows as PS_HOLD, not UVLO. Android's early boot runs the A57s uncapped (the 1536 MHz cap comes from `vendor.prop` later in init) with all eight cores busy. So the leading guess is a load reset (#37's family) in Android's early boot at low charge, and the 05:42 loop may not have been caused by patch 0015 at all. `resets.log` (one line per boot) will tell once the shell is reachable.
- **Idea, not built:** the initramfs's Android branch reads the battery (the FG module in the initramfs, as `pm8916_wdt.ko` in #115) and stays in the shell below ~25 %, so a low battery can neither loop Android nor strand USB; and cap the A57s from Android's first instant (a cpufreq module parameter on the command line) rather than from `vendor.prop`.
- **Built for Monday, nothing written to the phone (branch `low-charge-guards`):**
  - The heal script (#38) counts a port the charger calls DCP as a host once the gadget was configured with 8+ dwc3 interrupts in that VBUS session. Our FG driver reports the APSD result "other" as DCP, and this phone's dead D+/D- can end the detection there, which fits 10:40 (adb for seconds, then no fall-back). `usb-heal-test.sh` off the phone (WSL): `dcp-host` re-binds at 30 s and falls back at 60 s, `dcp-wall` does nothing, `unplug` (now a real VBUS loss) releases the wakelock, `link` and `resume-ok` as before.
  - The shell's initramfs stays in the shell below 25 % (#45): it loads its own `qcom_pmi8994_fg.ko` (in the initramfs since this build), reads MONOTONIC_SOC and unloads it.
  - Shell kernel #116 (`out/kbuild-shell-116.log`): `vmlinuz.efi` `82e844ecba41aa18beaeb6fa3e7d2c4ac196512e110684755db41789b4bed88d`, DTB `08c798d8…` unchanged, with patch 0407 (tas2552). RAM-test it first (`kexec-linux.sh`), the battery check with `cityman.boot=android`.
  - Patch 0407 held out of Android (`out/held-patches/`): balancing the put means the amp now runtime-suspends 1 s after its probe and resumes only when the card binds, so it changes the audio bring-up and needs a speaker test first.
  - Android kernel #17 (`out/kbuild-android-17.log`, 0406 in, 0015 and 0407 out; `vmlinuz.efi` `60c28292…`, Image `d3959f52…`): the modules for build 47. XBOOTLDR keeps Image #14 (no built-in change since).
  - Lineage build 47 = 46 + the heal-script fix: super `7771f7562743c846e6155bc827fa51a0138c3173175cb0a6bfb8e9421dd719bd`, ramdisk `64944289…` as before, so only super changes.
- **13:15, cable or software? The PC's view (Windows' `Kernel-PnP/Device Management` log, surprise removals only, VID/PID read, no instance IDs).** 10:33:17 W10M (045E:0A00) gone at the restart. 10:34:34 to 10:38:55: the firmware's USB device (045E:0A02) surprise-removed 7 times, about every 45 s, one per boot cycle of the loop, so the cable carried data in that orientation all through the loop. 10:40:09: Android's adb device (18D1:4EE7) surprise-removed ("reported as missing on the bus"), and nothing from the phone since (13:15: no phone device present, no further removals, so no link flapping). Camera 13:10: lock screen, "30 % • Charging • Full in 16 hr" (24 % at 10:48: ~2.5 %/h at the firmware's 500 mA with the screen kept on). So data worked until 10:40:09 and VBUS still does; one clean drop at roughly 40–50 s of Android's uptime (estimated from the cycle timing) fits #38's unbind, not a loose contact (which would flap). Android's `kmsg.txt` will settle it.

## 21 Dec 2026, 09:29–: Sunday's stuck boot read back: the gadget was unbound at 46.6 s (#38); the low-charge loops were undervoltage (#45); build 48

- 09:29 the owner restarted the phone (it had sat on Android's lock screen since Sunday 10:40 with no USB, 30 % at 13:10 Sunday, 56 % now: the screen stays on while charging, so ~2.5 %/h at the firmware's 500 mA). adb at 09:31:38 (~40 s of uptime); `usb_type` said CDP this time. 09:32:13 `adb reboot bootloader` → the shell at 09:32:59 (kernel #102); `session-up.sh`: 57 %, 42.2 °C, the governor at 1200 mA.
- In the shell, read-only mounts: XBOOTLDR's `resets.log` and `/metadata/cityman/{kmsg-prev.txt,kmsg.txt}` (Sunday's 10:39 boot and this morning's), pulled to `out/android-logs/p1221/` (gitignored). `audio-state` said `trying`.
- **#38, the 10:40 boot.** `cityman-usb`: a host on VBUS from 29.4 s (the charger did not call the port DCP on this boot, so the DCP guess of 20 Dec was not what happened here), `'configured'` at 40.0 s. At 46.65 s dwc3 logs `request 0000000000000000 was not queued to ep0out`, then the loop logs nothing more for 22.8 h. It kept running (the watcher never reported it stuck): it saw `'configured'` the whole time and called the link good. The PC saw Android's adb device leave the bus at 10:40:09 and nothing after (13:15 entry).
  - That dwc3 message comes from FunctionFS's `functionfs_unbind()`, which dequeues its ep0 request whether or not it is queued, and in configfs a function only unbinds with the whole gadget: **the gadget was unbound from the UDC at 46.6 s**. The bad boot of 19 Dec 16:05 has the same message at 40.3 s; this morning's boot, with USB, has none. Nothing bound it again.
  - After an unbind the UDC's `state` file stays `configured`: in the 6.12 source only dwc3's disconnect interrupt and the UDC's registration set `not attached`, and an unbind soft-disconnects the controller first (RUN_STOP off), after which no disconnect interrupt comes. That is #36's stale `configured`, here without a suspend.
  - Not init: adbd was neither stopped nor restarted (init logs both), so the unbind came from the gadget HAL or system_server (`UsbDeviceManager` sets the functions as it starts, ~44 s), which log only to logcat. Still unknown.
- **#45 corrected: the low-charge loops were undervoltage, not PS_HOLD.** `resets.log` (one line per boot, the reason for the reset before it):
  - Sunday 05:42–05:53 (PMIC RTC 04:34:49–04:45:25): 15 resets in a row, ~44 s apart, all PON `0x22` (SMPL + PON1) with POFF2 `0x20` (UVLO). Then the PMIC RTC starts again from zero: the battery went flat. So patch 0015's test did not cause that loop (20 Dec entry corrected here).
  - Sunday ~10:15–10:23 on the MacBook charger: PS_HOLD and UVLO mixed (4 UVLO); 10:34–10:39 on the PC: 4 UVLO, then PS_HOLD, then the boot that got through. The initramfs's "poff 02" on the camera was the POFF1 byte of a PS_HOLD line.
  - So at 15–20 % Android's early boot pulls the battery under the UVLO threshold, #37's family. The shell's 25 % gate (below) is the guard; capping the A57s before first-stage init is the other half.
- The shell kernel built on 20 Dec as `out/kbuild-shell-116.log` is **#118** (`uname -v`, the build counter), not #116: the 20 Dec entry's "#116" means this kernel. 09:44 RAM test, `kexec-up.sh` (boot-shell-once set, the command line still has `cityman.boot=android`): #118 up at 09:45:08 in the shell, session-up fine (63 %). The battery gate itself only runs on a boot to Android.
- **USB heal fix (#38), build 48** (`low-charge-guards` `84379b6`): `configured` counts only while the UDC's `function` file names a bound gadget (read under the UDC core's lock, not the configfs gadget's, which stayed held on 19 Dec). The state line now says `bound to <gadget|nothing>`. `usb-heal-test.sh` (WSL): `unbound` (state stays `configured`, the gadget goes at 12 s): `bound to nothing`, re-bind at 30 s, fallback reboot at 60 s; `unbound-ok`: the re-bind binds it, "configured again after 1 re-binds", no reboot; `link`, `resume-ok`, `dcp-host`, `dcp-wall`, `unplug` and the stuck loop as before.
- **logcat to /metadata** (build 48): `cityman_logcat` writes Android's log (main, system, crash; uptime stamps) of each boot's first 15 minutes to `/metadata/cityman/logcat.txt` (≤ 2 × 3 MiB), the last boot's moved to `logcat-prev.txt` at early-init, so the next bad boot shows who unbinds the gadget. It can hold network names and addresses: it stays on the phone and in gitignored `out/`.
- Lineage build 48 = 47 + the two above (`out/lineage-build-48.log`): super `2464d20071815cb47a1c46b5a5e4492293a413c7eb7209fc03ae54a1b7159773`, ramdisk `64944289…` and the Android kernel files unchanged.
- 09:46:42–09:53:03 `write_block.py super … --base super-live.img` (shell #118, 63 %): 45 changed ranges, 66 MiB; read back `2464d200…`, OK; `super-written.sh`. The battery was at 46.7 °C after it (the governor backs off to 500 mA above 45 °C): cooling in the shell before the next boot.
- EFIESP image for #118 prepared, not written: `repack-efiesp.sh efiesp-cityman-k102-adsp.bin efiesp-cityman-k118.bin --kernel` → `b79c005494399f7716f4213ded883d5ed2886dbe8d1e99d49dacdce02b786db6` (`vmlinuz.efi` `82e844ec…`, DTB `08c798d8…` as live, 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present).
- 09:57:37 `kexec-linux.sh go` into #118 with `cityman.boot=android`, no boot-shell-once (61 %, 40.7 °C): its initramfs went on to Android (build 48), adb at 09:58:43. So the gate let 61 % through; whether it read the battery or skipped (the read fails open) is not visible: the camera frames were overexposed. Build 48 live: `cityman-usb` logs `bound to g1`, as it should. SELinux permissive. But **`cityman_logcat` exited at once** (status 1 at 12.1 s): this logcat has no `-v uptime`; `-v monotonic` runs (tried as root) but its stamps go negative once the clock is set, so build 49 uses `-v threadtime` only.
- **Lineage build 49** (= 48 with that fix; `low-charge-guards` `ba35c2b`, built 09:59–10:02): super `8725350b82f0be3e7001c55ebabf2d2eaaa1b948299d8dd4e2ef49ab9fd4fd25`. Not written yet.
- **#38 sampling on build 48**, `adb reboot` six times, each boot ≥ 2 min old (10:00–10:19, 59 → 53 %): **6 of 6 with USB**, adb 1 min 37 s–1 min 43 s after the reboot; the heal script saw a host, `bound to g1` and `configured` at 40.9–46.2 s each time; no `ep0out` line, so no unbind to catch. With the kexec boot, 7 good boots in a row: the fix is unexercised so far.
- **Shell kernel #120** (`out/kbuild-shell-117.log`, `low-charge-guards` `dd0ac5b`): the initramfs reads the battery once at its start, writes it to every `resets.log` line (`batt N%`) and to the kexec message, and gates Android on it. `vmlinuz.efi` `a7cbc79a860359a4a80b6fa6e05285573cd0e445e1bd2970cb95c73aab09a764`, DTB `08c798d8…` unchanged; patch 0407 out (held). Not tested yet; it supersedes the k118 EFIESP image.
- **Making the guards permanent (owner's go, 10:20).** 10:22:35 `adb reboot bootloader` → the shell (#102) at 10:23:21; `session-up.sh`: 54 %, 43.5 °C.
- 10:23:33–10:29:55 `write_block.py super … --base super-live.img` (build 49 over 48): 45 changed ranges, 66 MiB; read back `8725350b…`, OK; `super-written.sh`. The battery was at 48.2 °C after it.
- 10:30 RAM test of shell kernel #120 (`kexec-up.sh`, boot-shell-once): up at 10:30:47; its initramfs loaded the fuel gauge at 3.7 s (51 %) and unloaded it, and `resets.log`'s line ends in `batt 51%`. 10:35:26, at 41.7 °C, `kexec-linux.sh go` with no boot-shell-once: #120's initramfs went on to Android (its line: `lineage … batt 51%`), adb at 10:36:32. Build 49 live: `cityman_logcat` runs (2.5 MB at 75 s of uptime, then ~3 KB/s, so ~5 MB in its 15 minutes). Found: when it rotates at 3 MiB, the boot's start goes to `logcat.txt.1`, which the next boot deletes without copying (to fix in the next build).
- 10:39:58 `adb reboot bootloader` → the shell (#102) at 10:40:43. **The charger came up at 3.6 V / 300 mA** (#47): `battery.sh` said `limits 300 mA, 3600 mV`, `Full (N/A)`, −635 mA steady with USB online (CDP, 500 mA). `CHGR_FCC_CFG` and `CHGR_VFLOAT_CFG` both read 0 (read-only, the FG driver); `chg_icl` set its input limit as usual (`IL_CFG 04` → `0d`). Nothing was written to the charger: a reboot through the firmware put it right (below).
- 10:42:27 `write_efiesp.py efiesp-cityman-k120.bin --expect-current 6c94753b…` **refused**: the live EFIESP was `5d7e1289…`. Read back in the shell (`dd`, pulled to `dumps/wpinternals/efiesp-live-1221.bin`): against `efiesp-cityman-k102-adsp.bin` only `EFI/Microsoft/boot/BCD`, `bcd.LOG` and `FveEnableSvc.log` differ, which Sunday's W10M boot wrote. `repack-efiesp.sh efiesp-live-1221.bin efiesp-cityman-k120.bin --kernel`: `vmlinuz.efi` `a7cbc79a…` (#120), DTB `08c798d8…`, 156 other entries byte-identical to the live image, `SbcpFlightPolicy.p7b` present; out `7e2769a641d5b4291df00fe0166b66d7dda7a55827fbd4d954657ea5d0a21892`.
- **10:43:09–10:43:12 EFIESP written** (`--expect-current 5d7e1289…`): read back `7e2769a6…`, OK. 49 %, 41.5 °C.
- 10:43:23 `reboot.sh` (through the firmware, LineageOS by default) → #120 from EFIESP → Android, adb at 10:44:48. The firmware's charger setup was back to normal: FCC 2000 mA, FV 4350 mV, `Charging` (47 %, 3428 mV and −1079 mA under the boot's load, 45.7 °C). `cityman-usb`: `bound to g1`, `configured` at 40.6 s. `logcat-prev.txt` (3.0 MB, the 10:35 boot) kept, `logcat.txt` running.
- `low-charge-guards` merged into main. Now on the phone: EFIESP #120 (25 % gate, `batt` in `resets.log`), super build 49 (unbound-gadget check, DCP host check, logcat capture), XBOOTLDR Android kernel #14 (unchanged).
- **#36 live, the owner near the phone (10:50–10:58).** Test 1, `root.sh tools/android/root/screen-off-test.sh` (screen off 60 s, RTC alarm, screen on) with `cityman-usb-host` held: **0 suspends, adb up throughout**: the heal script's wakelock keeps Android awake on the PC (first live check). Test 2, the same with the wakelock dropped first (scratch script; log in `/data/local/tmp/suspend-test.log`): adb gone at once, back only through the fallback: **the shell by itself at 10:57:11** (`no configured link for 181 s … rebooting into the Linux shell`). The boot's `kmsg.txt` and `logcat.txt` pulled to `out/android-logs/susp1221/` (gitignored).
  - 501.65 s `PM: suspend entry (s2idle)`, devices suspended (dwc3-qcom `port-1 HS-PHY not in L2`, a WARNING `gcc_usb30_master_clk status stuck at 'on'`), woken within ~0.7 s; 502.38 suspend exit. **502.50 dwc3 `request … was not queued to ep0out`**, and from then on every suspend try aborts: `2 tasks refusing to freeze`.
  - The blocked tasks (the watcher's sysrq w at 621 s): adbd's `usb ffs open` thread in `ffs_ep0_open → ffs_data_clear → unregister_gadget_item → … → gadget_unbind_driver → configfs_composite_unbind → purge_configs_funcs → ffs_func_unbind → functionfs_unbind → mutex_lock`; the gadget HAL in `gadget_dev_desc_UDC_store → mutex_lock`; the heal loop's `cat g1/UDC` in `gadget_dev_desc_UDC_show`.
  - **A FunctionFS self-deadlock (6.12.121 source):** `ffs_ep0_open()` takes `ffs->mutex` and calls `ffs_data_opened()`; when the function is `FFS_DEACTIVATED` (what Android's `no_disconnect=1` mount leaves after adbd closes ep0 while bound), that calls `ffs_data_reset() → ffs_data_clear() → ffs_closed() → unregister_gadget_item()` (the configfs gadget's lock) down to `functionfs_unbind()`, whose first line dequeues ep0's request (the dwc3 message) and whose second takes `ffs->mutex`, which this thread already holds. Everything after it waits on the gadget's lock; the tasks in D state block the freezer.
  - The same dwc3 line marks the bad boots of 19 Dec (40.3 s, the loop then stuck on the gadget's lock) and 20 Dec (46.6 s): **#36 and #38 look like this one bug**, set off by adbd re-opening its FunctionFS after a disconnect (a suspend's soft disconnect, or the gadget's re-configuration at boot).
  - Upstream: Al Viro's `2005aabe` ("functionfs: use spinlock for FFS_DEACTIVATED/FFS_CLOSING transitions") reworks this path (removes `ffs_data_opened()`'s reset under the mutex). Not checked yet whether it fixes this exact case or applies to 6.12.
- **Patch 0506: a 6.12.121 backport of upstream `2005aabe`** ("functionfs: use spinlock for FFS_DEACTIVATED/FFS_CLOSING transitions", Al Viro, Jan 2026, `Fixes:` the no_disconnect mode and e5bf5ee26663, tested by Google). Both opens drop `ffs->mutex`, and the open count becomes an int under `eps_lock`. 6.12's reference counting in open/close and its unmount path (the count to −1) are kept. **Android kernel #19** (`out/kbuild-android-19.log`, patches as #17 + 0506): Image `26d9aa442ea8e0a5a74526878c1ffc4698f5b2d0273146ecba8ea82bf02222d1`, `vmlinuz.efi` `2c8c360c…`, DTB `08c798d8…` unchanged; f_fs builds with no warnings.
- 11:05 the shell (the fallback's boot, session-up done): Alpine tools, XBOOTLDR's `ramdisk.img` (`64944289…`) and `cmdline.txt` copied to `/tmp/alt/android`, #19's Image pushed. `kexec-android.sh load`: OK, 51 %. 11:06:00 `kexec-android.sh go` → Android on #19 (RAM only), adb at 11:06:55 (42.8 s), `configured`, bound to `g1` at 40.6 s.
- 11:08:19, the owner near, the real-suspend test again (screen off 45 s, `cityman-usb-host` dropped, RTC alarm). **The deadlock is gone:** suspend at 128.43 s (lasted ~20 s by the wall clock, woken by a `gpio-keys` event), resume; 129.24 s dwc3 `request … was not queued to ep0out` (adbd's ep0 re-open unbinding the gadget), then `read descriptors`, `read strings`: adbd re-registered, no task in D state. A second suspend at 130.24 s froze every task and resumed at 131.02 s.
- **A new fault:** the third suspend (131.13 s, the last line `kmsg.txt` got before the writer froze) ended in a reset at ≈ 11:09:06, about when the RTC alarm was due (+45 s). POFF1 `0x04`; `pm8916_wdt.keep_in_suspend` is off, so the PMIC watchdog was stopped in suspend, and the bite most likely came from a panic (`oops=panic`, patch 0014's `bite_on_panic`). The shell (#120) came up by itself at ≈ 11:09:48. Before 0506, the deadlock kept every Android suspend after the first one from starting, so a long Android suspend had never run until now (19 Dec: the one WoW try in 60 s was aborted by a wake event, #43).
- 11:20:09 `reboot.sh` (on the phone; two earlier calls ran it on the PC by mistake and stopped at its first check, which reads a phone path) → LineageOS on Android kernel #14. adb at 11:21:32, gone again within seconds: **a #38 bad boot**. At 11:27 the desk camera shows Android's lock screen, `Charging`, the phone alive; by 11:28 (~7 min) **build 49's fallback had not rebooted it into the shell**, and there was no adb.
- 11:34 the owner restarted the phone (power → Restart) → LineageOS on #14, adb at 11:36:09, a good boot (`configured`, bound to `g1` at 39.9 s).
  - **#48:** `/data/local/tmp/suspend-test.log` (read as root) holds `start` and `screen off` only, with no `screen on` line, so the reset came inside the suspend or its resume, before userspace ran again, not when the screen came back on.
  - **The 11:20 bad boot (#38), from its `kmsg-prev.txt`** (pulled to `out/android-logs/bad1121/`): 37.70 s `read descriptors`, 37.72 s `UDC core: g1: couldn't find an available UDC or it's busy`, 40.45 s `'default', bound to g1`, **43.86 s dwc3 `request … was not queued to ep0out`** (the deadlock's start, with the gadget still bound), 45.80 s `'configured', bound to g1, … configured since the bind 1`, then no heal message until the owner's restart at 789 s. In this deadlock `gadget_unbind_driver()` is stuck inside `->unbind()`, before it clears `udc->driver`, so `function` still names `g1` and the state keeps the host's last `configured`. That is exactly what build 48 trusts. The heal loop itself kept running (it reads only the UDC's sysfs files, not configfs), so the watcher never fired. The 10:52 test was caught only because its post-resume check tried a re-bind and blocked on the gadget's lock.
  - The same boot's `logcat-prev.txt` (1.4 MB) starts at the first rotation: drmhwc's `Missing optional GAMMA_LUT property` lines filled 3 MiB early, and the boot's first minutes were in `logcat.txt.1`, which this boot deleted. So the logcat still doesn't show who unbinds.
- **Kernel #19 made permanent (owner's go).** 11:39:59 `adb reboot bootloader` → the shell (#120) at 11:40:45; `session-up.sh`: 51 %, 41.5 °C, limits 2000 mA / 4350 mV. The #19 RAM boot's log had no module errors (`disagrees about version`, `Unknown symbol`: none) with build 49's #17 modules. **11:41:05–11:41:08 `xbootldr-sync.sh`**: `cityman/android/Image` `26d9aa44…`, `vmlinuz.efi` `2c8c360c…`, `cityman.dtb` `08c798d8…` (unchanged), read back OK; `ramdisk.img` and `cmdline.txt` unchanged. 11:41:25 `reboot.sh` → firmware → #120 → LineageOS on **#19**, adb at 11:42:45; `configured`, bound to `g1` at 46.9 s; FCC 2000 mA, FV 4350 mV, `Charging`, 51 %, 46.2 °C under the boot's load. `ffs-deadlock` merged into main.
  - The first #19 boot: dwc3 `ep0out` at 74.3, 84.0, 87.2 and 88.9 s, each followed by `read descriptors`/`read strings` (adbd's FunctionFS re-opens, the gadget unbound and bound again by the USB HAL; `UDC core: g1: couldn't find an available UDC or it's busy` while it retried), `bound to nothing` at 84.5 s, `configured` again at 95.1 s without the heal script. On #19 a deadlock would be `ep0out` with no `read descriptors` after it.
- **#48, the cause (11:45–12:10).** In Android nothing in userspace opens the PMIC watchdog (`watchdog1`, `pon@800`); `watchdogd` opens `/dev/watchdog`, the APSS one. Its probe finds the watchdog armed by the shell before the kexec, so it sets `WDOG_HW_RUNNING`, and `pm8916_wdt_configure_timers()` sets the hardware timer to the default **32 s**; then the watchdog core feeds it from an hrtimer. `pm8916_wdt_suspend()` stops only a `watchdog_active()` (opened) watchdog, and the hrtimer cannot run in s2idle, so any Android suspend longer than ~32 s ends in a PMIC bite (POFF1 `0x04`). It fits the 11:08 test: a ~20 s suspend survived, the long one did not.
  - 11:51:22, Android #19, `wdtest.sh` (scratch, as root): `/dev/watchdog1` held open and fed by the script (now active, so the driver stops it in suspend), wakelock dropped, screen off. **Suspended ~126 s in all (init's boottime vs dmesg's clock at the end of the boot), no reset.** (`/proc/uptime` counts suspended time too, so the script's own wall/uptime comparison showed nothing. Android's alarmtimer reprograms the RTC at suspend, so the screen came back at +130 s, not at the script's +70.) Magic close at the end.
  - After it, in the same boot: adbd's FunctionFS re-opens at 579, 616, 647 and 711 s; after the one at 616 s the PC never enumerated the gadget again (state `default`, bound to `g1`). The heal script re-bound at 643 s, flipped POL at 711 s, then **fell back to the shell at 795.8 s** (`reboot,bootloader`, POFF1 `0x02`).
  - **Reproduced in the shell:** `tools/phone/wdt-suspend-test.sh` (new) loads `pm8916_wdt` right after a kexec (`kexec-linux.sh go` arms the watchdog at 127 s) with no userspace feeder, then a 90 s s2idle on the RTC alarm. A first try from a session-up shell (killing the feeder, then `rmmod`) could not work: the core holds the module while the watchdog runs, and the feeder was restarted 47 s into its 60 s. 12:02:38 kexec into #120, 12:03:05 test with the stock module: **reset mid-suspend, POFF1 `0x04`** (resets.log `01:42:53 … 21 00 00 00 04`), the shell back at 12:04:52.
  - **Patch 0043** (`pm8916_wdt`: stop the watchdog in suspend if it runs at all, `watchdog_active() || watchdog_hw_running()`; on resume pet it first, then enable). Shell kernel **#122** (`out/kbuild-shell-122.log`, 0043 + 0506): Image `a86f0588…`, `pm8916_wdt.ko` `b0f75149…`. 12:07:25 kexec into #122 (RAM only), 12:08:04 the same test with its module: **resumed on the alarm after 90 s of wall time, no reset**, USB at 12:09:36, feeder back.
- **Android kernel #20** (`out/kbuild-android-20.log`: #19 + 0043): Image `e84db9f9c6506d4d8d190ca2fbcd74e2fbad55d0672d253cc0de6d94d22be4d7`, `vmlinuz.efi` `4612cd29…`, DTB `08c798d8…`. 12:10 `session-up` on #122, Alpine tools, XBOOTLDR's ramdisk/cmdline staged; 12:11:37 `OPEN_TIMEOUT=0 kexec-android.sh go` → Android on #20 (RAM only), adb at 12:12:26.
  - 12:14:09 real-suspend test (scratch `sotC.sh`, wakelock dropped, screen off 45 s): woken by the RTC alarm, **~40 s asleep** (boottime 190.6 s against kernel clock ≈150.5 s at the resume), no reset; the gadget unbound at screen-on and `configured`/`g1` 10 s later; adb back. (The script's own "79 s" read the last dmesg line's time, not the clock.)
  - 12:16:43 the same with OFF=100 (`sotD.sh`, a `/dev/kmsg` marker for the kernel clock): offset boottime − kernel 42.3 s → 139.5 s, **~97 s asleep** (3 more suspends), no reset; `configured`/`g1` at screen-on; adb back at 12:19:03. After the resume the heal script's watcher dumped task stacks once ("the loop has not run"): its clock ran through the suspend while the loop was frozen (a false alarm, no fallback).
- **#20 made permanent.** 12:19:55 `adb reboot bootloader` → the shell (#120) at 12:20:40, `session-up`; **12:20:58–12:21:01 `xbootldr-sync.sh`**: `Image` `e84db9f9…`, `vmlinuz.efi` `4612cd29…`, `cityman.dtb` `08c798d8…`, read back OK. 12:21:17 `reboot.sh` → LineageOS on **#20**, adb at 12:22:40, `configured`/`g1` at 41.3 s, FCC 2000 mA, FV 4350 mV, `Charging`, 47 %. `wdt-suspend` merged into main.

## 21 Dec 2026, 13:35–13:48: AOD live probe in the shell, the panel's low-power modes (#49)

- 13:16 phone lock taken as `claude-main` (the perf agent had left Android #20 build 49 idle, 47 %). Android at 13:35: 56 %, 42.0 °C, charging.
- 13:35:35 `adb reboot bootloader` → shell #120 at 13:36:36. `session-up`: FCC 2000 mA, FV 4350 mV (normal after a 42 °C reboot), governor at 1200 mA. `display-up`: `panel ID fe 87 dc: Sergej`.
- New tool `tools/phone/kmod/dcs_send` (`dcs_send.ko` `1a1eb397…`, built against the #120 tree, vermagic `6.12.121-cityman-day1`): sends DCS commands through the panel driver's two DSI devices (DSI0, then DSI1, as the driver does) and reads registers on DSI1. A test image to `/dev/fb0` (colour bars, gray and R/G/B ramps, row ticks every 256 rows; `out/aod/test.raw`), cursor blink and console printk off. Current: the battery's `current_now`, 15–30 s averages at a 1200 mA input limit, so a higher charge current means a lower screen draw. Photos from the desk camera.
- Normal: `0A` = `9C`, `0D` 00, `52` = `80`, `54` = `20`. Test image at brightness `0x80`: +677 mA.
- **Partial mode** (`30 02 00 05 ff`, `12`): only rows `0x200`–`0x5ff` lit, the rest black; `0A` = `B4`. +713 mA.
- **`53 26` (Windows' low-power bit)**: every channel cut to 1 bit (the ramps turn into black/full halves: **8 colours**), drawn at a fixed, dimmer luminance; `54` = `26`. +672 mA. **`53 27`**: the same, slightly dimmer, +677 mA.
- **`39` (DCS idle mode)** on top of partial, with `53 20`: also 8 colours, but at the normal brightness; `0A` = `F4`. +725 mA.
- Black frame (`dd` zeros to fb0, partial and idle off): normal +720/+742; `53 26` +660; `53 27` +686; `39` +726; display off (`28`) +737 mA. Repeated with 30 s samples, alternating: normal +717/+727/+735, `53 26` +688/+689. **Without Windows' PMIC switch (IBB SWIRE control off, short-circuit protection on), the low-power bit costs ~30–40 mA more than normal mode on a black screen**; idle mode and display off cost the same as a black screen in normal mode.
- Left in normal mode (`0A` = `9C`, `54` = `20`), 61 %, 40.5 °C. 13:48:09 `reboot.sh` → LineageOS.

## 21 Dec 2026, 14:40–14:58: Windows' Glance supply state on LAB/IBB, with the panel's low-power mode (#49)

Owner's OK for PMI8994 LAB/IBB writes (21 Dec, "sure, let's go"); the charger and fuel gauge untouched.

- Windows' PMIC side decoded first (`qcpmic8994.sys` from MainOS, `HandlePmicIbbLabRequest`). The panel driver's three requests, in order:
  - IBB `SPARE_CTL` `0xdc60` bits 5:0 (secured, `A5` to `0xdcd0` first): Glance `0x01`, normal `0x00`.
  - LAB `SPARE_CTL` `0xde60` bits 3:0 (secured): Glance `0x01`, normal `0x00`.
  - IBB `ENABLE_CTL` `0xdc46` bits 7:6: Glance `00` (the IBB off), normal `01` (SWIRE ready: the panel's SWIRE line switches it).
- New tool `tools/phone/kmod/labibb`: dumps both blocks, `state=glance`/`state=normal` makes exactly those writes; it refuses addresses outside `0xdc00`–`0xdcff`/`0xde00`–`0xdeff` and writes only if the types read `0x20`/`0x24`.
- 14:40:05 lock taken (the perf agent had left Android #22, native 1440p build, 57 %, 46 °C). 14:40:23 `adb reboot bootloader` → shell #120 at 14:41:26. `session-up`: the firmware's limits after the warm reboot were **950 mA / 4240 mV** (not #47's 300 mA). `display-up`. The charger governor stopped (`/tmp/chg-watch.stop`, input back to 500 mA) to keep the input limit constant through the measurements.
- Read only first: IBB type `20`, `08`=`80` (VREG OK), `44`=`80` (AMOLED), `46`=`40`, `60`=`00`; LAB type `24`, `08`=`A0`, `46`=`00`, `60`=`00`. The boot state is Windows' normal state.
- Windows' full Glance entry on the test image (`28` … `12`, `30 02 00 05 ff`, then `state=glance`, then `51 19`, `53 27`, `29`): **IBB `08` → `00`, LAB `08` → `00` (both off), and the panel shows the partial band in 8 colours at its dim level**: it powers itself in this mode.
- Black frame, 30 s samples, input 500 mA: normal +30/+30/+37/+39 mA; Glance `53 27` +29/+36; Glance `53 26` +34; `53 27` without the supply switch −19 mA. With Windows' supply state the low-power mode costs the same as normal mode on black (without it ~55 mA more).
- Clock-like image (6.4 % of the pixels lit, all in the partial band): normal at `51 80` +35; normal at `51 19` (Windows' 10 %) +44/+45/+44; Glance `53 27` +43/+43; Glance `53 26` +47 mA. **At Windows' Glance brightness the low-power mode draws no measurably less than normal mode (within ~3 mA).**
- Each restore (`state=normal`, then `00`, `51 00`, `53 04`, `13`, `38`, `53 20`, `51 xx`, `29`) brought back `0A`=`9C`, `54`=`20`, IBB `46`=`40`, `08`=`80`, both `SPARE_CTL` `00`.
- **busybox `insmod` ran every module twice**: `dcs_send` and `labibb` refused to stay loaded (`-ENODEV`), and busybox retries a failed `finit_module()` with `init_module()` (the first Glance run's dump shows the second pass, `01 -> 01`). Both now return 0 and are removed with `rmmod`; checked: one run each (`dcs_send.ko` `bb4b122f…`, `labibb.ko` `6f97545a…`). The other refusing modules in `tools/phone/kmod/` ran twice too (#50).
- 14:57:43 `reboot.sh` → LineageOS.

## 21 Dec 2026, 13:15–18:15: Native 1440×2560 + live Screen resolution switch, THP for DRM GEM, GPU SMMU autosuspend (kernel #23, branch `perf/smoothness-and-res`)

- **Build 49 / kernel #20 baseline (1080p, `out/fps/perf-base-b49-1080p-1221-131506.txt`):** Settings 59.1 fps (p50/p90/p99 `10/14/34 ms`, `0.70 %` jank), Drawer 57.6 fps (`11/18 ms`, `4.05 %` jank), Shade 49.7 fps (`19/48/101 ms`, `15.23 %` jank).
- **Root-cause profiling & ftrace of RenderThread (`19.3 %` allocation + `13.5 %` SMMU/TZ unmap thrashing):**
  - Call-graph inspection of `/data/local/tmp/cityman-prof.data` and kernel `ftrace` during shade pulls showed `msm_ioctl_gem_submit → msm_gem_pin_vma_locked → drm_gem_get_pages → shmem_get_folio_gfp` allocating ~2,017–3,600 individual 4 KiB pages per full-screen buffer (`3,994` `iommu:map` calls per shade pull).
  - At native 1440p, `drm_gem_close_ioctl → msm_gem_vma_purge → qcom_iommu_unmap` consumed **`13.5 %`** of RenderThread CPU (`7.09 % __delay_cycles` + `6.38 % __arm_smccc_smc`): `gpu_iommu` (`fdb18000`, `sec_id=18`, in `OXILI_GX_GDSC`) had no runtime-PM autosuspend, so every unmap chunk powered `OXILI_GX_GDSC` on, called TrustZone `restore_sec_cfg(18)` (SMC), reprogrammed context banks, flushed TLBs, and immediately collapsed the GDSC again (`gdsc_disable` busy-wait).
- **Native 1440×2560 default + stock Settings → Display → Screen resolution live switch:**
  - Removed static `CitymanFrameworksOverlay` (`config_maxUiWidth=1080`) from `device.mk`.
  - Added `android/patches/external/drm_hwcomposer-upstream/0002-scaled-display-modes.patch` (driven by `vendor.hwc.drm.scaled_modes=1080x1920` in `vendor.prop`): keeps native `1440×2560 @ 60.01 Hz` (group 1, preferred) and adds `1080×1920 @ 60.01 Hz` in a distinct config group backed by the physical `1440×2560` KMS mode, scaling layer `display_frame`s onto MDP5 hardware planes (`usesDeviceComposition=true`, `usesClientComposition=false`).
  - Added `android/device/microsoft/cityman/displayconfig/default.xml` (`<densityMapping>`: `1080×1920 → 420 dpi`, `1440×2560 → 560 dpi`) so live resolution switches preserve exact physical UI size. Verified visually on the desk camera: toggling between **Max resolution (1440 × 2560)** and **High resolution (1080 × 1920)** updates `wm size` and `wm density` (`560 ↔ 420`) live with no reboot, pixel-identical physical UI size, and `clientCompositionFrames=0`.
- **Kernel changes (THP + patch `0044` v2):**
  - Enabled `CONFIG_TRANSPARENT_HUGEPAGE=y` + `CONFIG_TRANSPARENT_HUGEPAGE_MADVISE=y` in `tools/linux/android.config`, with `shmem_enabled within_size` and GPU `autosuspend_delay_ms 250` set at boot in `init.cityman.rc` (plus runtime properties `debug.cityman.thp_shmem` and `debug.cityman.gpu_autosuspend_ms`). Verified live: `ShmemHugePages: 237–256 MiB`, `AnonHugePages: 0 kB`, 1–2 MiB SMMU section mappings replacing ~3,994 4 KiB maps, `shmem_get_folio_gfp`/memcg dropped below `0.45 %` on RenderThread.
  - **Patch `0044` v1 reset lesson:** v1 enabled `pm_runtime_use_autosuspend()` in `qcom_iommu_device_probe()` on both SMMUs including display `MMU0` (`sec_id=1`), causing a TrustZone reset (`POFF1 0x02`) at 11.0 s on kernel #21 (recovered via Linux shell → RAM-tested THP-only kernel #22 `04014762…`).
  - **Patch `0044` v2** (`tools/linux/patches/0044-iommu-qcom-msm8994-autosuspend-gpu-smmu-after-attach.patch`): enables 250 ms autosuspend **strictly** on GPU SMMU (`ctx_restore && sec_id == 18`) and **only** inside `qcom_iommu_attach_dev()` after `qcom_iommu_init_domain()` succeeds, leaving `probe()` and display `MMU0` untouched.
- **Live A/B tuning at native 1440p (kernel #22–#23):**
  - **GPU touch boost (`ab.sh boost1440 2`):** `debug.cityman.boost_gpu_hz=388000000` (vs `303000000`) won both drawer rounds (`59.0, 58.6` vs `58.5, 55.7` fps), cut drawer GPU median `8.0 → 6.7 ms`, and halved GPU-late frames (`20/11 → 8/6`) at equal/lower current (`-422/-474` vs `-500/-420 mA`). `boost_ms=1000` added ~150 mA in the shade with no gain and was rejected. Adopted `388000000` in `vendor.prop`.
  - **ART CC GC vs UFFD GC (rejected):** Built and tested `OVERRIDE_ENABLE_UFFD_GC := false` live (`super` `ac10f01c…`): CC GC regressed shade UI median (`9.7–11.9 → 12.0–14.2 ms`) and p50 (`19–20 → 25–27 ms`), added `1.64 %` ARM64 read-barrier overhead on UI thread, and raised `HeapTaskDaemon` CPU (`0.80 % → 1.00 %`). Reverted to UFFD Mark-Compact GC (`ro.dalvik.vm.enable_uffd_gc=true`).
  - **USAP pool:** Enabled `dalvik.vm.usap_pool_enabled=true` in `device.mk` (also added `NUM_FRAMEBUFFER_SURFACE_BUFFERS := 3` in `BoardConfig.mk` and `REPO`/`ASSETS` overrides in `tools/lineage/setup-tree.sh` for git worktrees).
- **Final build deployment & verification (kernel #23 + `super` `3f97e380…`):**
  - Built **Android kernel #23** (`Image` `da6764dda5e33acddbedee6c062c7cfc9aa3e0eba714bdd6bb138e180187241f`, `vmlinuz.efi` `28f49c69f71a15126b3d005521cc370bcfc24adb05428d7e3deaf2270ae22d56`, DTB `08c798d8…` unchanged) and final **`super.img`** `3f97e380893c23b4bb073a33c84b9848f79ce3c87ca78e3b9460c6cf21e6f56c`.
  - Delta-wrote `super.img` (`1051 MiB` changed, full readback matched `3f97e380…`, `super-written.sh` updated).
  - **RAM-tested kernel #23 first** (`kexec-android.sh go`, `OPEN_TIMEOUT=300`, `/cityman/boot-shell-once` set): booted cleanly to `sys.boot_completed=1`, verified `soc@0:iommu@fdb18000/power/autosuspend_delay_ms=250` (suspending cleanly when idle: `runtime_status=suspended`), `ShmemHugePages: 256000 kB`, and `mDensityMapping` (`420`/`560 dpi`).
  - Synced verified kernel #23 to XBOOTLDR (`xbootldr-sync.sh`, all 5 files read back bit-for-bit, `boot-shell-once` removed) and booted cleanly into permanent Android #23.
  - **Final benchmarks on kernel #23 + `super` `3f97e380…` (17:58–18:12):**
    - **1080×1920 mode (420 dpi, `out/fps/perf-final-1080p-1221-175830.txt`):** Settings **58.6 fps** (`p50/p90/p99 10/13/24 ms`, **`0.18 %` jank**, GPU `3.0 ms`), Drawer **60.3 fps** (`11/17/40 ms`, `2.70 %` jank, 0 SF missed, GPU `4.0 ms`), Shade **50.1 fps** (`19/48/89 ms`, 0 SF missed, GPU `3.7 ms`).
    - **Native 1440×2560 (560 dpi, `out/fps/perf-final-1440p-*.txt`, `mthp64-off-r1/r2`):** Settings **59.2 fps** (`11/15/25 ms`, `1.18 %` jank, GPU `4.8 ms`), Drawer **58.4–58.6 fps** (`13–14 / 16–19 / 24–40 ms`, `2.68–3.42 %` jank, GPU `6.6 ms`), Recents **59.5 fps** (`10/14/30 ms`, `1.15 %` jank), Shade **49.1–50.6 fps** (`21–26 / 48–53 / 73–81 ms`, 0 SF missed, 0 GPU-late frames, `-439` to `-549 mA`).
  - **`simpleperf` verification (`out/prof/perf-final-1440p-1221-180241.txt`):** `__delay_cycles` (`7.09 %`) and `__arm_smccc_smc` (`6.38 %`) on RenderThread are completely gone (`< 0.45 %`); RenderThread kernel share dropped from **`39.1 %` → `28.1 %`** and RenderThread total CPU from `1.53 %` → `1.11 %`.
- **Follow-up profiling & negative experiments (18:04–18:15):**
  - `msm_gem_new_handle` kprobe trace across 2 shade pulls showed `NotificationShade` destroying its `BLASTBufferQueue` on close and re-allocating `8 × 15 MiB` gralloc scanout buffers (`android.hardware.graphics.allocator`) + `2 × 16 MiB` RenderThread BOs, explaining the remaining `10.8 %` RenderThread kernel time (`__pi_dcache_clean_poc` + `__pi_clear_page` + `dcache_inval_poc`).
  - DWARF profile of SystemUI's UI thread (`tid 1182`) showed `5.64 %` inclusive in `art_quick_deliver_exception` (normal Kotlin `StateFlowImpl` coroutine cancellation), `3.82 %` in `el0_da` 4 KiB TLAB page faults, and `~2.5 %` self in `nterp` (framework methods outside the `8.5 MiB` `boot-framework.oat` profile).
  - **64 KiB anonymous mTHP A/B (`hugepages-64kB/enabled=always`, ARM64 `CONT-PTE`):** Allocated `454` 64 KiB folios with `0` fallbacks and ~0 RAM overhead, but split 1–1 on shade across 2 alternating rounds (`50.0, 51.0` vs `50.6, 49.1` fps); left `never`.
  - **Forced `compile -m speed` on 4 `verify` stock apps:** Cut `calculator2` cold launch `1151 → 947 ms` (−18 %), neutral/slower on larger apps (`deskclock` `1111 → 1096`, `dialer` `933 → 1073`, `documentsui` `1130 → 1218` at 48.5 °C); left to normal `speed-profile` `bg-dexopt`.
  - Note: during a USB connector check at 16:12 the owner briefly booted Windows 10 Mobile (rewriting EFIESP's BCD log) and paired W10M Device Portal (`127.0.0.1:10443`) for hands-free USB restarts back to LineageOS. Phone left idle on Home at native `1440×2560 @ 560 dpi`, 48 %, lock released.

## 21 Dec 2026, 19:25–19:50: the panel driver's low-power switch (patch 0045), shell RAM-only (#49)

- Patch 0045 (`panel-microsoft-cityman`): sysfs `lpm` on `fd998000.dsi.0`, Windows' Glance entry without the partial area and its exit, with the LAB/IBB writes through the PMIC named by the new DT property `microsoft,lab-ibb` (PMI8994 SID 3). Built as a module against the #120 tree (`panel-microsoft-cityman.ko` `05d0b43c…`, W=1 clean). The DT change (`cityman-display.dtsi`) compiles; against the current DTB it adds only the property and a phandle on `pmic@3`.
- 19:25 lock taken (the perf agent had left Android #23, 48 %, 37.7 °C). 19:27:34 `adb reboot bootloader` → shell #120 at 19:28:44. `session-up` (its shell connection dropped at the end; the feeders and the governor at 1200 mA were running).
- `dtov`: `cityman-symbols.dtbo`, then two test overlays (`out/aod/panel/`): one adds the symbol `pmi8994_lsid1` = `/soc@0/spmi@fc4cf000/pmic@3`, the other `microsoft,lab-ibb` on the panel (pmic@3 gets phandle 172). `display-up` with the new module: no LAB/IBB warning, so the probe check passed; `lpm` = 0. The panel ID read failed once at probe (`ID2 (db) failed: -22`, Sergej by default), and worked at the next prepare (`fe 87 dc`).
- Clock image, brightness 25, `echo 1 > lpm`: `54` = `27`, IBB and LAB `08` = `00`, IBB `46` = `00`, both `SPARE_CTL` `01`. Photo: the whole screen dim and in 8 colours (the blue bar cyan). The colour bars written to `/dev/fb0` in the mode showed up in 8 colours, both halves. Brightness 200 → `53 26`, 127 → `27`, 128 → `26`, 25 → `27`.
- Charge current, 30 s samples after 3 s, alternated (`out/aod/panel/pm*.sh`). Input 1200 mA:
  - Clock image at 25: normal +780/+773/+768/+769/+772, low-power +808/+807/+811/+807, low-power with `12` + `30 02 00 05 ff` +810.
  - Clock image normal at 128: +763.
  - Black: normal +773/+772, low-power +809.
  - The governor then stopped (input 500 mA), clock image at 25: normal +57/+62, low-power +97/+100.
  - **The mode draws ~40 mA less than normal mode, on black and on the clock image, at both inputs.** This afternoon's by-hand run (14:40) found no difference; not reproduced.
- Display off in the mode (`echo 1 > /sys/class/graphics/fb0/blank`): `lpm` 0, IBB `46` = `40`, both `SPARE_CTL` `00` (both supplies off with the panel asleep). Unblank: `0A` = `9C`, `54` = `20`, IBB `08` = `80`, LAB `08` = `A0`.
- End: normal mode, 56 %, 37 °C. 19:48:05 `reboot.sh` → Android #23 at 19:49:37 (53 %, 43.7 °C, limits 2000/4350). Lock released. Photos deleted.

## 21 Dec 2026, 19:55–20:35: always-on display in Android, built (#49)

- Patch 0045 changed: `lpm` now records the request while the panel is off, and prepare applies it (a suspend in doze turns the panel off and on). The shell module of this version (`568555d0…`) is not tried on the phone yet.
- **Android kernel #24** (`ANDROID=1 tools/linux/docker-build.sh`, the `kbuild-android` volume's counter set to 23 first so the number follows the perf agent's #23 from its own volume): #23 (0044, THP) + 0045. `Image` `dd4839d41461db7e50915508aab460b5bb3f2d1997eaa1f3a6a84033d04010d3`, `vmlinuz.efi` `b84ea137…`, DTB `5ed4cd93…` (against EFIESP's `08c798d8…`: the panel's `microsoft,lab-ibb` and phandle numbers only).
- drm_hwcomposer patch 0003 (`android/patches/external/drm_hwcomposer-upstream/`): with `vendor.hwc.drm.panel_lpm_path` set, the primary display reports doze and doze-suspend support, and every power mode change ends with `1` (doze) or `0` written to the panel's switch.
- Device: `CitymanFrameworksOverlay` back in `device.mk` with the AOD configs (the 830's, doze brightness float 0.1; its old `config_maxUiWidth` gone, the scaled mode replaced it), a new `CitymanSystemUIOverlay` (`doze_display_state_supported`, `doze_suspend_display_state_supported`), `vendor.hwc.drm.panel_lpm_path` in `vendor.prop`, a ueventd rule giving `lpm` to system:graphics 0664. `setup-tree.sh` leaves `dcs_send` and `labibb` out of Android.
- LineageOS build 18:18–18:34 UTC (16 min, incremental): `super.img` `4fc31cb59fe124060cc60431da6c9192f811faaf1a90ded0c9a2ee9858f13a2f`; XBOOTLDR files: the kernel and DTB above, ramdisk and cmdline unchanged.
- 20:35:31 phone lock (claude-main). Android #23: 52 %, 42.5 °C; the panel's device is `/sys/devices/platform/soc@0/fd900000.display-subsystem/fd998000.dsi/fd998000.dsi.0`, as the ueventd rule expects. 20:35:39 `adb reboot bootloader` → the shell (#120) at 20:36:51; `session-up.sh`: 53 %, 41.5 °C, limits 2000 mA / 4350 mV.
- **EFIESP with the new DTB.** Live read in the shell (`dd` of `mmcblk1p40`, start 286720, 32768 sectors, not mounted): `61c8fa23…`, pulled to `dumps/wpinternals/efiesp-live-1221b.bin` (same hash). Against 10:43's `efiesp-cityman-k120.bin` only `BCD`, `bcd.LOG` and `FveEnableSvc.log` differ (W10M's files again). `repack-efiesp.sh` with `SRC_DIR=out/aod/efi` (the Android build's DTB `5ed4cd93…`): only `::/EFI/cityman/cityman.dtb` replaced, 157 other entries byte-identical to the live image, `SbcpFlightPolicy.p7b` present → `efiesp-cityman-k120-aod.bin` `35df66d8f249f08a76e2e158e4462df8c5da99d8f4f526584e21b37e85ccfd85`. **20:37:30–20:37:33 written** (`write_efiesp.py --expect-current 61c8fa23…`), read back `35df66d8…`, OK. The shell kernel stays #120.
- 20:38–20:40 `write_block.py super` (build `4fc31cb5…` over `3f97e380…`, `--base super-live.img`): 46 changed ranges, 86 MiB, read back `4fc31cb5…`, OK; `~/super-live.img` is now that image.
- 20:44:26 `reboot.sh shell` (51 %, 46.0 °C) → the shell through the firmware at ~20:45:14: `microsoft,lab-ibb = <0x80>` in the live DT (`/sys/firmware/devicetree/base/…/panel@0/`). `session-up.sh`: 52 %, 43.2 °C, limits normal.
- **RAM test of Android kernel #24.** `boot-shell-once` set; 20:46:30 `kexec-android.sh go` (`OPEN_TIMEOUT=300`) → adb at 20:47:24, `sys.boot_completed` 1 at 20:47:51. `lpm` is `system graphics 0664` (ueventd), both overlays enabled, doze brightness 0.1, the `cityman-usb-host` wakelock held.
- **Doze test 20:48–20:51** (`input keyevent 26`, then `KEYCODE_WAKEUP`; battery current, + = charging): screen on −309 mA; SystemUI's DozeService started, DOZE then DOZE_SUSPEND after 4 s, the AOD clock, date and lock icon on the panel in full colour, −99 mA (and −98 mA 40 s on); awake again −375 mA. **`lpm` stayed 0 throughout:** drm_hwcomposer's `hwc3` frontend never lists `DisplayCapability::DOZE`, and without it SurfaceFlinger's HWComposer turns DOZE and DOZE_SUSPEND into ON, so patch 0003 only ever saw ON. Fixed by drm_hwcomposer patch 0004 (`ce05866`).
- ~20:52:20 the RAM test's dead man's switch reset the phone, as designed (`OPEN_TIMEOUT=300`: nothing in Android opens the PMIC watchdog; POFF1 `0x04`, `batt 51%`) → the shell. `session-up.sh`: 51 %, 41.0 °C.
- The perf agent had run `setup-tree.sh` from `vendor/wt-venus` at 18:39 UTC (its Venus kernel `d72d183b…`, `TARGET_MEDIA_C2_HAL := v4l2_codec2`, the venus modules) and built `super` at 18:46 UTC (not written). That image is kept as `~/super-venus-1846utc.img` (`c1c7b096…`) in `relumia-build`; the lock's note says so. `setup-tree.sh` from main then stopped at drm_hwcomposer 0002: with 0003 on top, 0002's reverse alone no longer applies. **`setup-tree.sh` now treats each project's patches as a stack** (the applied part is the longest first k whose reverses, last to first, apply to a scratch copy); it applied 0004 and is idempotent.
- 20:57:36 `xbootldr-sync.sh`: kernel #24's five files on XBOOTLDR (`Image` `dd4839d4…`, `vmlinuz.efi` `b84ea137…`, DTB `5ed4cd93…`, ramdisk and cmdline unchanged), all read back; `boot-shell-once` gone. 52 %, 41.2 °C.
- LineageOS build 18:57–19:10 UTC **failed**: `IsDozeSupported()` is private in `HwcDisplay`. `make-boot-files.sh`, run after it unchecked, gathered the stale `out/target` super (the perf agent's 18:46 Venus image, `6177610d…` raw): not written, the link removed. Patch 0004 rewritten with a public `HasDozeCapability()` (`23427cc`; the old 0004 reversed in the tree first). Build 19:11–19:13 UTC, exit 0: `super.img` `e2c5a051b7b5b969d88cf64f45c5542af14952bf71bd3dcef465699f98ddbbc5`; no Venus or v4l2 leftovers in the staging (`vendor.img` the size of the 18:33 build's, 67,084,288 B).
- 21:14:36–21:20:50 `write_block.py super` (`e2c5a051…` over `4fc31cb5…`): 68 MiB sent, read back `e2c5a051…`, OK; `super-written.sh`. The battery 47.2 °C after it: waited until 40.7 °C (21:27:19).
- 21:27:27 `reboot.sh` (56 %) → EFIESP #120 (new DTB) → kernel #24 from XBOOTLDR → Android, `sys.boot_completed` at 21:29:26. Charger: `Charging`, `constant_charge_current_max` 2000 mA (#47 not seen).
- **Doze test 21:29–21:32 (`out/aod/panel/doze-test.sh`):** awake −813 mA (the boot's load); DOZE, then DOZE_SUSPEND: **`lpm` 1**, −40 and −34 mA; wake: `lpm` 0, −293 mA. The AOD clock dim, in reduced colour, and moving on with the minutes.
- 21:33 `root.sh aod-ab.sh` in doze (lpm 1/0/1/0 by hand, 15 s windows inside the root script): the supplies follow the switch exactly (`lpm` 1: `dc46: 00`, `dc60: 01`, `de60: 01`; `lpm` 0: `40`, `00`, `00`), but the currents were noisy (−103, −68, −78, −94 mA: the root runner's own load in the windows) and the run hit the 120 s limit. Replaced by the read-only `tools/android/root/aod-state.sh`.
- **21:36–21:40 A/B in doze, same boot:** `lpm` set by a one-line root call between windows, battery current from the plain adb shell over 45 s: `lpm` 0 −64 mA, 1 −5 mA, 0 −57 mA, 1 0 mA. **~58 mA saved by the panel's mode in doze.** 39.7 °C at the end.
- 21:41 `KEYCODE_WAKEUP`: `mState=ON`, `lpm` 0, supplies `40`/`00`/`00` (`aod-state.sh`), the lock screen in full colour. 54 %. Photos deleted.

### 2026-12-21 — Qualcomm Venus hardware video decode (#42, Linux shell + LineageOS 24.0)

- **Kernel & DT bring-up (patches `0600`–`0602`, `cityman-venus.dtsi`, `cityman-venus.dtso`, isolated worktree `wt-venus`):**
  - `0600-media-venus-add-msm8994-support.patch`: adds `qcom,msm8994-venus` (`HFI_VERSION_1XX`, v2.1 OPP table 100/150/240/320/510 MHz, 7 clocks, 4 GDSCs `venus/core0..2` + `cx` opp pmdomain, `qcvss8994.mbn`), uses `devm_ioremap()` because `MMU4` (`0xfdc8c000`) lies inside Venus's `0xfdc00000..0xfdcfefff` span, and enables `V4L2_PIX_FMT_HEVC` in `to_v4l2_codec_type()`/`hfi_parser.c` (`HFI supported codecs: dec=0x33fe enc=0x3026`).
  - `0601-iommu-qcom-msm8994-use-dma-domain-for-venus.patch`: forces `IOMMU_DOMAIN_DMA` and `IOMMU_PRIV` for Venus `MMU4` (`sec_id == 0`, privileged AXI `FSYNR0.PNU=1`, matching MDSS patch `0036`), and defers attach (`-EPROBE_DEFER`) until `qcom_iommu_sec_ptbl_done` so Venus never takes TrustZone's secure SMMU pool before `msm` powers up MDSS. `venus_iommu` clocks `VENUS0_VCODEC0_CLK` (`"tbu"`, 100 MHz) so `qcom_scm_restore_sec_cfg(0, 0)` never resets the SoC.
  - `0602-clk-qcom-mmcc-msm8994-register-vcodec0_clk_src.patch`: fixes two upstream Linux 6.12 bugs in `mmcc-msm8994.c` — registers missing `[VCODEC0_CLK_SRC] = &vcodec0_clk_src.clkr` (previously all 4 Venus vcodec clocks were orphaned at 0 Hz) and adds `BRANCH_HALT_SKIP` to `venus0_core{0,1,2}_vcodec_clk` for their `HW_CTRL` GDSCs.
  - **Linux shell RAM-test (`tools/phone/venus-up.sh`, `tools/phone/venus-dec-test.c`, kernel `#133`/`#137`):** `/dev/video0` (`qcom-venus-decoder`) + `/dev/video1` (`qcom-venus-encoder`), zero IOMMU faults:
    - 1080p H.264 High@L4.1: 60/60 frames at **56.0 fps** (55.7 fps after runtime-PM GDSC suspend/resume, bit-exact hash `9848925032d29628`).
    - 1080p HEVC: 60/60 frames at **78.5 fps**; 720p VP8: 60/60 frames at **148.5 fps**.
    - Dumped raw NV12 frames (`1920×1088`, `stride=1920`, `3,133,440 B`) from both H.264 and HEVC converted to PNG: pixel-perfect linear NV12.
- **LineageOS 24.0 + `v4l2_codec2` integration & root-cause fixes:**
  - Enabled `TARGET_MEDIA_C2_HAL := v4l2_codec2` (`android.hardware.media.c2-service-v4l2`), `media_codecs_c2.xml` (`c2.v4l2.{avc,hevc,vp8}.decoder` + `c2.v4l2.{avc,vp8}.encoder`), `venus-{core,dec,enc}` in `modules.load`, and `qcvss8994.mbn` staging in `setup-tree.sh` (local only, never committed).
  - Rebased cleanly atop `main` `edfe8ea` (preserving AOD `#49` kernel patch `0045`, `microsoft,lab-ibb` DT, and `drm_hwcomposer` `0003`/`0004`) and built shell kernel `#137` (`vmlinuz.efi` `27faba14…`) + Android kernel `#26` (`Image` `d72d183b…`, `vmlinuz.efi` `9155c1b1…`, DTB `77515138…`).
  - **Patch `0001-defer-initial-output-until-source-change.patch` (`external/v4l2_codec2`):** defers `setupInitialOutput()` until `V4L2_EVENT_SOURCE_CHANGE` because `qcom-venus` `vdec_g_fmt()` returns `-EINVAL` in `VENUS_DEC_STATE_INIT`.
  - **Patch `0002-mmap-input-and-coalesce-csd.patch` (`external/v4l2_codec2`):** fixed both playback defects caught on the first RAM-only Android `#26` test via desk camera:
    1. *HEVC green/blocky corruption:* `v4l2_codec2` sent sub-allocated `C2LinearBlock` DMABUF slices with non-zero `data_offset` (`bytesused = offset + size`), while `qcom-venus` `helpers.c` passed `vb2_get_plane_payload()` (`bytesused`) directly as `fdata.filled_len` without subtracting `fdata.offset`, feeding ring-buffer garbage after every frame beyond frame 0. Switching non-secure bitstream input to zero-offset `V4L2_MEMORY_MMAP` (8 buffers) eliminates `data_offset` issues while keeping zero-copy `V4L2_MEMORY_DMABUF` on the NV12 capture queue.
    2. *H.264 black screen / no `SOURCE_CHANGE`:* reproduced live in shell (`-s` split-NAL mode: 0 frames / 0 fps vs 53.9 fps grouped) — Venus HFI 1.x does not trigger `SOURCE_CHANGE` when H.264 `csd-0` (SPS) and `csd-1` (PPS) are queued as standalone buffers. Coalescing Annex-B config-only CSD buffers onto the next VCL frame (and caching `mSavedCSD` across `flush()`) fixed H.264 playback and seek cleanly.
- **Deployment & unattended cold-boot verification (21:16–22:53):**
  - Built & delta-wrote `super.img` `f05900167c82332931e8ce427439ed58a4a4e4a9ba6eef7d904773a376a1ebb5` (67 MiB diff over `75015d44…`, full readback verified, `~/super-live.img` updated).
  - Synced Android `#26` to XBOOTLDR (`xbootldr-sync.sh`, all 5 files read back bit-for-bit).
  - Repacked EFIESP from a fresh live dump (`35df66d8…`, replacing only `::/EFI/cityman/cityman.dtb` `77515138…` and `::/EFI/cityman/vmlinuz.efi` `27faba14…`; 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present) → `efiesp-venus.bin` `c45e9456e10d00af8d81436c80c1f3bd4a7af025c7f1f43bb530b604bd001a76`; written via `write_efiesp.py --expect-current 35df66d8…` and read back OK.
  - Note on battery UVLO (#45): at 25–32 % charge on this aging battery, Android's early 8-core boot current sagged below UVLO (`POFF2 0x20`) until crossing `ANDROID_MIN_PCT=25` into `#137` shell; fast-charged at +680–700 mA (`session-up.sh`) to 43 % (`39.7 °C`), then cold-booted LineageOS `#26` cleanly on the first try (`boot_completed=1`, `/dev/video0` & `/dev/video1` `0660 media:camera`, AOD `lpm` sysfs `0664 system:graphics`, native 1440×2560).
  - **Android `#26` live video benchmarks (Glimpse, `top` CPU %, visually verified true-color via desk camera):**
    - **1080p60 H.264 High@L4.2:** `media.swcodec` 230–239 % (baseline SW) → **0.0 %**, `c2-service-v4l2` **21.0–22.0 %** (~11× decoder CPU drop); seek/flush clean.
    - **1080p60 HEVC Main@L4.1:** `media.swcodec` 349–364 % (baseline SW) → **0.0 %**, `c2-service-v4l2` **19.4–21.0 %** (~18× decoder CPU drop).
    - **720p30 VP8:** `media.swcodec` **0.0 %**, `c2-service-v4l2` **13.3–14.0 %**.
    - Zero IOMMU faults or Venus errors in `dmesg`; Venus returns to `runtime_status=suspended` when idle. Temporary desk camera photos deleted.

## 22 Dec 2026, 00:55–01:16: the panel held through a suspend (patch 0046, #49 step 6), the PRNG as /dev/hwrng (#33), shell RAM-only

- **00:55:19** lock taken (the perf agent had released at 00:55:11: Android #26 = Venus #42 + AOD #49, super `f0590016…`, EFIESP `c45e9456…` with shell kernel #137 and DTB `77515138…`, ~40 %). Android was up only 2 min: the reset log shows the 00:53 Android boot ended in **UVLO** (POFF2 `0x20`, `22 00 00 00 00 20 00 00  batt 41%`) after a PS_HOLD reboot at 39 %, battery at 46–47 °C (#45 at a charge above the 25 % gate). Android at 00:57: 39 %, 46.0 °C, −210 mA, input 500 mA, limits 2000/4350.
- 00:57–01:00 waited for the battery to cool in Android (46.0 → 44.0 °C, −0.2 to −0.5 A).
- **01:00:45** `adb -s cityman950xl reboot bootloader` → shell #137 (`#137 SMP PREEMPT Mon Dec 21 18:37:49 UTC 2026`, the perf agent's build; its build tree is not on this PC, so the modules below are #120-tree builds, same vermagic: they loaded, no taint other than `O`). `session-up`: 41 %, 42.7 °C, limits 2000 mA / 4350 mV (#47 not seen).
- 01:02:26 `out/aod/panel/hold-up.sh`: display-up with the hold build of the panel module (`c68035257edc0480…`, patch 0046's source, `hold_test` parameter). Panel ID `fe 87 dc` (Sergej).
- **01:02:53 hold through a display off** (`out/aod/panel/hold-run.sh`): `hold_test=1`, `lpm` 1, `fb0/blank` 1 → MDSS `runtime_status` suspended; photos at ~5 s and ~60 s show the console still on the panel (dimmer: fb blank set the backlight to 0 first, which picks the mode's dimmer level). 01:04:17 unblank: `lpm=1`, no "did not stay lit" warning, no failed power-mode read, only the usual `dsi_err_worker: status=4`.
- 01:05–01:07 FG test module (`qcom_pmi8994_fg` + `sram_cc`, `4f85e4c3a063279a…`, read-only SRAM words `0x560`–`0x57c`) in place of the session one; the charger governor stopped (input 500 mA). **SRAM `0x570` (qpnp-fg's `CC_CHARGE`) is a coulomb counter:** ~22 counts per mA·s against `current_now` over 69 s (2^28 per ~3.4 Ah, the battery's nominal capacity). `suspend-test.sh`'s hook (`/tmp/t/susp-hook.sh`, from `out/fgcc/`) read it before and after each suspend.
- 01:07:49 first `out/aod/panel/hold-susp.sh` try: `/tmp/t/suspend-test.sh` missing (the reboot wiped `/tmp`), nothing happened. Pushed it.
- **01:08:48 s2idle 30 s, `hold_test=0`, `lpm` 1** (`suspend-test.sh`, RTC wake, PMIC watchdog `keep_in_suspend`): suspended 30.9 s, `success=1`, USB alive after 1 s. Photos: **black during the suspend**, the console back after it; no warning on resume. Cause: `pm_prepare_console()` switches to the empty suspend VT at suspend entry (a 68 ms gap after the sync), fbcon draws it, and the panel held that black frame.
- **01:12:13 s2idle 30 s with fbcon unbound** (`echo 0 > /sys/class/vtconsole/vtcon1/bind`; the 68 ms gap gone): **the panel showed the console through the whole suspend** (photo ~20 s in), resume found it lit, `success=2`.
- **Draw (coulomb counter, + = charging, 500 mA input, panel in the mode):** run 1 awake +67 to +73 mA, suspended +145 mA; run 2 awake +92 to +98 mA, suspended +140 mA. s2idle takes only ~45–80 mA off the shell's idle.
- 01:14 fbcon bound again, hook removed, `hold_test` 0, governor back at 1200 mA (43 %, 37.0 °C).
- 01:14:45 `boot-shell-once` set on XBOOTLDR (in case the PRNG test reset the phone); cleared again 01:15:30.
- **01:14:51 PRNG test** (`out/rng/rng-test.sh`): dtov applied `cityman-symbols.dtbo` and `cityman-prng.dtbo` (`84cee0f362d94696…`: `qcom,prng-ee` at `0xf9bff000`, `gcc_prng_ahb_clk`, as ACPI's QBCC `QCOM241D`); `rng-core.ko` (`f390b42462412c77…`, the 6.12 hwrng core as a module) and a patched `qcom-rng.ko` (`2d095bf5e25b445b…`: `qcom,prng-ee` registers a hwrng, quality 1). `rng_current` `qcom_hwrng`, `/dev/hwrng` 10:183. No reset. 256 KiB in ~50 ms; 1 MiB pulled to the PC: 7.99981 bits/byte, χ² 270 (255 dof), ones 0.49993, serial correlation +0.0011, 12 repeated 32-bit words of 262144 (~8 expected), not compressible. The sample was deleted.
- 01:16 lock released: shell #137, charging +816 mA at 1200 mA input, 44 %, 37.5 °C, all of the above loaded RAM-only. Photos deleted.

## 22 Dec 2026, 01:17–01:30: shell kernel #139 (panel 0046, PRNG 0047, `cityman-rng.dtsi`) RAM-tested and on EFIESP (#33, #49)

- 01:17–01:21 built shell kernel **#139** from main + patch 0046 (panel hold through suspend), 0047 (`qcom,prng-ee` as a hwrng, quality 1), `cityman-rng.dtsi` (`rng@f9bff000`, `qcom,prng-ee`, `gcc_prng_ahb_clk`) and `CONFIG_HW_RANDOM=y` + `CONFIG_CRYPTO_DEV_QCOM_RNG=y` (also `HW_RANDOM_ARM_SMCCC_TRNG`, its default; no SMCCC TRNG device appears). The shell volume's counter was set to 137 first; the initramfs relink took it to #139 (`#139 SMP PREEMPT Mon Dec 21 23:21:48 UTC 2026`, `vmlinuz.efi` `bba7b2dde0f0a923…`). The perf agent's #137 build tree is not on this PC; #139 has everything #137 had (main as of 8a70790). DTB `712a2a690f7da339…`: decompiled, it differs from EFIESP's `77515138…` only by the `rng@f9bff000` node.
- 01:23:08 lock taken. 01:23:21 `reboot.sh shell` (shell #137 had msm loaded) → shell #137 at 01:24:14, session-up (48 %, 37.7 °C, limits 2000/4350).
- **01:24:32 `kexec-up.sh` → #139 RAM-only**, up at 01:25:08, session-up. Its log: no new warnings. With #137's DT (no node) the hwrng core had no device; the PRNG overlay (dtov) bound the built-in driver: `rng_current` `qcom_hwrng`, quality 1, `/dev/hwrng` reads. Display-up with #139's own modules (0046's panel driver in-tree); `out/aod/panel/hold-run.sh` again: blanked with MDSS suspended, the held frames at p99.5 33–34 against 68 driven (3 = black), unblank without a warning. Photos deleted.
- 01:27 live EFIESP read in the shell (`mmcblk1p40`, start 286720, 32768 sectors, not mounted): `c45e9456…` (the perf agent's 21 Dec image), pulled to `dumps/wpinternals/efiesp-live-0122.bin`. Repacked (`repack-efiesp.sh … --kernel`) with #139's `vmlinuz.efi` and DTB `712a2a69…` → `efiesp-cityman-k139-rng.bin` `a0ade29df11f1ad525f101a827ea94dc28169a8fc9c9d758e0c0c14db904e450`; the 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present.
- **01:28:04 `write_efiesp.py efiesp-cityman-k139-rng.bin --expect-current c45e9456…`**: written, read back `a0ade29d…`.
- 01:28:18 `reboot.sh shell` → **#139 from EFIESP** at 01:29:10: `rng@f9bff000` in the live DT, `/dev/hwrng` (`qcom_hwrng`) from boot, reads. session-up: 49 %, 37.7 °C, limits 2000/4350. 01:30 lock released (Android on XBOOTLDR unchanged: #26, super `f0590016…`).

## 22 Dec 2026, 01:30–01:56: Android kernel #27 (0046, 0047) and super `24c1fe15…`; `prng_seeder` gets `/dev/hw_random`; Glance spare bits left across a reboot, fixed in 0046 (#33, #49)

- 01:30 Android kernel **#27** built (`ANDROID=1 docker-build.sh`, counter set to 26): main + 0046 + 0047 + `cityman-rng.dtsi`; `HW_RANDOM=y`, `CRYPTO_DEV_QCOM_RNG=y` in its config. `Image` `8c4bdade95b3caad…`, `vmlinuz.efi` `c40396dd14a410ca…`, DTB `712a2a69…` (the shell's). Warnings: only modpost's unversioned `elv_*` exports and Venus' `hfi_parser.c` `%x` (both known). `setup-tree.sh` (89 modules), `build-limited.sh`: 1 min 27 s, exit 0, super **`24c1fe153367b626…`**; `make-boot-files.sh`, boot files in `out/android-boot/b27/` (ramdisk `64944289…`, cmdline unchanged).
- 01:34:13 lock (claude-main). The phone in the shell #139: 51 %, 38.5 °C. **01:34–01:40:15 `write_block.py super`** (`24c1fe15…` over `f0590016…`, `--base super-live.img`): 46 changed ranges, 67 MiB (compared in 54 s, sent in 3 s), read back `24c1fe15…`, OK; `super-written.sh`. The battery at 46.2 °C after it: waited until 40.0 °C (01:44:37), then +700 mA at 1200 mA input.
- **RAM test of Android kernel #27.** `boot-shell-once` set; 01:47:05 `kexec-android.sh go` (`OPEN_TIMEOUT=300`) → adb at 01:47:55, `sys.boot_completed` 1 at 01:48:19 (+74 s).
  - **`/dev/hw_random` exists** (`prng_seeder:prng_seeder`, `cr--------`, ueventd's rule), `rng_current` `qcom_hwrng`, quality 1. **`prng_seeder` started at early-init and runs** (pid 308, `/dev/socket/prng_seeder` created; init: "started service 'prng_seeder'"); before, it had no device. #33's goal is met.
  - Venus: `/dev/video0`, `/dev/video1`.
  - **But the panel driver refused the low-power mode:** "LAB/IBB not as Windows has them (20 24 40 01 01), no low-power mode": IBB and LAB SPARE_CTL were still at Windows' Glance value 01. Cause: the 01:25 `hold-run.sh` left `lpm` 1 and `hold_test` 1, so the 01:28:18 reboot's shutdown (msm disables the CRTC, unprepare) held the panel like a suspend and left the supplies in the Glance state; the reset and the firmware's display start put ENABLE_CTL back (0x40) but not the spare bits, through two resets.
  - ~01:52:30 the dead man's switch reset the phone as designed (POFF1 `0x04`, `batt 49%`) → the shell at 01:53:02. Before any display start: SID 3 `dc46` 40, `dc60` 01, `de60` 01.
- **0046 fixed** (`out/aod/panel/panel-microsoft-cityman.c`, module `b15137c7…` against #139's tree, W=1 clean): unprepare holds only while `system_state == SYSTEM_RUNNING` (never through a shutdown or reboot), and probe puts a leftover Glance state (both spare bits 01) back to normal in Windows' order, with a warning.
- 01:53 `session-up.sh` (49 %, 41.2 °C); display-up with the new module: **"LAB/IBB were left in the Glance state (40 01 01), put back to normal"**, then `40 00 00`; `lpm` 1 → `00 01 01`, `lpm` 0 → `40 00 00`, as before.
- **Shutdown check:** `lpm` 1 and `hold_test` Y (supplies `00 01 01`), 01:54:06 `reboot.sh shell` → the shell at 01:55:01 (POFF1 `0x02`), read before any display start: **`40 00 00`**: the reboot put the supplies back. `session-up.sh`: 49 %, 40.2 °C, limits 2000 mA / 4350 mV.
- Patch 0046 regenerated with both changes (checked: it turns 0045's file into the tested source); the tested module is `out/day1-efi/modules/panel-microsoft-cityman.ko`. Android kernel #28 building with it.
- 01:56 Android kernel **#28** built (0046 as above): `Image` `6dda01fcf014b1e8…`, `vmlinuz.efi` `f4aca9f2972784c1…`, DTB `712a2a69…`, panel module `c6924799…`. `setup-tree.sh`, `build-limited.sh` (1 min 28 s, exit 0) → super **`0171ab87dec7c8ba…`**; boot files in `out/android-boot/b28/`.
- 02:01–02:04:42 `write_block.py super` (`0171ab87…` over `24c1fe15…`): 46 changed ranges, 67 MiB, read back `0171ab87…`, OK; `super-written.sh`. 47.2 °C after it; waited until 40.5 °C (02:10).
- **RAM test of Android kernel #28.** `boot-shell-once` set; 02:10:21 `kexec-android.sh go` → adb +52 s, `sys.boot_completed` +78 s. `/dev/hw_random` (`qcom_hwrng`, quality 1), `prng_seeder` running; the panel probed with no LAB/IBB warning; `cityman-usb-host` held (so no system suspend in the doze round). Doze round (`out/rng/a28-doze.sh`): awake `lpm` 0, `40 00 00`; `input keyevent 26` → `DOZE_SUSPEND` (the display state, not a system suspend), **`lpm` 1, supplies `00 01 01`**, the AOD clock, date and lock icon on the panel (photo, deleted); `KEYCODE_WAKEUP` → ON, `lpm` 0, `40 00 00`.
- ~02:15:30 the dead man's switch reset as designed (POFF1 `0x04`, `batt 47%`) → the shell at 02:16:23; `session-up.sh`: 47 %, 42.0 °C, limits 2000 mA / 4350 mV.
- **02:16:43 `xbootldr-sync.sh`:** kernel #28's five files on XBOOTLDR (`Image` `6dda01fc…`, `vmlinuz.efi` `f4aca9f2…`, DTB `712a2a69…`, ramdisk `64944289…` and cmdline `c783e639…` unchanged), all hashed again from a fresh read-only mount; `boot-shell-once` gone.
- 02:18–02:25 the battery cooled in the shell (41.5 → 40.7 °C, 48 → 50 %). **02:25:04 `reboot.sh`** (the firmware path: systemd-boot's LineageOS entry, the shell's initramfs kexecs XBOOTLDR's #28) → adb +86 s, `sys.boot_completed` +112 s: **Android #28 from XBOOTLDR**, `/dev/hw_random` and `prng_seeder` running, USB up.

## 22 Dec 2026, 02:20–: Android sensors (#13): the mainline Sensors HAL already runs; settings, adaptive brightness

- In the shell (#139, `sensors-up.sh`): `iio:device0` `icm20x4x` (raw only, no buffer, no `sampling_frequency`), `apds9930` (`/dev/iio:device1` but no scan elements: events only), `2-000c` (AK09912: scan elements, a `trigger/`, `in_mount_matrix`), `zpa2326` (scan elements, trigger, `sampling_frequency_available`).
- **In Android #28 the mainline Sensors HAL (`vendor.sensors-mainline`, LineageOS' `hardware/mainline/common/interfaces/sensors/mainline`, in our image since the first builds through `TARGET_SENSORS_HAL ?= mainline`) already exposes all six:** `dumpsys sensorservice`: icm20x4x Accelerometer and Gyroscope (poll, ≤50 Hz), ak09912 Magnetometer (buffer capable), zpa2326 Pressure, apds9930 Light and Proximity (poll), the composite Device Orientation (qcom-common's legacy-SoC default) and AOSP's fusion sensors. Accelerometer flat on the desk ≈ (0.0, 0.06, 10.78) m/s² (raw Z 18020 × 0.00059855: 1.10 g; the offset or the scale is ~10 % off, to be told apart face down). Its log: 0 configuration files, backends iio, input, mock; **two mock sensors registered as real** (Mock Temperature, Mock Humidity: types no hardware here provides); *"apds9930 Proximity: unknown proximity near level, the sensor will always report 'far'"*; all mount matrices identity (none in the DT; the AK09912's `in_mount_matrix` is identity too). Windows' MainOS hives hold no sensor orientation (the ADSP's sensor registry does).
- `android/device/microsoft/cityman/sensors/sensors.conf` → `/vendor/etc/sensors/`: `backends = iio`, `iio.apds9930.proximity_near_level = 400` (16 Dec: ~76–86 uncovered, 1023 covered). `vendor.sensors.wait_for_sensors=6`, `…_timeout_ms=10000` (qcom-common asked for 1 within 30 s). Frameworks overlay: `config_automatic_brightness_available`, a simple lux → backlight curve in the sensor's own lux (it reads ~23 in the lit office: levels 1–2000 lux, backlight 10–255). The mount matrices wait for a pose test with the phone in hand (`tools/android/root/imu-poses.sh`, `tools/android/imu-poses.py`).
- Build: `setup-tree.sh`, `build-limited.sh` (14 min 54 s: the overlay change reran the framework's resource steps), exit 0 → super **`7b5bc5e44a246d35…`** (kernel #28 unchanged). 02:45:04 `adb reboot bootloader` → the shell at 02:46:09, `session-up.sh` (46 %, 42.5 °C). **02:47–02:52:19 `write_block.py super`** (`7b5bc5e4…` over `0171ab87…`): 45 changed ranges, 68 MiB, read back `7b5bc5e4…`, OK; `super-written.sh`. 42 %, 48.2 °C after it: charging in the shell before the RAM test.
- 02:53–03:20 charging in the shell (the governor held 500 mA until 40.0 °C, then +690 mA): 53 %, 40.0 °C.
- **RAM test (kernel #28, super `7b5bc5e4…`):** `boot-shell-once`; 03:23:15 `kexec-android.sh go` → adb +53 s, `sys.boot_completed` +77 s. **The HAL: "Loaded configuration file /vendor/etc/sensors/sensors.conf", backend list (configuration) iio only, "apds9930 Proximity: proximity near level 400 (configuration)", "Found the 6 expected hardware sensor(s) after 19 ms"**; `dumpsys sensorservice`: the six, Device Orientation and AOSP's virtual sensors, **no mock sensors**. Raw prox 76 (far), lux 0 (dark office). `dumpsys display`: `mAutoBrightnessAvailable= true`, `SimpleMappingStrategy`, our levels. Adaptive brightness on for 6 s (`settings put system screen_brightness_mode 1`): `mCurrentScreenBrightness=0.0354` (backlight 10, the 0-lux level), then back to manual as it was (`screen_brightness` 20).
- ~03:28:20 the dead man's switch reset as designed (POFF1 `0x04`, `batt 50%`) → the shell at 03:29:11; `session-up.sh`: 50 %, 41.2 °C, limits 2000 mA / 4350 mV.

## 22 Dec 2026, 03:36–04:23: the PMIC watchdog covers the jump into Android (#46): initramfs arm, `cityman-wdfeed`, `watchdog.open_timeout=180`; shell #141 on EFIESP

- Before (Android #28 from XBOOTLDR, read as root): `watchdogd` holds `/dev/watchdog` (APSS `qcom_wdt`, watchdog0); nothing opens watchdog1 (`pm8916-wdt`); PON `0x857` (PMIC_WD_RESET_S2_CTL2) **`00`: the PMIC watchdog was off**, so a boot that stalled after the kexec (#46, 20 Dec: 1.5 h dark and off USB) had nothing to reset it but the APSS watchdog, which the kernel feeds for ever until `watchdogd` opens it.
- Ported from `wip/watchdog-cover` (62b7570), without its patch 0015 (the feeder leaves the watchdog armed through a shutdown instead):
  - **shell initramfs** (`tools/linux/initramfs/init`, `boot_android`): `insmod /lib/modules/pm8916_wdt.ko`, the device found by its driver link, `watchdog -F -T 127 -t 5` on it, then `cityman-kexec`; on a failed jump it is killed (magic close) and unloaded. `build-day1-efi.sh` puts `pm8916_wdt.ko` in the initramfs next to the fuel gauge.
  - **Android:** `cityman-wdfeed` (vendor, from `post-fs` right after the module load): finds the `pm8916-wdt` device, timeout 60 s, a keepalive every 10 s; on SIGTERM it sets 127 s and exits without the magic close. `BoardConfig.mk`: `watchdog.open_timeout=180` (cmdline `eefae434…`). `kexec-android.sh`'s note: with the feeder its dead man's switch only fires for a boot that never reaches post-fs.
- Builds: shell kernel **#141** (`vmlinuz.efi` `f12eee95552ad027…`, DTB `712a2a69…` unchanged; initramfs with `pm8916_wdt.ko`, `qcom_pmi8994_fg.ko`); LineageOS (15 min) → super **`b5a6f822e1236810…`**.
- 03:39:24 `adb reboot bootloader` → shell #139, session-up (47 %, 43.0 °C). 03:40:41 `kexec-up.sh` → **#141 RAM-only** at 03:41:17: the shell path does not arm (as meant), session-up's own `pm8916_wdt` loads.
- 03:56–04:00:44 `write_block.py super` (`b5a6f822…` over `7b5bc5e4…`): 42 changed ranges, 99 MiB, read back OK; `super-written.sh`. `xbootldr-sync.sh` with the new `cmdline.txt` (`eefae434…`; Image, ramdisk, DTB unchanged), read back. 46.7 °C → waited to 40.7 °C.
- **RAM test of the whole path:** 04:05:33 `kexec-linux.sh go cityman.boot=android` (#141's initramfs → Android #28 from XBOOTLDR) → adb +63 s, `boot_completed` +89 s. *"cityman-wdfeed: feeding /dev/watchdog1, timeout 60 s, every 10 s"* at 12.3 s, `watchdogd` at 28.7 s; open: `cityman-wdfeed /dev/watchdog1`, `watchdogd /dev/watchdog`; PON `854` `3c` (60 s), `857` `80` (enabled).
- **Bite test:** 04:07:48 (uptime 113.6 s) `setprop ctl.stop cityman_wdfeed` (as root): init kills it outright (no SIGTERM line, the timer stayed 60 s) → adb gone at +62 s (04:08:50), the shell at 04:09:34: **PMIC bite, POFF1 `0x04`** in `resets.log` (`batt 50%`), and the initramfs stayed in the shell (#139 from EFIESP, the last-bite rule).
- 04:10 session-up; live EFIESP read: `a0ade29d…` (= `efiesp-cityman-k139-rng.bin`, unchanged). `repack-efiesp.sh --kernel` → **`efiesp-cityman-k141-wd.bin` `b1db7c5046efefbf3af9e5866430675c48edd3abd378ccaebc6e5299c0ed0373`**: of 158 files only `EFI/cityman/vmlinuz.efi` differs, `SbcpFlightPolicy.p7b` present. **04:10:54 `write_efiesp.py … --expect-current a0ade29d…`**: written, read back `b1db7c50…`.
- 04:11:09 `reboot.sh shell` → **#141 from EFIESP** at 04:12:01. Before session-up, the initramfs's arm snippet by hand (`out/rng/wd-arm-test.sh`, the module not loaded yet): "PMIC watchdog armed (/dev/watchdog1, 127 s)", PON `854` `7f`, `857` `80`; after the kill (magic close) and `rmmod`: `857` `00`. session-up: 50 %, 41.2 °C, limits normal.
- **The real path:** 04:12:27 `reboot.sh` → systemd-boot's LineageOS entry → #141's initramfs → Android: adb +90 s, `boot_completed` +110 s; the feeder at 12.3 s, both watchdogs open, `857` `80`. Watched 6 min (uptime 465 s, past the 180 s open timeout): no reset.
- **Reboot from Android:** 04:21:12 `adb reboot` → Android again, adb +100 s, `boot_completed` +122 s (a bite would have kept it in the shell). The previous boot's log: *"cityman-wdfeed: SIGTERM: timeout 127 s, left armed for the shutdown"*, then the core's *"watchdog1: watchdog did not stop!"* (the intended exit without magic close); the reset came first.
- Not tried: an Android system suspend with the feeder holding the watchdog open (upstream's `pm8916_wdt_suspend` stops an opened watchdog and starts it at resume; owner at the phone).

## 22 Dec 2026, 04:23–04:41: a reset in Android (#44), back to the shell; the camera's I2C (CCI) up RAM-only, the rear flash IC found ("Hill", Microsoft's), torch from the shell (#17)

- 04:23 (after the 04:21 `adb reboot`): adb gone; back at 04:24:53 with uptime 49 s: a reset ~2 min into that boot, `resets.log` POFF1 **`0x02`** (PS_HOLD, `batt 42%`, 47 °C), not a PMIC bite; `audio-state` was `skipped` (the guard did its job). Commented on #44 (parked). 04:25:52 `adb reboot bootloader` → shell #141, session-up: 44 %, 45.7 °C, the firmware's warm limits (950 mA / 4240 mV); charging in the shell (chg-watch at 500 mA until ≤ 40 °C).
- **Which flash IC** (*Windows*, *ACPI*, from the 15 Dec backup's MainOS, read-only: `extract-mainos.ps1` → `dumps/w10m/files/flash/qccamflash8994.sys`):
  - ACPI `FLSH` (QCOM244B, no resources) → service `qcFlash` = `qccamflash8994.sys`, the rear flash. It identifies its IC over I2C: register 0x00 at 8-bit 0x60, then 0x50, two tries each (`0x406304`), and dispatches on the ID (`0x406390`): 0x16 Hill, 0x12 Mansell, 0x03 Rosberg, 0x15/0x65 and 0x34/0x64 two more families (Hakkinen, Prost), 0xfe the PMIC path.
  - ACPI `FLHT` (QCOM244C, PMI8994's flash interrupts) → `qcFlashTertiary` = `qccamflashtertiary8994.sys`: the iris camera's (CAMT) flash; `SOFTWARE\OEM\MMO\Camera\TFF` has `Module 7`, `PMICType 1`, and the driver has "tff_ir1_assist_current". So **PMI8994's flash block drives the iris scanner's IR LED, not the rear flash.** CAMT also votes PMI8994's BOB (BOOST_BYPASS1_B) at 4 V.
  - The bus: ACPI `CAMP` (QCOM245E) = the CCI, `0xfda0c000` (0x4000), GSI 0x52 (SPI 50). Its PEP power-up: footswitch `VDD_CAMSS_TOP`, LDO2 1.25 V, `camss_top_ahb`, `camss_ahb`, `camss_cci_cci_ahb`, `camss_csi0_ahb`, `camss_cci_cci` clocks, **LVS1 1.8 V** (CAMS, CAMF, CAMT vote it too), TLMM 17–20 function 1 (`cci_i2c0/1`), 21 (`cci_timer0`), a PM MPP as digital input.
- `tools/linux/dtso/cityman-cci.dtso`: the CCI as `qcom,msm8974-cci` (19.2 MHz, msm8974's timings, as downstream's msm8994), `CAMSS_TOP_GDSC`, the four clocks, the pins, both buses at 100 kHz. Mainline `i2c-qcom-cci` built as a module (not in our config). 04:33 first try (boot-shell-once set): the CCI probed (its reset interrupt arrived, buses i2c-6/i2c-7) but every transfer timed out, and `lvs1` stayed **disabled**: a `regulator-fixed` with `vin-supply` and `regulator-always-on`, added by an overlay, never enabled its supply (use count 0). New `tools/phone/kmod/reg_hold` (enables a `vdd-supply` at probe) in its place: "vdd on (1800000 uV)", and transfers now NACK instead of timing out (the bus's pull-ups are on LVS1).
- **Scan** (pure one-byte reads, 0x08–0x77, both buses): **master 0 (i2c-6) 0x30 answers** (= 8-bit 0x60), **master 1 (i2c-7) 0x3e** (8-bit 0x7c, reads 0x00, unknown). Register 0x00 at 0x30, read as Windows does (pointer write, then read), three times: **`0x16` = Hill**. Registers 0x00–0x0f: `16 02 50 50 50 cc 62 8f a0 00 00 00 00 00 00 00`.
- **Hill's torch** (*Windows*, `Hill_SetAssistLight` `0x409a00`, I2C write `0x4059c8`, cache `0x405aac`, flush `0x405b34` writes ascending): off = reg 8 ← 0x03; on = 2, 3, 4 ← 0xc0 (one per LED, logged as power 6/6 each, 18/18 total), 5 ← 0x19, 6 ← 0, 7 ← 0, 8 ← 0x06. Its power events: off 8 ← 0x03 then 5 ← 0x04; on reads the LED module's NVM, then 5 ← 0x00. The NVM is read through 8 ← 0x05 and 0x0a/0x0b/0x0d (0xa7): not touched.
- **04:38 torch, 2 s, Windows' values, a background guard writing 8 ← 0x03 at 5 s:** battery current +690 mA (charging) → **+533 mA while on** (~157 mA drawn), 08 = 0x06, status 09 = 0x00, 0x0c = 0x00; off → +694 mA, 08 = 0x03; regs 02–07 put back. The desk camera sees only the screen (the flash faces the desk): frames deleted. 04:40 `tools/phone/hill-torch.sh on 1`: 692 → 532 → 690 mA, the same. CCI, dtov and reg_hold unloaded after each (LVS1 back off). Brightness and whether all three LEDs light: for the owner's eyes.
- 04:43–04:47 **`tools/phone/kmod/hill_led`** (an I2C driver for Hill: ID check at probe, Windows' torch sequence, LVS1 as `vio-supply` held only while the torch is on, `max_on_ms` auto-off, off at remove and shutdown) with `tools/linux/dtso/cityman-hill.dtso` (`flash-led@30`, `microsoft,hill`, under the CCI's `i2c-bus@0`). Our kernels have no LED class (`CONFIG_NEW_LEDS` unset), so the module test uses a `torch` attribute on `6-0030`. `tools/phone/hill-up.sh`: *"hill-led 6-0030: Hill flash, ID 16 rev 02"*; `torch` 1 → battery +691 → **+503 mA**, LVS1 enabled (1 user); 0 → +678 mA, LVS1 disabled. `max_on_ms=5000`: on, 2 s +531 mA, 7 s +691 mA and `torch` 0 (*"torch on for max_on_ms, turning it off"*). `rmmod hill_led` while lit: off (+691 mA). Unloaded.
- **The kernel side (#17):** patch **0300** `leds-ms-hill` (the module above in-tree, LED class only: `white:torch`, brightness 0/1, `max_on_ms`), `cityman_day1.config` `CONFIG_I2C_QCOM_CCI=m`, `CONFIG_NEW_LEDS=y`, `CONFIG_LEDS_CLASS=y`, `CONFIG_LEDS_MS_HILL=m`, and `tools/linux/dts/cityman-cci.dtsi` (the CCI, its pins, `flash-led@30` with `vio-supply` LVS1; inert until the modules load). Shell kernel **#143** (`vmlinuz.efi` `a5e54d480d28f436…`, DTB `6e9594bf55643876…`).
- 04:47:35 `kexec-up.sh` → #143 RAM-only (the running DT, plus the cci and hill overlays): *"leds-ms-hill 6-0030: Hill flash, ID 16 rev 02: torch as white:torch"*; `brightness` 1 → +693 → +532 mA, 0 → +692 mA; `max_on_ms=5000` turned it off by itself; unloaded.
- 04:48 live EFIESP read: `b1db7c50…` (= `efiesp-cityman-k141-wd.bin`). `repack-efiesp.sh --kernel` → **`efiesp-cityman-k143-cci.bin` `052397beafc5cf28c1148b37b088de9acaca2b386a9773ffcd69e7f0be887916`** (of 158 files only `vmlinuz.efi` and `cityman.dtb` differ, `SbcpFlightPolicy.p7b` present). **04:49:15 `write_efiesp.py … --expect-current b1db7c50…`**: read back `052397be…`.
- 04:49:26 `reboot.sh shell` → #143 from EFIESP at 04:50:24; session-up: 49 %, 39.5 °C, limits back to 2000 mA / 4350 mV. `flash-led@30` in the live DT; `insmod i2c-qcom-cci.ko leds-ms-hill.ko` (no overlay): `white:torch`, 1 → −56 → −196 mA, 0 → −57 mA; unloaded.

### 22 Dec 2026, 04:55–05:36: the rear flash in Android's Quick Settings (#17)

- **Android kernel #29** (`ANDROID=1 docker-build.sh`): #28 + patch 0300, `i2c-qcom-cci` and `leds-ms-hill` as modules (the LED class was already on in `android.config`). Image `4f66b128082043e7…`, `vmlinuz.efi` `16873fe331c6a3a8…`, DTB `6e9594bf…` (the shell's). `cmdline.txt` unchanged (`eefae434…`).
- **A torch-only camera provider** (`android/device/microsoft/cityman/camera/`, AIDL provider V1 + device V1, `ICameraProvider/internal/0`, user `cameraserver`): one camera, `device@1.1/internal/0`, back-facing, `android.flash.info.available`, hardware level EXTERNAL, a minimal consistent static metadata (640×480 outputs it never produces); `open()` returns OPERATION_NOT_SUPPORTED; `setTorchMode` writes `/sys/class/leds/white:torch/brightness`. It sends `torchModeStatusChange` from its own thread, in order: cameraserver turns the torch off while it sets the device up, possibly under its provider lock, which its torch callback takes. `android.hardware.camera.flash` comes from our own permission file (SystemUI offers the flashlight only with it). `modules.load` + `i2c-qcom-cci leds-ms-hill`; `setup-tree.sh` keeps the test modules `reg_hold` and `hill_led` out. device/mainline's ueventd already makes `*:torch*` `brightness` 0664 group `camera`.
- Build (14:52) → **super `223174cd3f49e2810254c56d5869f368fcff84983bd3da154030b4f18b6afa22`**, written 05:13:31–05:19:41 by `write_block.py` over `b5a6f822…` (99 MiB of changed chunks, read back OK); `super-written.sh`.
- 05:20:04 `reboot.sh shell` → a fresh shell (#143) at 05:20:58, session-up (58 %, 44 °C after the write). Alpine tools, #29's Image, `ramdisk.img` (`64944289…`) and `cmdline.txt` to `/tmp/alt/android`. Waited for the battery: 41.0 °C at 61 % (05:31; it did not drop further while charging at 1200 mA; a kexec, so not #47's case).
- **RAM test:** `boot-shell-once` set; 05:31:47 `kexec-android.sh go` → adb +44 s, `sys.boot_completed` +72 s. Both modules loaded, `white:torch` on `6-0030` (`cameraserver camera 0664`). cameraserver: *"Enumerating new camera device: device@1.1/internal/0"*, *"ready with 1 camera devices"*, torch AVAILABLE_OFF; `dumpsys media.camera`: one device, *"Has a flash unit: true"*. SystemUI's FlashlightRepository: `LoadedSuccessfully(cameraId=0, defaultLevel=1, maxLevel=1)`.
- The tile list (`sysui_qs_tiles`) had been stored at the setup without `flashlight`, and SystemUI writes its own list back over `settings put`: `cmd statusbar set-tiles` with `flashlight` after `bt` put it in. **05:34:54 a tap on the Flashlight tile: `brightness` 1, battery −148 → −324 mA (~170 mA, Windows' torch ~157 mA), cameraserver "Torch for camera id 0 turned on for client PID <SystemUI>"; 05:35:04 a second tap: off, −169 mA.**
- Battery 59 %, 43.5 °C in Android afterwards; XBOOTLDR still has #28 (with super `223174cd…`'s modules), `boot-shell-once` armed.

### 22 Dec 2026, 05:40–05:45: XBOOTLDR gets Android kernel #29; the rear camera's sensor identified (#16)

- 05:40:42 `adb reboot bootloader` (40.5 °C) → the shell (#143) at 05:41:45; session-up: limits 2000 mA / 4350 mV (no #47). `resets.log`: PON 0x21, POFF1 0x02 (the reboot), 59 %. `boot-shell-once` is still on XBOOTLDR (the misc message took this boot).
- **05:42:09 `xbootldr-sync.sh`**: `cityman/android/Image` = #29 (`4f66b128…`), `ramdisk.img` `64944289…`, `cmdline.txt` `eefae434…`, read back from a fresh read-only mount. (`vmlinuz.efi` there is still #28's; the boot path uses `Image`.)
- **The rear camera module powered up as Windows does** (new test module `tools/phone/kmod/cam_power` + overlay `tools/linux/dtso/cityman-camrear.dtso`, run by `tools/phone/cam-probe.sh`): Windows' PEP for ACPI `\_SB.CAMS` (D0) is LDO23 2.85 V, LDO29 2.85 V, LDO25 1.15 V, LVS1, the CSI0 clocks, `camss_mclk0` at 9.6 MHz on GPIO 13 (function 1), 25 ms; no reset GPIO. The DT's `vreg_l23a_2p8`, `vreg_l29a_2p8`, `vreg_l25a_1p1` have exactly those voltages. Live: *"l23 on (2850000 uV)", "l29 on (2850000 uV)", "l25 on (1150000 uV)", "lvs1 on (1800000 uV)", "clock mclk at 9600000 Hz", "powered up"*; the load rose ~52 mA; rmmod: *"powered down"*.
- The first try at 05:42:51 hung in its scan: with no driver holding LVS1 the CCI's pull-ups are off and every read times out (*"master 1 queue 1 timeout"*); the script now scans after the power-up only, against the addresses known with LVS1 alone (0x30 on master 0, 0x3e on master 1).
- **Powered, a new address answers on CCI master 1 (`i2c-7`), not master 0 (the flash's): 0x10.** Its identification block (16-bit register addresses, 8-byte reads: the CCI refuses longer ones, *"Operation not supported"*): `0000: ea ca 05 0a 0a ff 01 00`, `0008: 00 40 01 00 00 00 00 00`, `0010: 11 00 05 0b 06 00 02 30`, `0018: 10 0b 01 00 …`. As SMIA/CCS: module model `0xeaca`, revision 5 (minor 0x11), module manufacturer 0x0a, SMIA version 0x0a (1.0), pixel order 1, data pedestal 64; **sensor model `0x0230`, revision 0x10, sensor manufacturer 0x0b (Sony), firmware 1: a Sony IMX230** (*Live*). Windows drives it with Nokia's generic SMIA++ driver (`qccamrearsensor_primarySMIApp8994.sys`, `cam_drv_SMIApp`), which also loads an OIS firmware and runs a gyro: 0x3e on the same master, answering with LVS1 alone, is likely the module's OIS controller (*not verified*).
- Battery 60 %, 41.0 °C (charging at 1200 mA).

### 22 Dec 2026, 05:46–05:56: the front camera not found; the real boot of Android #29; the charger's input limit cycling in Android (#51)

- **Front camera (#16):** Windows' PEP for `\_SB.CAMF` (D0): LDO17 2.8 V, LVS1, the CSI2 clocks, `camss_mclk2` at 9.6 MHz on GPIO 15 (function 1), then GPIO 104 high (a GPIO), 3 ms; off: GPIO 104 low first. ACPI CAMF has CSID2 `0xfda08800`, CSIPHY2 `0xfda0b400`, SPI 53, and depends on CAMS (`_DEP: CAMP, PEP0, CAMS`). `cam_power` got an optional `enable-gpios` (high after the clock, low first at removal); `cityman-camfront.dtso` (GPIO 104 is free in our DT; GPIO 15 is `cam_mclk2`). Live: *"l17 on (2800000 uV)", "lvs1 on", "clock mclk at 9600000 Hz", "enable line high", "powered up"*, but **no new address on either CCI master**, front alone or with the rear module powered first (`cam-probe.sh camrear camfront`: only the IMX230 at 0x10, its ID unchanged). The front driver (`qccamfrontsensor_secondarySMIApp8994.sys`) is SMIA++ too and handles XSHUTDOWN and "changeable cci address"; something it needs is still missing. Windows' module configs are `Windows\System32\Drivers\<maker><model><rev>.dcc`: `0AEACA05.dcc` is the rear module (maker 0x0a, model 0xeaca, rev 5); the other families (`0A2140xx`, `0C0861xx`, `104541xx`) are candidates for the front and iris modules (extracted to `dumps/`, binary).
- **Real boot of Android #29:** 40.5 °C, 62 %; `boot-shell-once` removed from XBOOTLDR; `reboot.sh` → adb +87 s, `sys.boot_completed` +113 s; kernel #29, `vendor.camera-provider-cityman` and `cityman_wdfeed` running; `sysui_qs_tiles` kept `flashlight`; charge limits 2000 mA / 4350 mV (no #47). **The Flashlight tile again: −467 → −682 mA (LED 1), off: LED 0.**
- **#51:** the screen on, the USB input limit read 300 mA and the phone lost ~520 mA. Screen off (doze; `KEYCODE_POWER`; the `cityman-usb-host` wakelock keeps it out of suspend): the input limit cycles about every 45 s between 3000 mA (~20 s, +1040 to +1070 mA) and 300 mA (~25 s, −325 mA), so the phone charges on average. Nothing of ours writes the charger in Android (the heal script reads `usb_type`, the FG driver is read-only): the charger's own AICL. adb stayed up.
- Android left running in doze, 61 %, 42.0 °C (05:55).

### 22 Dec 2026, 06:00–06:50: the Venus H.264 encoder (#42): three faults, kernel patches 0603/0604 and v4l2_codec2 patch 0003; hardware screen recording works (RAM test)

- **Symptom:** `screenrecord` (and the Quick Settings Screen record tile) fails: *"unable to start codec"*; v4l2_codec2's encoder logs *"Failed to set format (NM12)"* twice (harmless: it falls back to NV12), then *"Failed to create V4L2 input buffers"*.
- **`tools/phone/venus-enc-probe.c`** (new, static, built in an arm64 Alpine container; run as root with `tools/android/root.sh`) replays the HAL's setup ioctl by ioctl. **REQBUFS failed with EINVAL in every configuration** (MMAP or DMABUF, 720×1280 or 1280×720, VBR or CBR), with nothing in the kernel log.
- **Fault 1, patch 0603:** `venc_set_properties()` sends `HFI_PROPERTY_PARAM_VENC_H264_TRANSFORM_8X8` for every H.264 session, but only the 4xx packetizer packs it; the 1xx one (MSM8994's `HFI_VERSION_1XX`) returns -EINVAL, so `venc_init_session()` fails inside REQBUFS. 0603 sends it to 4xx/6xx only. Android kernel #30 (#29 + 0603) built; **RAM test without a reboot:** `venus_enc` has no users, so `rmmod venus_enc` + `insmod` of the new module in the running Android #29 (as root). REQBUFS then succeeds and the probe encodes 30 frames of 1280×720 over MMAP: 30 buffers out, one IDR (SPS profile 100) then P frames, in sequence.
- **Fault 2, patch 0604:** with 0603, screenrecord got further, then *"VIDIOC_QBUF failed"* on the bitstream queue; vb2's debug log (`videobuf2_common` `debug=1`): *"__prepare_dmabuf: failed to attach dmabuf"* (`vb2_dc_attach_dmabuf()`'s -EFAULT: the DMABUF is smaller than the plane). `venc_g_fmt()` recomputes the bitstream `sizeimage` from the frame size (1 MiB at 720p) and ignores the 2 MiB S_FMT settled on (`inst->output_buf_size`), which REQBUFS allocates and requires; the HAL sizes its DMABUFs from G_FMT. 0604 starts G_FMT from `output_buf_size`. With it the bitstream QBUFs pass.
- **Fault 3, the firmware's static bitstream buffers:** the first frame then crashed the encoder firmware: *"SFR message from FW: QC_IMAGE_VERSION_STRING=VIDEO.VE.1.10-00038, Err_Fatal - …\venus\utils\src\vbuffer.c:1322"*, *"System error has occurred, recovery failed to init HFI"* twice, then *"(recovered)"* (no phone reset, adb up throughout). Bisected with the probe, which got options for every difference from the HAL (an `strace` of the HAL's ioctls and a debug `venus-enc` module logging each queued buffer and each HFI property showed the rest identical): DMABUF input from the system heap or from msm GEM objects (minigbm's), DMABUF bitstream buffers from either, 2 MiB bitstream buffers, the crop (S_SELECTION), the HAL's late controls and S_PARM 60, its timestamps, profile/level set after REQBUFS, random-noise frames (1.3 MB I-frames): all encode. **Only DMABUF bitstream buffers first queued after STREAMON crash it** (`-m dmabuf -i heap -c heap -O`; the same without `-O` encodes). venc never switches the firmware to dynamic buffer mode (only vdec calls `venus_helper_set_dyn_bufmode()`), so on HFI 1xx the encoder's bitstream buffers are static: `session_register_bufs()` registers them once, at STREAMON, from the buffers vb2 has already initialized (MMAP: all of them, at REQBUFS; DMABUF: only those queued before). v4l2_codec2 queues its bitstream DMABUFs after STREAMON and fetches a new C2 block for each, so the firmware gets unregistered buffers.
- **Fix in the HAL, `android/patches/external/v4l2_codec2/0003`:** MMAP bitstream buffers (registered at STREAMON, never changing); `dequeueOutputBuffer()` copies each encoded frame into the C2 block fetched for it (a few KB to a few hundred KB per frame). A kernel alternative (registering late DMABUFs mid-session) would also have to handle re-attached IOVAs and a firmware that may refuse SET_BUFFERS while running.
- **RAM test of 0003** (only `libv4l2_codec2_v4l2.so` built, `7ae99f20…`, bind-mounted over `/vendor/lib64/`'s as root, the HAL service restarted): `screenrecord` exits 0. 1280×720 of the static lock screen: one frame, true colour. 720×1280 at 8 Mbit/s with the shade pulled down and up three times: 2.79 MB, **71 frames decoded on the PC** (OpenCV/FFmpeg) over 5.5 s, clean; `c2-service-v4l2` and `media.swcodec` at 0 % CPU. FFmpeg warns *"number of reference frames (0+2) exceeds max (1)"* (the firmware's SPS says one reference frame) and decodes every frame. The recordings and frames were deleted after the check.
- 06:37–06:46 full build: Android kernel **#31** (#29 + 0603 + 0604; #30 was the 0603-only build whose module was swapped in above), the HAL with `0003`: **super `51dace2f89f2d06aec5e12ecc06b2f512a5c6472db6035094200ed9a64241760`**; boot files kept in `out/android-boot/b31` (Image `6401a99a…`, `vmlinuz.efi` `f7b2ffb1…`; DTB `6e9594bf…`, ramdisk `64944289…`, cmdline `eefae434…` unchanged).
- The battery held ~41.5 °C in Android while it charged (#51's ~+1 A phases); at 07:01:59 a reading of 40.7 °C → `adb reboot bootloader` → **shell #143 at 07:02:46**; `session-up.sh`; 66 %, 40.7 °C, limits 2000 mA / 4350 mV.
- **07:03:01–07:09:12 `write_block.py super`** over `223174cd…`: 43 changed ranges, 92 MiB, read back OK; `super-written.sh`. `xbootldr-sync.sh`: kernel #31's five files, read back (Image `6401a99a…`). **The write heated the battery to 47.0 °C** (40.7 before; the SoC zones 55–64 °C); the governor's 45 °C back-off held the input at 500 mA; it cooled ~1 °C a minute.
- 07:14:42 at 40.7 °C: `reboot.sh` → **Android #31: adb 07:16:16, `sys.boot_completed` 07:16:41**; the codec HAL, the camera provider and `cityman_wdfeed` running; charge limit 2000 mA (no #47); 63 %, 46.2 °C right after the boot (−1 A while it booted).
- **Screen recording in the real boot** (no bind mount, no module swap): 720×1280, 8 Mbit/s, the shade pulled twice: `screenrecord` exits 0, 2.8 MB, **103 frames over 4.2 s decoded on the PC**, no firmware error. The recording was deleted. Screen off afterwards.

### 22 Dec 2026, 08:17–08:45: an Android charge governor (#51, owner OK)
- 08:17 (Android #31, screen on, read-only): the USB input limit in force held **500 mA** (the firmware's, CDP port) for 2 min while the battery lost **~550 mA**, "Charging"; 63 → 58 % in the hour since the boot. The owner OK'd ("ok let's go") an Android version of the shell's `chg-watch` with the same guards.
- **`chg_icl` reworked** (`tools/phone/kmod/chg_icl`): `ma` is now a writable parameter (`echo 1200 > /sys/module/chg_icl/parameters/ma`; a write that would not change `IL_CFG` writes nothing), `insmod ma=N` still works for the shell; only 500/900/1200 (1500 dropped: it collapsed the PC port on 16 Dec); a read-back check after the write; a read-only `regs` parameter (CMD_IL, IL_CFG, ICL_STS_1/2, INPUT_STS, RT_STS, the APSD result). Built against both kbuild volumes (Android #31 `6401a99a…`, shell #143 `a5e54d48…`).
- **RAM test in Android #31** (module and script from `/data/local/tmp`, as root through `root.sh`): before, `CMD_IL 07` (high-current mode, USB51, ICL override), `IL_CFG 04` (500 mA), `ICL_STS_1 24` (AICL done at 500), `IDEV_STS 80` (CDP): steady, no 3000/300 swing this time (screen on). `echo 1500` refused; **`echo 1200`: `IL_CFG 0d`, AICL reran to 1200 in ~25 s (`ICL_STS_1 2d`) and the battery went from −120 to +600 mA with the screen on** (38.7 → 40.0 °C in 90 s).
- **`cityman-chg-watch.sh`** (`android/device/microsoft/cityman/init/`, a vendor service started at post-fs; state `debug.cityman.chg_state`, log `cityman-chg:` in the kernel log): 1200 mA on a CDP or DCP port, 500 on anything else or with no USB; 500 at ≥ 45.0 °C or the charger's soft limits (Warm/Cool), back up at ≤ 40.0 °C; 500 and idle for the boot on > 4.40 V, any other health, a failed reading or write; `debug.cityman.chg_ma` 500/900/1200/0 live; `/metadata/cityman/chg-off` off from the next boot; SIGTERM → 500. It rereads `IL_CFG` every 5 s and logs and undoes any other change. Tested for a minute: up at 1200; a write of 900 behind its back logged and undone within 5 s; `chg_ma` 900 → 0 → unset gave 900, 500, 1200; SIGTERM left 500 and exited. The charger was left at 500 after the test (nothing watching).
- `setup-tree.sh` now ships `chg_icl` to `/vendor/lib/modules` (not in `modules.load`: the governor loads it); the shell's `chg-watch.sh` defaults to 1200.

### 22 Dec 2026, 08:42–09:16: MSM8994 interconnect scaling (#41), RAM-only in the shell (`vendor/wt-icc`, kernel #145)

- **Driver and patches (`icc-msm8994` worktree):**
  - `0700`: `drivers/interconnect/qcom/msm8994.c` (`qnoc-msm8994.ko`) — SMD-RPM interconnect provider for all 6 NoCs (`bimc`, `cnoc`, `mnoc`, `ocmemnoc`, `pnoc`, `snoc`) derived from MSM8994 PEP ICB tables (NoC/BIMC QoS MMIO untouched).
  - `0701`: `drm/msm/mdp5` drops its `mdp0-mem`/`mdp1-mem`/`rotator-mem` votes (`icc_disable()`) on `mdp5_disable()` and restores them on `mdp5_enable()`.
  - `0702`: `drm/msm/a4xx` skips its permanent max-rate `gfx-mem` vote when the GPU's `operating-points-v2` table provides `opp-peak-kBps`, letting devfreq/OPP scale BIMC bandwidth dynamically.
  - `cityman-icc.dtso` + `tools/phone/icc-up.sh`: RAM-only DT overlay attaching the 6 NoCs plus `&mdss`, `&gpu` (with per-OPP `opp-peak-kBps` 0–12,421,600 kB/s), and `&venus` links.
- **First RAM-only kexec (08:42–08:46):** `#145` (`Image` `01ca5d279b3aadfc…`) booted at 08:44:39, then RNDIS dropped (`ConnectionResetError` → Windows `0x0000003b` BSOD at 08:47:39); the 127 s PMIC watchdog bit once cleanly (`POFF1 0x04` in `resets.log`, `batt 57%`) and returned to stock shell `#143`.
- **Live verification on `#145` (08:57–09:07, *Live*):**
  - Pre-ICC baseline (`#143` / `#145` pre-overlay, efifb console on): `mmss_mmssnoc_axi_clk` = `300 MHz`, `ocmemgx`/`mmssnoc_ahb` = `INT_MAX`; battery charging `+677`–`+691 mA` at 1200 mA USB input (`−40 mA` at 500 mA USB input).
  - First `icc-up.sh` pass: all 6 NoCs probed and synced (`state_synced=1`), `mmss_mmssnoc_axi_clk` dropped `300 → 75 MHz`, idle charging jumped `+677 → +808–821 mA` (**~130 mA saved**). Only `mas_crypto_c0`/`c1`/`c2` (`mas 23, 24, 64`) returned `qcom_icc_rpm_smd_send ... error -6` (`-ENXIO`, TrustZone-owned).
  - Fixed `mas_crypto_c0/c1/c2` to `.mas_rpm_id = -1` in patch `0700` and rebuilt `qnoc-msm8994.ko`. On re-test (`09:07`, steady 500 mA USB input): **zero RPM errors**, and idle battery current flipped from **`−40 mA` → `+101 mA`** (**141 mA / ~570 mW saved**).
  - **Display + MDP5 (`0701`):** `#145` `msm.ko` brought up the 1440×2560 panel cleanly (`mmss_mmssnoc_axi_clk` `466.8 MHz`, `mas_mnoc_bimc` peak `6400 MB/s`). `fb0/blank = 1` suspended MDSS, dropped all display votes to `0`, lowered `mmss_mmssnoc_axi_clk` to `75 MHz`, and pushed charging current to **`+922–930 mA`** (38.2–38.7 °C); unblanking restored cleanly.
  - **GPU (`0702`):** Adreno 430 `gltest` rendered cleanly (`DRAWN CORRECTLY`), with `mas_oxili` dynamically tracking OPP bandwidth: `148 MHz` → `1,580,000 kB/s` (`118.4 fps`), `303 MHz` → `3,666,400 kB/s` (`234.6 fps`), `628 MHz` → `12,421,600 kB/s` (`450.1 fps`), idle (`27 MHz`, suspended) → `0 kB/s`.
  - **Venus (`qcom-venus`):** loaded cleanly (`video0` dec / `video1` enc) and runtime-suspended with `0 kB/s` votes.
  - **s2idle (`09:07`):** resumed from 15 s `s2idle` and re-armed the PMIC watchdog, but SuperSpeed USB flapped (`configured`/`default`, same cable/port bounce also seen on stock `#143` at 09:04); hard-reset via Power+VolDown cleanly returned to stock Android `#31` (`adb` up at 09:15:58, `boot_completed=1`, 64 %, charge limits 2000 mA / 500 mA).

### 22 Dec 2026, 09:20–09:56: MSM8994 interconnect scaling (#41) promoted to EFIESP #147 + Android #32 (`super` `0b34a792…`)

- **Promotion (`vendor/wt-icc`, branch `icc-msm8994`):**
  - Promoted `cityman-icc.dtso` → `tools/linux/dts/cityman-icc.dtsi` (6 NoC providers + `&mdss` + `&gpu` / `&gpu_opp_table` `opp-peak-kBps`) and added `&venus` `interconnects` in `tools/linux/dts/cityman-venus.dtsi` (clean alphabetical include order).
  - Added `icc-smd-rpm` and `qnoc-msm8994` at the top of `android/device/microsoft/cityman/modules.load` (before `ocmem`, `msm`, `venus-core`) so all 6 providers register before their consumers.
  - Added `tools/android/root/icc-state.sh` to inspect `state_synced`, consumer `runtime_status`, `mmss_mmssnoc_axi_clk`, `interconnect_summary`, and battery current as root.
- **Builds (isolated Docker volumes + `relumia-build`):**
  - Shell kernel **#147** (`Image` `304a0dcd…`, `vmlinuz.efi` `f27edf44…`, `cityman.dtb` `b510056e…`).
  - Android kernel **#32** (`Image` `11b0fbf8…`, `vmlinuz.efi` `82a37ac9…`, `cityman.dtb` `b510056e…`, byte-identical DTB).
  - LineageOS `super.img`: `0b34a792e4d3bd4c92ab04367d82d18dbd02995eee61f0f4ee3cf063043fb400` (14m25s incremental build).
- **Pre-`#41` Android `#31` baseline (09:20, 500 mA USB input, 64 %, ~39 °C):** screen-off (doze/AOD) `−76` to `−80 mA`; screen-on idle `−130` to `−172 mA`.
- **Deployment (09:39–09:47, shell `#143`, 64 %, 38.0 °C):**
  - `write_block.py super` (`0b34a792…` over `51dace2f…`): 44 changed ranges, 91 MiB sent in 3 s, full 6 GiB readback matched `0b34a792…`; `super-written.sh` updated `~/super-live.img`.
  - `xbootldr-sync.sh`: synced Android `#32` 5 files (`Image` `11b0fbf8…`, `vmlinuz.efi` `82a37ac9…`, `cityman.dtb` `b510056e…`, `ramdisk.img`, `cmdline.txt`), all 5 read back OK.
  - Fresh live EFIESP pulled (`052397be…` = `efiesp-cityman-k143-cci.bin`), repacked via `repack-efiesp.sh --kernel` → `efiesp-cityman-k147-icc.bin` (`cd90386f62bca21717b54b6342002b81c45223eb924008755d8123c0e47e1752`; 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present), written via `write_efiesp.py --expect-current 052397be…`, readback OK.
- **Cold-boot verification of Android `#32` (09:50–09:55, *Live*):**
  - Cooled battery from `43.2 → 40.7 °C` (`#47` guard), then `reboot.sh`: `adb` up at `09:51:35` (+89 s), `sys.boot_completed=1` at `09:52:00` (+114 s), charge limit `2000 mA` (no `#47`).
  - `icc_smd_rpm` + `qnoc_msm8994` loaded at `post-fs`, **all 6 NoCs auto-synced (`state_synced=1`)**, zero RPM `-ENXIO` errors, zero IOMMU faults; `msm`, `ocmem`, `venus`, Wi-Fi, audio, `cityman_wdfeed`, `camera-provider-cityman` all running cleanly.
  - **Display truly off (`doze_always_on=0`, `KEYCODE_SLEEP`):** `display-subsystem`, `gpu`, and `video-codec` all `suspended`; `mmss_mmssnoc_axi_clk` dropped `466.8 → 75 MHz`; `ocmemgx_clk` `1000 Hz`; all `mas_*`/`slv_ebi` votes `0 kB/s`; battery current flipped to **`+40` to `+54 mA` (charging on a 500 mA USB port, ~125–135 mA saved vs pre-`#41`!)**.
  - **Note on AOD:** with `doze_always_on=1`, DRM CRTC stays enabled so `fd900000.display-subsystem` remains `active` (`6400 MB/s` / `466.8 MHz`) during AOD and static screen-on until MDP5 gains command-mode idle runtime PM.
  - **UI + GPU + Venus hardware encode check:** 3 s `screenrecord` (720×1280 @ 8 Mbit/s) with shade swipes produced clean 1.0 MB MP4; desk camera confirmed crisp display (temp captures deleted). Left in doze, 59 %, adb up, phone lock released.

### 22 Dec 2026, 10:25–11:31: Single-Tap to Wake + Proximity Pocket Guard (shell #149 RAM-test, Android #33, `super` `f9fb1244…`)

- **Implementation (`vendor/wt-tapwake`, branch `tap-to-wake`):**
  - **Kernel patch `0204-input-synaptics-rmi4-f12-wake-gestures.patch`:** adds Synaptics RMI4 F12 wake gestures to mainline 6.12 (`rmi_driver.c`, `rmi_f12.c`, `rmi_i2c.c`, `include/linux/rmi.h`), modeled on Lumia 830's RMI4 wake work but defaulting to single-tap. Exposes `/sys/bus/rmi4/devices/rmi4-00.fn12/wake_gesture` (`off`, `single`, `double`) and `wake_count`. In `single` mode, suppresses touch coordinates while armed, emits `KEY_WAKEUP` (143) + 1 s `pm_wakeup_event` on touch attention while `!wake_touching` (catching quick taps that finish before `s2idle` resume read), keeps touch supplies powered (`kept_powered = true`) and GPIO 77 IRQ wake-enabled during `s2idle`, and discards the waking touch until lift (`skip_until_lift`).
  - **Android Power HAL (`android/device/microsoft/cityman/power/`):** `.rc` chowns `wake_gesture` to `system:system` (`0664`); `Power.{h,cpp}` implements `Mode::DOUBLE_TAP_TO_WAKE` (`setMode`, `isModeSupported`, `getSupportInfo`, `dump`), arming `persist.vendor.cityman.tap_to_wake` (default `"single"`, supports `"double"`/`"off"`) whenever `mTapWake && !mInteractive` and writing `"off"` on wake.
  - **Key layout & overlays:**
    - `android/device/microsoft/cityman/keylayout/Synaptics_S3708AR.kl` → `/vendor/usr/keylayout/Synaptics_S3708AR.kl` mapping `key 143 WAKEUP`.
    - `CitymanFrameworksOverlay`: `<bool name="config_supportDoubleTapWake">true</bool>` (exposes Settings → Display → **Tap to wake**).
    - `CitymanLineageOverlay` (`targetPackage="lineageos.platform"`, added to `device.mk`): `<bool name="config_proximityCheckOnWake">true</bool>`, `<bool name="config_proximityCheckOnWakeEnabledByDefault">true</bool>`, `<integer name="config_proximityCheckTimeout">400</integer>`. LineageOS's `PhoneWindowManager` passes `withProximityCheck=true` for `KEYCODE_WAKEUP` to `PowerManagerService.runWithProximityCheck()`, querying the live `apds9930` proximity sensor (`android.sensor.proximity`, wakeUp).
- **Builds (reusing isolated Docker volumes + `relumia-build`):**
  - Shell kernel **#149** (`Image` `69a10b14…`, `vmlinuz.efi` `60b44cf2…`, `cityman.dtb` `b510056e…` unchanged).
  - Android kernel **#33** (`Image` `5f0af673…`, `vmlinuz.efi` `b6e9c9db…`, `cityman.dtb` `b510056e…` unchanged; `EFIESP` needed no write).
  - LineageOS `super.img`: `f9fb1244d9a8a08223072117f5afc4372323d5509765796366a6d92e21f0ef99`.
- **RAM-only kexec test on shell `#149` (10:42–10:50, *Live*):**
  - `rmi4_f12 rmi4-00.fn12: wake gestures: single + double (ctrl20 0x1c flags 2, ctrl27 0x22, data4 +81)`.
  - `wake_gesture` switched cleanly `single → double → off` with zero I2C errors.
  - Note: pushing large kexec files while `chg-watch` ramped AICL `500 → 1200 mA` correlated with SuperSpeed USB reconnect flapping; holding `CHG_TARGET=500` during `push.py` eliminated the flap cleanly.
- **Deployment (11:02–11:10, shell `#147`):**
  - `write_block.py super` (`f9fb1244…` over `0b34a792…`): 68 MiB delta written, full 6 GiB readback matched `f9fb1244…`; `super-written.sh` updated `~/super-live.img`.
  - `xbootldr-sync.sh`: synced Android `#33` 5 files (`Image` `5f0af673…`, `vmlinuz.efi` `b6e9c9db…`, `cityman.dtb` `b510056e…`, `ramdisk.img`, `cmdline.txt`), all 5 read back OK.
- **Live verification on cold-booted Android `#33` (11:11–11:31, *Live*):**
  - All three overlays active (`[x] android.overlay.cityman`, `[x] lineageos.platform.overlay.cityman`, `[x] android.overlay.cityman.systemui`); `cmd overlay lookup android lineageos.platform:bool/config_proximityCheckOnWake` → `true`; `Synaptics_S3708AR.kl` loaded by EventHub for `/dev/input/event0`.
  - Enabled `double_tap_to_wake=1`; `KEYCODE_SLEEP` armed `wake_gesture=single` (`armed 1 times, failed writes: 0`). Owner unplugged phone and verified single-tap to wake physically ("worked pretty good").
  - Battery fell out briefly while unplugged, causing a hot warm-boot back into Android `#33` (`46.5 °C`, triggering `#47`: `constant_charge_current_max=300 mA`).
  - First covered-proximity tap woke the screen because existing userdata still had `proximity_on_wake=0` in `content://lineagesettings/system` from before `CitymanLineageOverlay` existed (while `apds9930 Proximity` already reported `0.00 cm` covered / `5.00 cm` uncovered).
  - After inserting `proximity_on_wake=1` into `content://lineagesettings/system` (matching Settings → Display → **Prevent accidental wake-up**):
    - **4 consecutive covered single-taps blocked** in 23–26 ms each: `rmi4_f12: wake mode single: an object down: wake` → `PowerManagerService: Not waking up. Proximity sensor is blocked.` (screen stayed off).
    - **Uncovered single-tap woke immediately** in 28 ms: `rmi4_f12: wake mode single: an object down: wake` → `PowerManagerService: Waking up from Dozing (reason=WAKE_REASON_WAKE_KEY, details=android.policy:KEY)` (`wake_count=6`). Owner confirmed "worked like a charm".

### 22 Dec 2026, 11:41–12:56: Android Charge Governor + Warm-Boot JEITA Recovery (`#51`, `#34`, `#47`, owner-approved, `super` `ebe5c437…`)

- **UEFI ChargerApp JEITA ground truth (`dumps/uefi-extract/.../file-45fe4b7c.../section1.raw`):**
  - `ChgVddSafeInmV=4380`, `ChgIbatSafeInmA=2000`, `ChgFvMax=4350`, `ChgFccMax=2000`, `CDPMaxChargeCurrent=500`, `SWJeitaEnable=TRUE`, `BattTempHysteresis=2`.
  - Bands: T2 (`0–10 °C`): `950 mA / 4350 mV`; T3 (`10–45 °C`): `2000 mA / 4350 mV`; T4 (`45–50 °C`): `950 mA / 4247 mV` (`4240 mV`); T5 (`50–60 °C`): `950 mA / 4196 mV`.
  - Cool-boot read-only register audit on PMI8994 SID 2 (`0-02`, `0x1000` CHGR & `0x1200` BAT_IF, 40.2 °C): `CHGR_FCC_CFG` (`0x10F2`) = `0x19` (`2000 mA`), `CHGR_VFLOAT_CFG` (`0x10F4`) = `0x2b` (`4350 mV`), `CHGR_FCC_STS` (`0x100D`) = `0x19`, `CHGR_FV_STS` (`0x100C`) = `0x6b`, `CHGR_STS` (`0x100E`) = `0x85`, `CHGR_RT_STS` (`0x1010`) = `0x10`, `BAT_IF_RT_STS` (`0x1210`) = `0x00`, `BAT_IF_CMD_CHG` (`0x1242`) = `0x02`.
- **Owner approval (11:49:38):** owner explicitly approved writing `CHGR_FCC_CFG` (`0x10F2`) and `CHGR_VFLOAT_CFG` (`0x10F4`) via `CHGR_SEC_ACCESS` (`0x10D0 = 0xA5`) with Microsoft's exact UEFI JEITA bands and safety guards.
- **Implementation (`chg_icl.c`, `cityman-chg-watch.sh`, `tools/phone/chg-watch.sh`):**
  - Added whitelisted `jeita` module parameter to `tools/phone/kmod/chg_icl/chg_icl.c`: `t3` (`2000 mA / 4350 mV`, `0x19`/`0x2b`), `t4` (`950 mA / 4240 mV`, `0x0a`/`0x25`), `t2` (`950 mA / 4350 mV`, `0x0a`/`0x2b`), and `min` (`300 mA / 4200 mV`, `0x00`/`0x23`), checking CHGR (`0x02/0x01`) + BAT_IF (`0x02/0x03`) peripheral IDs, blocking raising writes on `HOT_HARD`/`COLD_HARD`/real `OV`, and readback-verifying every write. Appended `FCC_CFG`/`FV_CFG`/`FCC_STS`/`FV_STS`/`CHGR_STS`/`CHGR_RT` to read-only `regs`.
  - Built `chg_icl.ko` against both `relumia-950xl-kbuild-icc` (shell `#147`) and `relumia-950xl-kbuild-android-icc` (Android `#33`).
- **Live shell `#147` RAM-test & hardware discovery (11:53–11:55, *Live*):**
  - Invalid `jeita` rejected (`-EINVAL`); `t4` set `950 mA / 4240 mV` (`Charging (Fast)`, `health Good`).
  - Reproducing `#47` (`300 mA / 3600 mV` at `3.8 V` cell, `−521 mA` discharge) revealed that PMI8994's `BAT_IF_RT_OV` comparator compares `VBAT` against `VFLOAT_CFG`, latching false `Over voltage` whenever `VFLOAT_CFG` is dropped below `VBAT`. Updated `chg_icl.c` + governors to only treat `BAT_IF_RT_OV` as real OV when `FV_CFG >= 0x2b` (`4350 mV`) or FG `voltage_now > 4350 mV`, and used `min` (`300 mA / 4200 mV`) instead of `3600 mV` for hot backoff.
  - Re-tested auto-recovery from the live `#47` `300 mA / 3600 mV` lockout via `chg-watch.sh`: **`jeita=t3` immediately flipped battery current from `−521 mA` → `+751 mA` charging with no reboot needed!**
- **Android deployment & tuning (11:59–12:56, *Live*):**
  - First build (`super` `d8cd8d39…`, 15m53s, 99 MiB delta, full readback OK) booted cleanly into Android `#33` (`12:29`): `cityman-chg-watch.sh` automatically started at `post-fs` in `500 mA (hot), jeita t4` (boot heated battery to `46.7 °C`), and when restarted at `40.2 °C` delivered **`+704 mA` charging (AOD on)** and **`+546 mA` charging (screen on, awake)** at `1200 mA` USB ICL / `2000 mA / 4350 mV`.
  - Observed that idle Android on USB plateaus around `40.2–40.5 °C`, so a `40.0 °C` cool-release threshold kept `HOT=1` latched after a `46 °C` boot. Updated hysteresis release from `40.0 °C` → **`43.0 °C`** (matching UEFI's `BattTempHysteresis = 2`).
  - Fast rebuild (`SWAP_GB=0`, 1m31s, skipping Soong): **`super` `ebe5c4377085fdec44dd24bfef46be64a2bb8affc06161a00aefae6c87814f52`**, 66 MiB delta written (`12:49`), full 6 GiB readback OK, `super-written.sh` updated `~/super-live.img`.
  - **End-to-end warm-reboot verification (12:50–12:55, *Live*):** rebooted warm at `44.7 °C` (`55%`) directly into Android `#33` (`boot_completed` `12:52:20`): booted at `47.5–47.7 °C` in `500 mA (hot), jeita t4` (`950 mA / 4240 mV`, `Good`), cooled to `43.0 °C` at `12:55:01` (**2m40s**) and **automatically transitioned** to `1200 mA (target), jeita t3` (`2000 mA / 4350 mV`, `icl=1200 mA`). With screen woken and keyguard dismissed: **`+619 mA` charging** (`54%`, `4.059 V`, `43.0 °C`, `health=Good`, `status=Charging`).

### 22 Dec 2026, 14:30–14:52: Final Verification & Closure of `#42` (Venus Screen Record UI) and `#49` (Android AOD `DOZE_SUSPEND` + `s2idle`)

- **`#42` (Hardware Video Decode/Encode — Qualcomm Venus, Android `#33`, *Live*):**
  - Live-verified the final remaining item: Android's Quick Settings **Screen record** UI tile (`Screen record` → `Start`, scrolled Settings, stopped via tile).
  - Encoded cleanly via `c2.v4l2.avc.encoder` (`1214×2160`, ~15.7 Mbps, 6.2 MB MP4) with zero Venus firmware errors; MediaProvider automatically generated its thumbnail via `c2.v4l2.avc.decoder` (`1216×2176`, clean).
  - Verified all 207/207 decoded frames non-black with clear scroll motion (`max_frame_diff=46.98`), then deleted temporary files from phone and host. Closed `#42`.
- **`#49` (Always-on Display — Glance / `DOZE_SUSPEND` + `s2idle`, Android `#33`, *Live*):**
  - Confirmed Android `#33` (`super` `ebe5c437…`) already carries panel patches `0045` + `0046`, `microsoft,lab-ibb` in EFIESP DTB, `drm_hwcomposer` `0003`/`0004`, and doze overlays (`doze_always_on=1`).
  - Verified only `cityman-usb-host` held a wakelock in `DOZE_SUSPEND` (all Android native/kernel wakelocks inactive; `mem_sleep=[s2idle]`).
  - Armed a +20 s PMIC RTC wakealarm and released `cityman-usb-host` over ADB without unplugging USB:
    - `PM: suspend entry (s2idle)` → `susp_ok=1` → `PM: suspend exit` (~2 s suspend).
    - **Zero** `"the panel did not stay lit, starting it again"` warnings from `panel-microsoft-cityman`: the panel stayed lit across `s2idle`.
    - After resume (still in `DOZE_SUSPEND`): `lpm=1`, LAB/IBB stayed in Glance state (`dc46: 00`, `dc60: 01`, `de60: 01`), and `cityman-usb-heal` detected the suspend resume and re-enumerated USB/ADB automatically.
  - Verified full post-`s2idle` wake/doze cycle: `KEYCODE_WAKEUP` → `lpm=0`, `mState=ON`, LAB/IBB normal (`40`, `00`, `00`); `KEYCODE_POWER` → `lpm=1`, `mState=DOZE_SUSPEND`, LAB/IBB Glance (`00`, `01`, `01`). Updated `docs/aod.md`, `CLAUDE.md`, and closed `#49`.

### 22 Dec 2026, 15:00–17:12: Rear 20 MP Sony IMX230 + MSM8994 CAMSS Bring-Up (`#16`, shell `#156`, `EFIESP` `21f135c2…`)

- **Front 5 MP camera check (stock W10M, *Live*):** booted into stock Windows 10 Mobile to verify front camera hardware — Windows Camera also errored out on the front camera, confirming a pre-existing front module/flex fault rather than a Linux driver bug. Pivoted to rear 20 MP Sony IMX230 (`\_SB.CAMS`, SMIA++ `0AEACA05` rev 5, sensor `0x0230`).
- **Reverse engineering & kernel patches (`vendor/wt-cam`, branch `camss-imx230`):**
  - `0800-clk-qcom-mmcc-msm8994-fix-camss-clocks.patch`: adds `CLK_SET_RATE_PARENT` to `camss_csi{0..3}_clk`, `camss_mclk{0..3}_clk`, `camss_phy{0..2}_csi{0..2}phytimer_clk`, `camss_vfe_vfe{0,1}_clk`, and fixes upstream `mmcc-msm8994.c` copy-paste bug where `camss_csi2_*`/`camss_csi3_*` were parented to `&csi1_clk_src` instead of `&csi2_clk_src`/`&csi3_clk_src`.
  - `0801-iommu-arm-smmu-qcom-add-msm8994-vfe-smmu.patch`: adds `qcom,msm8994-smmu-v2` (`arm-smmu-qcom.c` + `arm-smmu.c`) for non-secure VFE SMMU (`MMU1`, `0xfda44000`; proven HLOS-owned from `qcsmmu8994.sys` `CTXI={3,0,0,0}`, no TZ `restore_sec_cfg`). Fixes all 4 MSM8994 hardware quirks: `numpage=8` (ID1 reports 4, ACPI `OFFI={0,1,2,3,4,8}` places CB0 at `+0x8000 = 0xfda4c000`), `SCTLR |= AFFD`, `prot |= IOMMU_PRIV` (`FSYNR0.PNU=1`), and `IOMMU_DOMAIN_DMA`.
  - `0802-media-qcom-camss-add-msm8994-support.patch`: adds `CAMSS_8x94` (`qcom,msm8994-camss`: 3x CSIPHY `2ph_1_0`, 4x CSID `4_1`, 1x ISPIF, 2x VFE `4_6` sharing `VFE_GDSC`).
  - `0803-media-qcom-camss-add-vfe-4-6-for-msm8994.patch`: adds `camss-vfe-4-6.c` (`vfe_ops_4_6`) with exact MSM8994 VFE 4.6 register offsets (`WM` stride `0x24` with 32-bit ping/pong `+0x04/+0x08`, `PING_PONG_STATUS=0x2a8`, `BUS_BDG_CMD=0x374`, `RDI_CFG=0x39c+4*x`, `CAMIF=0x3a8..0x3d0`, `REG_UPDATE=0x3d8`, `BUS_CFG=0x1`).
  - `0804-media-qcom-camss-csiphy-20nm-msm8994.patch`: programs 20 nm CSIPHY v3.1.1 (`LNn_MISC1`, `LNn_CFG1..5`, `LNn_TEST_IMP=0x17`) matching W10M `qccamrearsensor_primarySMIApp8994.sys` (`0x1ea24`) and sets `CSID CORE_CTRL_1 |= 0x1000f`.
  - Enabled `CONFIG_ARM_SMMU=y`, `CONFIG_ARM_SMMU_QCOM=y`, and V4L2/MC/`VIDEO_CCS=m`/`VIDEO_QCOM_CAMSS=m` in `tools/linux/cityman_day1.config`.
- **PCB MIPI lane mapping discovery & live 20 MP capture (`#153`, RAM-only):**
  - CSID0 TPG (`640×480 pRCC`) captured 3/3 clean frames with 0 SMMU faults, validating `CSID0 → ISPIF0 → VFE0 (4.6) → VFE SMMU → RAM`.
  - Live IMX230 initially showed 100% ECC errors with default `data-lanes = <0 2 3 4>` (`lane_assign=0x4320`); sweeping the 24 data-lane permutations identified Lumia 950 XL's exact PCB lane order **`data-lanes = <3 2 4 0>`** (`lane_assign=0x0423`, clock lane `<1>`).
  - Unpacked 12-bit MIPI packed Bayer (`5344×4016 pRCC`, `32,192,256 B/frame`) captures off the phone (temporary raw/PNG frames deleted after verification):
    - **IMX230 on-sensor SMPTE Color Bars (`TPG=2`):** `min=0, max=1023, mean=511.50` (`R=511.50, Gr=511.50, Gb=511.50, B=511.50`) — **0 bit errors across 21.46 MP**, razor-sharp 8-bar color bars, exact `SRGGB` Bayer order.
    - **Optical & torch response (phone lying face-up on desk):** dark (`torch=0, exp=2000, gain=256`) `mean=64.05` (exact 10-bit black level `64`); torch-lit (`torch=1, exp=2000, gain=256`) `mean=90.66` (`R=82.85, Gr=97.24, Gb=97.35, B=85.21`), smooth debayered surface illumination with natural lens vignetting; exposure sweep (`torch=1, gain=128`) `exp=50` `mean=64.36` vs `exp=3500` `mean=94.80`.
- **Promotion & cold-boot verification (`EFIESP` `21f135c2…`, shell `#156`, *Live*):**
  - Promoted `cityman-camss.dtso` → `tools/linux/dts/cityman-camss.dtsi` (`vfe_smmu`, `camss`, `camera@10` with `data-lanes = <3 2 4 0>`, `&vreg_lvs1a_1p8` `regulator-enable-ramp-delay = <25000>` matching Windows PEP). Added `tools/phone/cam-cap.c` and `tools/phone/cam-up.sh`.
  - Built shell kernel **#156** (`vmlinuz.efi` `fbe7c199…`, `cityman.dtb` `a4fea476…`). Pulled fresh live `EFIESP` (`29907710…`, post-W10M boot), repacked via `repack-efiesp.sh --kernel` → `efiesp-cityman-k154-camss.bin` (`21f135c203d6b69ad0bd94043302f20cd18122e1a65dbdd50d2973a0de747b93`; 156 other entries byte-identical, `SbcpFlightPolicy.p7b` present, `877 KB` free), flashed via `write_efiesp.py --expect-current 29907710…`, readback OK.
  - Cold-booted shell `#156` straight off `EFIESP`: `arm-smmu fda44000.iommu` probed cleanly at `0.87 s` and runtime-suspended (`vfe_gdsc` off). Isolated a first-transfer CCI master 1 timeout when `ccs` probed within 500 ms of `leds-ms-hill` dropping `LVS1` (before `i2c-qcom-cci` autosuspended); waiting for `cci` autosuspend in `cam-up.sh` yields 100% clean first-try cold `cam-up.sh tpg` (`mean=63.50`) + `cam-up.sh grab` (`mean=26.37` dark / `46.32` torch-lit) with zero errors and full runtime PM (`vfe_gdsc`/`camss_top_gdsc` `off-0` when idle).

### 22 Dec 2026, 17:12–18:01: Android Rear 20 MP IMX230 AIDL Camera HAL (`#16`, Android kernel `#34`, `super` `c0a416ca…`)

- **Sensor preview mode benchmark (shell `#156`, *Live*):**
  - Verified 2×2 hardware binning (`2672×2008 SRGGB12P`, `8,048,064 B/frame`) at **600 MHz MIPI CSI-2 DDR** (`menu[8]`, 4.8 Gbps): 25/25 consecutive frames in `1.84 s` (~15–20 fps including `STREAMON` + byte stats) with zero drops, zero ECC/CRC errors, and zero SMMU faults.
  - Verified module load order `i2c-qcom-cci` → `ccs` → `qcom-camss` → `leds-ms-hill` binds both `/dev/media0`+`/dev/video0` and `/sys/class/leds/white:torch` cleanly on cold boot without sleeps (`leds-ms-hill` retries past CCI reset).
- **Android AIDL Camera HAL (`android/device/microsoft/cityman/camera/`):**
  - Upgraded `android.hardware.camera.provider-service.cityman` (`ICameraProvider/internal/0`) from torch-only to a full Camera2 AIDL V1 provider (`Imx230Camera.{h,cpp}`, `CameraSession.{h,cpp}`, `Torch.{h,cpp}`):
    - V4L2/Media pipeline driver configuring `2672×2008 pRCC` @ 600 MHz DDR (fallback 336/240 MHz) with 4 MMAP buffers.
    - Real-time CPU ISP: black-level 64 subtraction, damped AE (`V4L2_CID_EXPOSURE` + `V4L2_CID_ANALOGUE_GAIN`), Gray-World AWB, sRGB gamma LUT, aspect-preserving YCbCr_420_888 rendering (`1280×960`, `1280×720`, `640×480`), and 2×2 bilinear demosaic `libjpeg` still encoder (`2560×1920`) with `0/90/180/270°` pixel rotation and `CameraBlob` trailer.
    - Preserves Quick Settings Flashlight (`setTorchMode`) when camera is closed, reports `NOT_AVAILABLE` while open, and honors `ANDROID_FLASH_MODE` (`TORCH`/`SINGLE`) in-session.
  - Updated `ueventd.cityman.rc` (`/dev/media*`, `/dev/video*`, `/dev/v4l-subdev*` `0660 cameraserver camera`), `modules.load` (`ccs` + `qcom-camss` before `leds-ms-hill`), `device.mk` (`android.hardware.camera.xml`), and `setup-tree.sh` (skip `cam_power.ko`).
- **Builds & deployment (17:18–17:51):**
  - Android kernel **#34** (`Image` `d98a7f67…`, `vmlinuz.efi` `e9b621ac…`, `cityman.dtb` `a4fea476…` byte-identical to `EFIESP`).
  - LineageOS `super.img`: `c0a416ca834f1f3037e3f06efe58a4a89ab7c5d727c0e26845f13f944195aea8` (99 MiB delta written over `ebe5c437…` in 3 s, full 6 GiB readback matched `c0a416ca…`, `~/super-live.img` updated).
  - `xbootldr-sync.sh`: synced all 5 Android `#34` files, all 5 read back OK.
- **Live verification on cold-booted LineageOS 24.0 (17:57–18:01, *Live*):**
  - `cameraserver` registered `device@1.1/internal/0` cleanly (`Number of camera devices: 1`, `Has a flash unit: true`, `Facing: Back`, `Orientation: 90`, `63/63` Camera2 characteristics).
  - Launched LineageOS **Aperture** (`org.lineageos.aperture`): opened IMX230 on first try (`configured stream 0: 1280x960 fmt=0x23`, `stream 1: 2560x1920 fmt=0x21`, `IMX230 streaming started (2672x2008 pRCC)`).
  - Long-pressed Aperture's flash button to enable Torch mode → live viewfinder illuminated cleanly with neutral Gray-World AWB + AE; tapped shutter → captured real portrait-rotated `1920×2560` JPEG (`1.64 MB`, `captured JPEG 2560x1920 (1642278 B, orient=90)`), visually verified clean and artifact-free, then deleted test photos/screenshots.
  - Closed Aperture → `camera session closed`, `torch=0`, `Torch status changed for cameraId=0, newStatus=1` (Quick Settings Flashlight restored).

### 22 Dec 2026, 18:10–20:35: WCD9330 SLIMbus Audio Codec (`#14`), Native Android UCM2 Audio, `0203` USB Metadata, & Cold-Start Camera Video Recording (`#16`, Android `#35`, `super` `dd3f8095…`)

- **WCD9330 (TomTom) SLIMbus codec bring-up (shell `#151`, *Live*):**
  - Audited and rebased `vendor/wt-wcd9330` (`0407-asoc-codecs-add-wcd9330-driver.patch`, `0408-clk-qcom-spmi-pmic-div-avoid-rpm-div-clk-name-collision.patch`, `0401` SLIMbus DAI channel-map/MCLK support, `cityman-audio.dtsi`, and `0203` `usb/current_max` + `voltage_max` properties).
  - Parsed Microsoft's W10M ACDB calibration files (`{Codec,Handset,Speaker,Headset}_cal_8994.acdb`) confirming exact 950 XL topology: `EAR` (`RX1`), `HPHL`/`HPHR` (`RX1`/`RX2`), 3.5 mm headset mic on `ADC2` (2.7 V `MICBIAS2`), and 4 built-in HAAC digital MEMS microphones (`DMIC1..4`, plus `DMIC5` in quad mode, 1.8 V `MICBIAS1/3/4`).
  - Isolated and fixed 6 driver/DT bugs on live hardware (`#151`):
    1. `cityman-audio.dtsi`: switched `wcd9330_mclk_pin` (PM8994 GPIO15) from `output-low;` to `input-disable; output-enable;` (matching Windows ACPI `0x14` digital output).
    2. `0407` `wcd9330_mclk_enable()`: set `TOMTOM_CDC_CLK_OTHR_CTL` (`0x30C`) bit 2 (`CDC_CONN` routing clock) alongside bit 0.
    3. `0407` `wcd9330_snd_controls[]`: changed `SOC_SINGLE_SX_TLV` `min` from `-84` to `0xAC` (`172`) so Linux 6.12 `soc-ops.c` computes 8-bit mask `0xFF` (`0..124` → `-84..+40 dB`, `84 = 0 dB`).
    4. `0407` `wcd9330_clsh_cfg_ear()` / `wcd9330_clsh_cfg_hph()`: populated the 8-byte Class-H buck voltage lookup tables (`TOMTOM_CDC_CLSH_K_ADDR`/`K_DATA`).
    5. `0407` `wcd9330_hw_params()`: fixed mono `EAR` RX0 stall by writing per-port `BIT(idx)` into `TOMTOM_PGD_RX_MULTI_CH_0` when `RX2` is unrouted (`TOMTOM_CDC_CONN_RX2_B1_CTL & 0x0F == 0`), and clamped capture channels in `0407` + `0401` to `min(enabled, params_channels)` so both mono (`DMIC1`) and stereo (`DMIC1`+`DMIC3`) capture work seamlessly.
    6. `0407` DAPM: added `DMIC1_IN..DMIC6_IN` `SND_SOC_DAPM_INPUT` endpoints routed to `DMIC1..6`.
  - **Live acoustic verification (shell `#151`, *Live*):**
    - Mono `EAR` + `RMIX1` digital loopback: bit-perfect full-scale sine (`peak = 27,978`), `EAR_STATUS = 0x88`, Class-H buck/NCP active.
    - Earpiece (`EAR`, `SLIMBUS_0_RX`) playing `1 kHz` into phone's own HAAC mics: `DMIC4` (top-front) **`-18.2 dBFS`, `SNR = +73.2 dB`**; `DMIC3` `+55.0 dB SNR`.
    - Loudspeaker (`TAS2553`, `QUAT_MI2S_RX`, safe gain 8) playing `1 kHz` into HAAC mics: `DMIC3` (rear-top) **`SNR = +75.8 dB`**, `DMIC1` `+63.1 dB SNR`, `DMIC4` `+60.2 dB SNR`.
    - Simultaneous 2-ch stereo capture (`DMIC3`+`DMIC4` @ `+18 dB`) + speaker playback: both channels **`+75.3 dB SNR`**, zero SLIMbus xruns (`stat rx=0x00 tx=0x00`).
    - Headphones (`HPHL`/`HPHR`, stereo `SLIMBUS_0_RX`): streams cleanly with zero SLIMbus errors (`mbhc_status=0x2e` unplugged).
- **Android UCM2 audio routing, camera video polish (`#16`), and live verification (`#35`, `super` `dd3f8095…`, *Live*):**
  - Added native ALSA UCM2 profile (`android/device/microsoft/cityman/ucm2/{Lumia_950_XL,HiFi}.conf`) for LineageOS' mainline AIDL Audio HAL (`com.android.hardware.audio.mainline`), updated `cityman-audio.sh` and `device.mk` (keeping `vendor.audio.mainline.mixer.init=false` and TAS2553 gain capped at 8).
  - First Android boot (`b78d1714…`) verified live HAAC stereo mic capture (6.31 s stereo WAV in LineageOS Recorder, 0 xruns; 30-frame H.264+audio MP4 in Aperture) and caught two real bugs immediately fixed in `#35`:
    1. Mainline `q6routing` indexes `sessions[MultiMediaN - 1]` across both playback and capture, so sharing `MultiMedia1` between Speaker playback and Mic capture caused `q6adm` `-EINVAL` on Speaker playback. Added `MultiMedia3` (`dai@2`, `hw:0,2`) in `cityman-audio.dtsi` so Speaker (`hw:XL,0`), Earpiece/Headphones (`hw:XL,1`), and Mic/Headset Mic (`hw:XL,2`) each own a dedicated Q6ASM session.
    2. First cold-start camera open overflowed `VFE0 RDI0` at `600 MHz` MIPI DDR (exceeding `CSID0`'s `266.67 MHz` 16-bit bus clock) and wrapped the 8 MiB buffer past `0xfffad000`. Updated `Imx230Camera.cpp` to switch `SRGGB12` on scaler source first and prefer `336 MHz` DDR (`menu[3]`), and added `1920×1080` stream configs, fixed FPS ranges (`{15,15}`, `{30,30}`), and requested FPS-range echoing in `Torch.cpp` / `CameraSession.cpp`. Confirmed via W10M `qccamrearsensor_primarySMIApp8994.sys` that CCI1 `0x3e` is a proprietary DCC firmware-loaded OIS/AF controller.
  - **Closed GitHub issues `#10`** (touch, keys, single-tap-to-wake + proximity pocket guard, PMI8994 haptics verified live) and **`#17`** (Hill rear flash/torch + Quick Settings Flashlight + Aperture flash verified live).
  - **Final deployment (`20:22–20:32`, *Live*):**
    - `EFIESP`: `efiesp-cityman-k160-wcd9330.bin` (`2b92f9ef53fbde83f5c58cabb5e218aa8058f0b55dbcfb3afaf156727491a9e7`, `vmlinuz.efi` `198ccd4f…`, `cityman.dtb` `f48effab…`, 156 other entries byte-identical, `SbcpFlightPolicy.p7b` intact, readback OK).
    - `XBOOTLDR`: Android `#35` (`Image` `16d218ca…`, `vmlinuz.efi` `031951a6…`, `cityman.dtb` `f48effab…`, all 5 files readback OK).
    - `super`: `dd3f8095238be9f886dd052c75a42969ce432a134d2409c15c47a79c53326fa1` (66 MiB delta written over `b78d1714…`, full 6 GiB readback OK, `~/super-live.img` updated).
  - **Cold-boot verification on LineageOS `#35` (`20:32`, *Live*):**
    - `0203`: `usb/online=1`, `usb/type=USB`, `usb/current_max=500000`, `usb/voltage_max=5000000`.
    - `MainlineAudio` UCM2: all 6 endpoints active across 3 PCMs (`Speaker` `hw:XL,0`, `Earpiece`/`Headphones`/`Headset` `hw:XL,1`, `Built-In Mic`/`Headset Mic` `hw:XL,2`). Simultaneous Speaker playback (`hw:XL,0`) + HAAC stereo mic capture (`hw:XL,2`) succeeded with **zero `q6adm` errors**.
    - Cold-start Aperture **VIDEO** recording on the very first camera open after boot: captured clean H.264 + HAAC audio MP4 (`777,430 B`) with **zero `fda44000.iommu` SMMU faults, zero `VFE0 rdi0 overflow`, and zero `acquireFrame` timeouts**.
    - Adaptive Brightness (`screen_brightness_mode=1`): verified live (`AutomaticBrightnessStrategy` reading `apds9930 Light`, `mAmbientLuxValid=true`, adjusting panel DCS brightness from `0.0 lux` curve floor). Temporary test captures/recordings deleted.

### 22 Dec 2026, 20:55–22:02: Overnight Polish — Audio Underrun & Jack Detect (`#14`), IMX230 2×2 Binner & Parallel ISP (`#16`), Kernel Fixes (`#35`, `#26`, `0805`)

- **Audio polish (`#14`):**
  - Root-caused the 35 ms speaker underruns on `#35` (`xruns=73`): `q6asm-dai` constrains `period` and `buffer` to multiples of `480` frames (`10 ms`), so the default `20 ms` (`1024`-frame) HAL latency clamped `buffer` to `1920` frames (`40 ms`). Set `vendor.audio.mainline.latency_ms=40` in `device.mk` → `effective={period=960, buffer=3840}` (`80 ms`).
  - Wired Linux `Lumia 950 XL Headset Jack` (`SND_JACK_HEADSET` in `0401`, safe `wcd9330_set_jack()` unplugged default in `0407` pending physical 3.5 mm plug polarity check), enabled `config_useDevInputEventForAudioJack=true` in `CitymanFrameworksOverlay`, and added `JackControl "Headset Jack"` to `Headphones` and `Headset Mic` in `ucm2/HiFi.conf`.
- **IMX230 camera upgrade (`#16`) & upstream `ccs-core.c` fix (`0805`):**
  - Upgraded `android/device/microsoft/cityman/camera/` (`Android.bp` `-O3`, `Imx230Camera.{h,cpp}`, `CameraSession.cpp`, `Torch.cpp`): true 2×2 hardware binning on `smiapp binner` (`5344×4016 → 2672×2008` via `V4L2_SEL_TGT_COMPOSE` for full wide-angle FoV and 4× light sensitivity), persistent 4-way parallel row ISP (`renderToYCbCr`/`renderToJpeg`), Sony IMX230 3×3 Q8 CCM before sRGB gamma LUT, AE EV compensation (`-6..+6`, `1/3 EV`), AE/AWB lock, flash pre-capture (`AE_PRECAPTURE_TRIGGER_START`), capped dark max exposure (`2400` lines), and 60-frame rolling FPS telemetry.
  - Live testing on `#36` caught an upstream Linux 6.12 bug in `drivers/media/i2c/ccs/ccs-core.c`: `ccs_set_format()` never stored `fmt->format` into `v4l2_subdev_state_get_format(sd_state, ssd->sink_pad)`, leaving `scaler:0` stuck at `5344×4016` so `binner:1 (2672×2008) → scaler:0` always failed `v4l2_subdev_link_validate()` with `-EPIPE` (`-32`). Added patch `0805-media-ccs-update-sink-pad-format-in-ccs_set_format.patch` to update the sink pad format state and switch optional CCS firmware lookups to `request_firmware_direct()`, also eliminating the 60 s `ueventd` sysfs fallback stall on every boot (`ccs.ko` load time `60.6 s → 0.41 s`; Android `boot_completed=1` at `71.1 s`).
- **Kernel bug fixes (`#35`, `#26`):**
  - `0048-drm-msm-mdp5-fix-pp-done-irqmask-race-and-timeout.patch` (`#35`): populates `vblank/err/pp_done.irqmask` before `mdp_irq_register()` in `mdp5_crtc_atomic_enable()` and increases `mdp5_crtc_wait_for_pp_done()` timeout from `50 ms` to `200 ms`.
  - `0504` (`#26`): added `.halt_check = BRANCH_HALT_SKIP` on `gcc_usb30_master_clk` to eliminate the `status stuck at on` WARN during suspend.
- **Deployment (`21:49–21:55`, *Live*):**
  - `EFIESP`: `efiesp-cityman-k162-polish.bin` (`c8d58b901a5b09c5716c5a4bb9bbd20b6b5facebf6bcc413e8810bab8603dc2f`, `vmlinuz.efi` `7b8707ab…`, `cityman.dtb` `f48effab…`, 156 other entries byte-identical, `SbcpFlightPolicy.p7b` intact, readback OK).
  - `XBOOTLDR`: Android `#38` (`Image` `6e2ec594…`, `vmlinuz.efi` `938a42a5…`, `cityman.dtb` `f48effab…`, all 5 files readback OK).
  - `super`: `8a4887dbf8746e429a233756ab3ba7f080bf4d81c7827ddd8ac462bfb79fbeb9` (67 MiB delta written over `52b22ea6…`, full 6 GiB readback OK, `~/super-live.img` updated).
- **Cold-boot verification on LineageOS `#38` (`22:00–22:02`, *Live*):**
  - `boot_completed=1` at `71.1 s`; `ccs.ko` loaded in `0.41 s` (zero 60 s fallback stall); `audio-state=ok`.
  - `#35`: **`0` `pp done time out` errors** in `dmesg` across boot, UI, and camera sessions (down from `73`).
  - `#14`: `Lumia 950 XL Headset Jack` registered at `/dev/input/event6` (`Classes: SWITCH`, recognized by `InputManager`); `MainlineAudio_AlsaPcm` opened `_ucm0001.hw:XL,0` with `effective={period=960, buffer=3840}` and logged **`xruns=0`** across speaker shutter playback and simultaneous playback + HAAC mic capture (`hw:XL,2`).
  - `#16`: Cold-start Aperture Photo (`IMX230 binner 2x2 compose: 2672x2008` → `2560×1920` JPEG `673 KB`) and Video (`1.13 MB` `avc1`+`soun` MP4 with simultaneous `hw:XL,2` HAAC capture) succeeded with **zero SMMU faults** and **zero VFE overflows**. All temporary test captures deleted.

### 22–23 Dec 2026, 22:10–01:15: Overnight Batch 2 — `#39` 2h30m Pass, ROHM `BU242xx` OIS+AF & 20 MP Camera HAL v2 (`#16`), Sensor Calibration (`#13`), `#26`/`#50` Fixes, and MSS `QMI_LOC` GNSS (`#18`)

- **`#39` Overnight Stability Watch (22:04 → 00:29, *Live*):**
  - Cold-booted LineageOS `#38` (`super` `8a4887db…`) ran unattended in Glance AOD (`mWakefulness=Dozing`) for **2 h 29 min 54 s** (`uptime=8994.13 s`) with **0 resets**, **0 `pp done time out` errors**, and **0 SMMU/kernel errors**, finishing at `96%`, `37.5 °C`, `+45 mA` (`1200 mA (target), jeita t3`). Closed `#39`.
- **ROHM `BU242xx` OIS + Autofocus Reverse Engineering & Driver (`#16`, patch `0806`):**
  - Disassembled W10M `qccamrearsensor_primarySMIApp8994.sys` and `0AEACA05.dcc` (SMIA++ module `0x0a/0xeaca rev 5`): identified CCI1 `0x3e` (`0x7c`) as a ROHM `BU242xx` OIS+AF MCU/DSP with internal Flash/ROM (`data_size=0`, **no I2C firmware upload needed**), 16-bit BE register addresses, ready barrier `0x0524 != 0`, AF registers `0x05F0..0x05F3` (`150..850`, infinity `300`, macro `650`), and OIS modes (`0x0525=0xE0`, `0x0521=0x02`/`0x06`, `0x0520=0x02`).
  - Wrote V4L2 lens subdevice driver `drivers/media/i2c/rohm-bu242xx.c` (`0806`, `CONFIG_VIDEO_ROHM_BU242XX=m`, `lens@3e` + `lens-focus = <&rear_lens>` in `cityman-camss.dtsi`, added to `modules.load` and `cam-up.sh`), exposing `V4L2_CID_FOCUS_ABSOLUTE` (`150..850`), `V4L2_CID_IMAGE_STABILIZATION`, and `ois_mode` sysfs.
  - Live testing on `#39`→`#41` caught two real hardware subtleties: (1) `vreg_l29a_2p8` MUST stay `regulator-always-on` because unpowered `BU242xx` clamps the shared CCI1 SDA/SCL lines and blocks `ccs` probe; (2) because `LDO29_A` stays powered, `bu_power_off()` soft-parks the lens (`300→150→1`) and puts OIS in standby (`0x0520=0x01`) rather than halting the MCU (`0x00D00074=0x02`), allowing unlimited clean reopens.
- **Camera HAL v2 (`#16`, `android/device/microsoft/cityman/camera/`):**
  - **Exact factory Lumia 950 XL D65 CCM** computed from `0AEACA05.dcc` `ISP_DNG` `ColorMatrix2` (`[468, -147, -65; -57, 412, -99; -13, -147, 416]` Q8; D65 neutral `R=1.64, B=1.06`).
  - **AArch64 NEON SIMD** inner loop (`<arm_neon.h>`) inside the 4-way parallel row ISP (`renderToYCbCr` measured at **`18.5 ms/frame`** on `1280×960`).
  - **Real EXIF APP1 writer** (`Make: Microsoft`, `Model: Lumia 950 XL`, `ExposureTime`, `FNumber: f/1.9`, `ISOSpeedRatings`, `FocalLength: 4.5 mm`, `26 mm` 35mm-equiv, `DateTime`).
  - **4× Digital Zoom** (`ANDROID_SCALER_CROP_REGION`, `FREEFORM`), **Tap-to-Expose** (`ANDROID_CONTROL_AE_REGIONS`), and **ROHM `BU242xx` Contrast-Detection Autofocus (CDAF) + Manual Focus (`LENS_FOCUS_DISTANCE`) + Hardware OIS**.
  - **On-demand native 20 MP (`5344×4016`) PureView still capture:** pauses 2×2 binned viewfinder, captures a `32,192,256 B` native `5344×4016 pRCC` frame, restores 2×2 binned preview in ~1.0 s, and encodes a rotated 21.42 MP EXIF JPEG.
- **Sensor Calibration & Mount Matrices (`#13`, patches `0200` + `0205`, `cityman-sensors.dtsi`, `CitymanFrameworksOverlay`):**
  - Verified exact mount matrices from ACPI `AROT`/`GROT`/`MROT`, W10M `qcSensors` `GROUP 10/12/13`, and `qcSensors8994.dll`: `ak09912` gets DT `mount-matrix = "-1", "0", "0", "0", "1", "0", "0", "0", "-1"` (read automatically by `ak8975` & LineageOS mainline Sensors HAL); `icm20x4x` (`0200`) gets `iio_read_mount_matrix()` (identity) + per-axis writable `IIO_CHAN_INFO_OFFSET`.
  - Root-caused the ~1.10 g flat Z reading to unapplied accelerometer zero-g bias (driver scale `598550 n(m/s²)/LSB` is exact for ICM-20630 ±2 g).
  - Patch `0205` (`tsl2772.c`): fixes 32-bit `int` lux overflow (`s64`/`div_s64`), fixes upstream `ch0 == 0` dark-room frozen-lux bug (now returns `0`), and reads DT `amstaos,als-time` (`238` = 18 cycles) & `amstaos,lux-table` (`582416 1090282 85965 129238`, Lumia 950 XL cover-glass `GA=11.2003, B=1.872, C=0.1476, D=0.2219`). Rescaled `config_autoBrightnessLevels` to calibrated lux (`10..20000`).
- **Additional Fixes & Probes (`#26`, `#18`, `#50`, `docs/performance.md`):**
  - **`#26` verified fixed (*Live*, shell `#165`):** `suspend-test.sh devices` resumed in 1 s (`rc=0`) with **0** `gcc_usb30_master_clk status stuck at on` warnings in `dmesg`.
  - **`#18` MSS GNSS (`QMI_LOC`) verified (*Live*, shell `#165`, RAM-only `MODEM_FS*`):** added safe read-only `loc` probe to `tools/modem/qmi-peek.c`; `qrtr-lookup` confirmed **`Service 16` (`Location service ~ PDS v2`, port `36`)** active on QRTR and QMUX (`QMI_LOC_GET_ENGINE_LOCK` answered `RESULT_SUCCESS`, no SIM required). Modem stopped cleanly afterward.
  - **`#50` fixed:** updated all 11 probe modules in `tools/phone/kmod/` (`gpu_probe`, `lpass_share`, `mdp_ats`, `mdss_probe`, `ocmem_lock`, `ocmem_regs`, `pll_relock`, `q6_ping`, `rpm_probe`, `smmu_probe`, `socver`) to return `0` with an empty `module_exit` so BusyBox `insmod` never runs them twice.
  - Refreshed `docs/performance.md` to reflect completed `#42` (Venus) and `#41` (interconnect scaling).
- **Final Deployment & 3-Session Cold-Boot Verification (`#41`, `01:10–01:14`, *Live*):**
  - `EFIESP`: `efiesp-cityman-k165-night.bin` (`760f577e296ba116b0be94f23686fd08368448cb05a7463e362009ee0dc619a2`, `vmlinuz.efi` `52a48735…`, `cityman.dtb` `c5d98c7d…`, 156 other entries byte-identical, `SbcpFlightPolicy.p7b` intact, readback OK).
  - `XBOOTLDR`: Android `#41` (`Image` `a6012460…`, `vmlinuz.efi` `f9a60547…`, `cityman.dtb` `c5d98c7d…`, all 5 files readback OK).
  - `super`: `3befe5ef763d4e457900e3db48a4573453d93caab6ca642a3e89f2ca9d856dd1` (full 6 GiB readback OK, `~/super-live.img` updated).
  - Cold-boot verification (`boot_completed=1` at `70.35 s`): **5/5** consecutive `ROHM BU242xx OIS+AF` opens across 3 Aperture sessions (Photo → Video → Photo reopen) with **0 errors**, **0 SMMU faults**, **0 VFE overflows**, **0 `pp done time out`**, **`xruns=0`** on both playback & capture, NEON ISP **`18.5 ms/frame`**, pulled **21.42 MP (`4008×5344`, `5.68 MB`) JPEG** with verified `Exif` (`Microsoft` / `Lumia 950 XL`) and **`1.07 MB` H.264+audio MP4**, plus verified `ak09912` `-1,0,0;0,1,0;0,0,-1`, `icm20x4x` `in_accel_z_offset`, and `apds9930` `582416,1090282,85965,129238` / `0` dark lux. All temporary captures deleted.

### 23 Dec 2026, 01:25–02:15: Overnight Batch 3 — Camera HAL v2.1 & Full HD 1080p Stereo-HAAC Camcorder Profiles (`#16`, `#42`, `#14`, `super` `9904b1db…`)

- **Unlocked Full HD 1080p / HD 720p Video + 48 kHz Stereo HAAC AAC Audio:**
  - Discovered `device/mainline/qcom-common`'s default `/vendor/etc/media_profiles_V1_0.xml` capped every Android camera app at `480p` (`640×480`) video with `8 kHz` mono `amrnb` (`12.2 kbps`) telephone audio and `memCap=20 MB` image decoding.
  - Added `android/device/microsoft/cityman/camera/media_profiles_V1_0.xml` (installed as `/vendor/etc/media_profiles_V1_0_cityman.xml` via `media_profiles_cityman.xml` and selected cleanly via `ro.media.xml_variant.profiles=_V1_0_cityman` in `vendor.prop`): `1080p` (`1920×1080 @ 30 fps`, `17 Mbps` H.264 + `192 kbps` `48 kHz` stereo AAC), `720p` (`1280×720 @ 30 fps`, `10 Mbps`), `480p` (`640×480 @ 30 fps`, `4 Mbps`), timelapse profiles, `h264` cap `1920×1088` @ `20 Mbps` (matching Venus `c2.v4l2.avc.encoder`), `aac` cap `320 kbps` stereo (`maxChannels="2"`), and `ImageDecoding memCap="96000000"` for native 20 MP stills.
- **Camera HAL v2.1 (`android/device/microsoft/cityman/camera/Imx230Camera.{h,cpp}`, `CameraSession.cpp`):**
  - **Fixed CDAF settle-frame & fine-sweep bugs:** added a 2-frame pipeline settle delay (`mAfSettle = 2`) after every `ROHM BU242xx` actuator step so V4L2 in-flight buffers drain before `computeSharpness()` scores the new DAC position; fixed `FineSweep` to sweep symmetrically around a latched `mFineCenterDac` instead of mutating the center mid-sweep; normalized sharpness by frame luma (`(gradSum << 8) / lumaSum`) and paused AE updates during active focus sweeps.
  - **Carl Zeiss radial Lens Shading Correction (LSC):** 65-entry Q8 LUT (`1.00×` center → `1.30×` corner) applied in both NEON YCbCr and JPEG paths.
  - **Full-NEON YCbCr + zero heap allocs:** vectorized Cb/Cr in NEON alongside Y with stack-allocated `srcXOff`/`colR2` and row prefetching.
  - **Faster, half-RAM native 20 MP stills:** discards 1 settle frame on mode switch to native `5344×4016`, unpacks each RAW12 row once into L1-resident rolling `uint16_t` buffers (9× fewer unpack ops), writes rotated RGB directly in cache-friendly 32-row strips (eliminating the second 64 MiB rotation buffer), and feeds `libjpeg` 16 scanlines per batch.
  - **Highlight-trimmed AWB + Camera2 AE state machine:** excludes clipped highlights (`>= 980`) and deep noise (`<= 24`) from Gray-World AWB and reports accurate `SEARCHING` / `PRECAPTURE` / `CONVERGED` / `LOCKED` AE states.
- **Cold-boot live verification on Android `#41` + `super` `9904b1db…` (`02:10–02:13`, *Live*):**
  - `super`: `9904b1db60e6c332307d3a4714548a4fcf464f3b89872ef6a29578a4c68e03ac` (99 MiB delta over `3befe5ef…`, full 6 GiB readback OK, `~/super-live.img` updated).
  - `ro.media.xml_variant.profiles=_V1_0_cityman` active; Aperture opened `stream 2: 1920x1080 fmt=0x23` in Video mode and recorded a clean **`3.19 MB` Full HD `1920×1080` (`avc1`) + 2-channel 16-bit stereo AAC (`mp4a`) MP4** with **`xruns=0`** on both playback (`hw:XL,0`) and HAAC capture (`hw:XL,2`).
  - Captured native **21.42 MP (`4008×5344`, `4.87 MB`) JPEG** with verified EXIF (`Microsoft` / `Lumia 950 XL` / `relumia-950xl`) in `1.43 s` encode time (`324 ms` settle+grab), **0 `pp done time out`**, **0 SMMU faults**, **0 `bu242xx` errors**, and verified calibrated sensors. All temporary captures deleted; phone left sleeping cleanly in Glance AOD for overnight soak.

### 23 Dec 2026, 08:42–14:55: 6h33m Soak Pass, Qualcomm Venus `/dev/video*` Permissions Fix (`#42`), Kernel `ccs` 2×2 Binning FPS & Hardware DPC (`0807`), and Camera HAL v2.3 (`#16`, `super` `df502f78…`)

- **6 h 33 min 34 s Uninterrupted Glance AOD Overnight Soak (`08:42`, *Live*):**
  - Android `#41` + `super` `9904b1db…` ran unattended for `23,613.88 s` with **0 resets**, **0 `pp done time out`**, `96% Full` (`40.7 °C`), and `apds9930` tracking `0 lux` dark room → `272 lux` morning daylight cleanly.
- **Qualcomm Venus `/dev/video*` Shared Ownership Fix (`#42`, `ce3db48`, `ueventd.cityman.rc`):**
  - Root-caused `c2.v4l2.avc.decoder` init failure (`V4L2Device: No devices supporting H264`) in third-party media apps (NewPipe): `/dev/video*` was set to `0660 cameraserver camera`, locking out `android.hardware.media.c2-service-v4l2` (runs as `media:mediadrm`). Changed `/dev/video*` to `0660 media camera` so both Venus (`user media`) and CAMSS (`group camera`) have `rw` access on cold boot.
- **Owner Battery Swap & W10M vs Android Reference Comparison (*Live*):**
  - Original degraded battery hit UVLO under `-2.12 A` peak load (`3397 mV` at `70%`); owner swapped to a healthy high-capacity spare battery (`51%`, `4.12 V` under Android load, `+635..680 mA` fast charging at `1200 mA CDP`).
  - Side-by-side comparison of stock W10M 20 MP captures (`ISO 64–160`, `10–40 ms`) against Android v2.1/v2.2 captures and `logcat-prev.txt` isolated all remaining camera quality and framerate bottlenecks:
    1. Upstream `ccs` computed `FRAME_LENGTH_LINES` from unbinned `pa_src.height` (`4016 + 86 = 4102`) in 2×2 binned mode (`2672×2008`), inserting 2,094 dead blanking lines and capping sensor output at `10.0 fps`.
    2. Scalar 4-quad per-pixel RAW12 unpack in v2.2's bilinear `renderToYCbCr()` cost `66–69 ms/frame`, dropping live viewfinder rate to `6.3–8.4 fps`.
    3. Unthresholded shot noise in `computeSharpness()` produced flat indoor scores (`68/70/74`) that caused `BU242xx` CDAF to lock at `dac=715` (~10 cm extreme macro) on room-distance scenes, and passive CAF triggered before AE converged.
    4. IMX230 on-sensor hardware defect/PDAF pixel correction (`0x0b05`/`0x0b06`) was left disabled by `ccs`, and stills lacked edge-directed demosaicing and chroma noise reduction.
  - All temporary pulled comparison photos were deleted immediately after inspection.
- **Kernel Patch `0807` (`tools/linux/patches/0807-media-ccs-fix-binned-frame-length-and-enable-dpc.patch`) & Camera HAL v2.3 (`android/device/microsoft/cityman/camera/`):**
  - **`0807` (`ccs.ko`, ABI-identical to `#41`):** divides `FRAME_LENGTH_LINES` height by `binning_vertical` (`2094` lines in 2×2 binning vs `4102` in 1×1 native), explicitly programs `FRAME_LENGTH_LINES`, `LINE_LENGTH_PCK`, and clamped `COARSE_INTEGRATION_TIME` in `ccs_start_streaming()` so mode switches inside the 1 s runtime-PM autosuspend window take effect, and enables `MASK_CORRUPTED_FRAMES` (`0x0105`), averaged `BINNING_WEIGHTING` (`0x0902=0`), `MAPPED_DEFECT_CORRECT_EN` (`0x0b05`), and `SINGLE_DEFECT_CORRECT_EN` (`0x0b06`) matching `0AEACA05.dcc`.
  - **Camera HAL v2.3 (`Imx230Camera.{h,cpp}`, `CameraSession.cpp`):** separable L1-cached `vld3_u8` NEON quad-row unpack + 8-wide 16-bit NEON vertical interpolation + pairwise-averaged 4:2:0 chroma; fast every-frame AE convergence (`<= ~41 ms` preview cap for smooth indoor viewfinder, automatically trading preview digital gain into up to `~78 ms` OIS-stabilized sensor exposure on 20 MP stills — verified `ISO 2000 → ISO 1063` at `exp=3200`); post-AE ISO-noise-thresholded Tenengrad CDAF across `190..710` DAC; 5×5 Hamilton-Adams / Malvar-He-Cutler edge-directed Bayer demosaic + Bayer outlier clamp + reversible 3×3 bilateral chroma denoise & cored luma unsharp mask (`Q=95`).
- **Cold-Boot Verification on Android `#41` + `super` `df502f78…` (`14:45–14:55`, *Live*):**
  - `super`: `df502f78e696277fcce7a3ae83a06474c42cac50436ef3aba603bc42d3b75d06` (100 MiB / 42 ranges delta over `f1f15726…`, written in `3 s`, full 6 GiB readback SHA-256 matched, cooled below `43 °C` before reboot, `~/super-live.img` updated).
  - `/dev/video0..7` verified `0660 media camera` on cold boot; `c2.v4l2.avc.encoder` / Venus initialized cleanly out-of-the-box.
  - Aperture verified `maxExp=2074` in 2×2 binned preview and `maxExp=4082` in native 20 MP capture (`32,192,256 B`, `exp=3200, iso=1063`), with live viewfinder rate climbing from `6.3 fps` (`isp=69.2 ms`) to **`16.5 fps` (`isp=29.1 ms`)** even face-down at max dark integration (`exp=1700`) under post-boot thermal throttling. All test captures cleaned up.

### 23 Dec 2026, 15:18–17:20: `qcom-camss` 400 MHz VFE / 266.67 MHz CSID Clock Fix (`0802`) & Camera HAL v2.4 Pure-NEON `30 fps` ISP (`#16`, `super` `bea91952…`)

- **Root-Cause Diagnosis of Off-Charger Camera Test on v2.3 (*Live*):**
  - Owner tested `super` `df502f78…` unplugged in office lighting (4 20 MP photos + 2 preview screenshots; deleted immediately after inspection): reported slow preview, bad image quality, and heat.
  - Direct inspection + live `/sys/kernel/debug/clk/camss_*/clk_rate` telemetry during active streaming uncovered **5 exact hardware & ISP root causes**:
    1. **`qcom-camss` (`0802`) severely underclocked `CSID0` to `100 MHz` and `VFE0` (`+ csi_vfe0`) to `80 MHz` during active streaming!** Upstream `csid_set_clock_rates()` (`min_rate = link_freq / 4 * 1.05 = 88.2 MHz`) picked `100 MHz` (`200 Mpx/s` max < `224 Mpx/s` sensor input at `336 MHz` DDR), and `vfe_set_clock_rates()` (`pixel_clock * 12 / 64 = 42 MHz`) picked the lowest `80 MHz` floor. Under Android display/GPU/CPU bus contention, `CSID0`/`VFE0` RDI0 FIFOs overflowed mid-line (dropping 16-byte AXI words = 1-byte `SRGGB12P` phase shift → vertical orange/blue Bayer-shift streaks) and across frame boundaries (stitching halves of consecutive frames into a 50/50 mid-frame split and stalling preview to ~5 fps).
    2. **CDAF macro misfocus (`dac=550..708` on 4 m room scenes):** those 1-pixel vertical FIFO-overflow streaks generated huge `|dx| > 500` Tenengrad spikes that swamped real optical focus gradients, and `s >= mBestSharpness` broke flat-score ties toward `710` (10 cm macro).
    3. **Mint-green indoor AWB (`midRGB ≈ 144, 169, 130` vs W10M `113, 108, 105`):** v2.3's `targetR * targetB <= 2.30f` clamp and `0.15 * 1.06f` D65 sky prior cut both `R_gain` and `B_gain` by ~10–15% under 4000K office LEDs (`true R*B ≈ 2.75`).
    4. **Neon-magenta clipped lamps:** white-balanced `(r, g, b)` exceeded `959` (`~1440, 959, 1440`) without pre-CCM clamping, so the green CCM row (`-57*R + 412*G - 99*B`) pulled Green down to ~215 while Red & Blue clipped at 255.
    5. **CPU heat & `gammaLut` spills:** 24 scalar `gammaLut[...]` stack spills per 8 pixels (`153,600` lookups/frame) kept 3 cores busy at ~30 ms/frame.
- **Fixes (`0802` + Camera HAL v2.4):**
  - **`tools/linux/patches/0802-media-qcom-camss-add-msm8994-support.patch` (`qcom-camss.ko`, ABI-identical to `#41`):** set `csiphy0..2_timer` to `{ 200000000 }` (`200 MHz`), `csi0..3` to `{ 266670000 }` (`266.67 MHz`, also clocking `csi0phy`/`csi0pix`/`csi0rdi` at `266.67 MHz`), and `vfe0/1` floor to `400000000` (`400 MHz` Nominal `MMPLL0/2`, also clocking `csi_vfe0` at `400 MHz`). Hot-verified live: `active clocks: vfe0=400000000 csi0=266666666`, `2672×2008` @ `600 MHz` DDR (`menu[8]`) streams **`31.71–31.72 fps` (`seq_d=29/29`, `row_jumps=0`)** across `2672×2008 ↔ 5344×4016` transitions and runtime-suspends (`vfe_gdsc` off) when idle.
  - **`android/device/microsoft/cityman/camera/Imx230Camera.{h,cpp}` (v2.4):**
    - Switched sensor link to **`menu[8]` (`600 MHz` DDR)** so every exposure up to `2074` lines (`31.23 ms` = `1/32 s`) runs at the full **`31.71 fps`** sensor rate (`15.058 µs/line`), with exact `15.058 → 30.603 µs/line` OIS exposure handoff for native `5344×4016` 20 MP stills (verified `ISO 1719 → ISO 825` at `exp=2124` = `65.0 ms`).
    - Replaced all scalar `gammaLut` spills and `lscLut` gathers in `renderToYCbCr()` with 100% register-resident AArch64 NEON (`vaddq_s16` separable LSC + pipelined 2-cycle `vrsqrteq_f32` `FRSQRTE` sRGB + vectorized `vzip1_u8` NV12/NV21 chroma pack + fast unzoomed horizontal gather).
    - Clamped WB channels to `959` pre-CCM and added a smooth `831..959` achromatic highlight roll-off in both NEON preview and 20 MP JPEG paths so bright lamps roll off to pure neutral white (`255, 255, 255`).
    - Removed the `2.30f` AWB product clamp (widened to `3.60f` with `4×` Planckian-band neutral patch weighting and `1.03×` W10M warm-neutral R balance).
    - Added `|dx|,|dy| <= 360` impulse filtering, `>2%` step hysteresis toward macro, and `<15%` / `<90` low-contrast fallback to hyperfocal room focus (`dac=265`) in `BU242xx` CDAF.
- **Deployment & Cold-Boot Verification (`17:05–17:20`, *Live*):**
  - Recharged cleanly in Linux shell with `qnoc-msm8994` + `FB_BLANK_POWERDOWN=4` at `+747..+895 mA` (`40.7–41.7 °C`, `1200 mA` CDP).
  - `super`: `bea9195223f90e2bfeeb2b36eceebdd4131da1b8c8fdfa27d8e89891a5f55d1e` (65 MiB / 44 ranges delta over `aa9ffc15…`, written in `3 s`, full 6 GiB readback SHA-256 matched, `~/super-live.img` updated; `qcom-camss.ko` `ffc86d4f…`, `ccs.ko` `a0537399…`, `android.hardware.camera.provider-service.cityman` `c79e1a4f…`).
  - Cold-boot verification on LineageOS `#41`: Aperture viewfinder preview verified visually clean (**zero vertical streaks, zero mid-frame split, pure-white highlight roll-off, neutral AWB**), live viewfinder framerate **`26.7–30.7 fps`** (`isp=26.9–30.3 ms` even at max `exp=2074/2074`), `BU242xx` CDAF locked cleanly at hyperfocal `dac=262..293`, native 20 MP capture (`32,192,256 B`) restored 2×2 preview in `100 ms` with **0 VFE overflows** and **0 SMMU faults**. All temporary files cleaned up.

### 23 Dec 2026, 17:25–19:00: W10M VFE 4.6 Disassembly, Hardware Bayer-to-NV12 ISP (`VFE_LINE_PIX`), and Camera HAL v3.0 (`#16`, Android `#48`, `super` `3181e6fd…`)

- **W10M Driver & Tuning Disassembly (`qccamisp8994.sys`, `qccamcore8994.sys`, `0AEACA05.dcc`):**
  - Disassembled the phone's W10M Qualcomm VFE 4.6 ISP driver and decoded Microsoft's `0AEACA05.dcc` IMX230 tuning pack (28-point Planckian AWB locus `1887K..25000K` and 7 illuminant 3×3 CCMs).
  - Isolated four silicon-critical VFE 4.6 register facts verified live on hardware with SMPTE color-bar TPG and dark-frame BLC captures (`tools/phone/cam-cap.c` updated with `scomp` compose selection and `bench` grab mode):
    1. **`CAMIF_SUBSAMPLE_CFG_1` (`0x3c4`) = `0`** (NOT `0xffffffff`, which enabled 15× CAMIF frame skip = `2.11 fps` and caused `VFE reg update timeout` on `5344×4016`; setting `0` restored exact **`31.710 fps`**, `31.5357 ms/frame` across 90 frames, zero timeouts).
    2. **`CORE_CFG` (`0x050`) bit 4 (`COMPOSITE_REG_UPDATE_EN`) = `0`** in single-VFE mode.
    3. **`CHROMA_ENHAN` (`0x728..0x748`) exact BT.601 coefficients** (`V0=0x4d, V1=0x96, V2=0x1d, A=0x00800080, B=0x0faa0faa, C=0x00800080, D=0x0fd60fd6`): verified across all 8 SMPTE color bars to **±1 LSB** BT.601 RGB.
    4. **`COLOR_CORRECTION` (`0x69c..0x6c8`) GBR channel order + WB-excess BLC `CC_OFFSET` compensation:** verified via SMPTE row-scaling (`Ch0=G, Ch1=B, Ch2=R`) and dark-frame capture with `wb=207,128,220` + 4000K CCM (`Y p50 = 0.0, mean = 1.08, U = 128.04, V = 128.14` — completely neutral black floor with zero shadow tint).
- **Kernel Patches (`0802` / `0803`) & Camera HAL v3.0:**
  - `tools/linux/patches/0802-media-qcom-camss-add-msm8994-support.patch`: raised VFE0/VFE1 `.line_num = 4` (exposing `msm_vfe0_pix` → `msm_vfe0_video3` and `msm_vfe1_pix` → `msm_vfe1_video3`), added VFE1 clock rates, and added `vfe_formats_pix_8x94` (Bayer → `NV12`).
  - `tools/linux/patches/0803-media-qcom-camss-add-vfe-4-6-for-msm8994.patch` (`camss-vfe-4-6.c`): implemented full VFE 4.6 hardware PIX pipeline (CAMIF → DEMUX/WB → DEMOSAIC → COLOR_CORRECTION → GAMMA → CHROMA_ENHAN → SCALER → WM0/WM1 NV12) with live `vfe46_{wb,ccm,gamma}` module parameters.
  - `android/device/microsoft/cityman/init/init.cityman.rc`: grants `cameraserver:camera 0664` on `/sys/module/qcom_camss/parameters/vfe46_{wb,ccm,gamma}` after `modprobe`.
  - `android/device/microsoft/cityman/camera/{Imx230Camera.h,Imx230Camera.cpp,CameraSession.cpp}` (v3.0): streams viewfinder/video directly from VFE 4.6 HW PIX (`2672×2008 → 1280×960 NV12`, automatic CPU NEON fallback if unavailable), runs closed-loop NV12 AE + Microsoft `0AEACA05.dcc` 28-point Planckian AWB & CCT-interpolated CCM live into VFE 4.6 hardware, eliminates `BU242xx` focus breathing via 3-frame settle + `SettleLock` + scene-change-gated passive CAF + pre-still AF lock wait, and switches seamlessly on-demand to `RDI0` (`5344×4016 pRCC`) for 20 MP stills with OIS exposure handoff and matching `0AEACA05.dcc` CCM.
- **Deployment & Cold-Boot Verification (`18:07–19:00`, *Live*):**
  - `XBOOTLDR`: Android `#48` (`Image` `94d889fd…`, `vmlinuz.efi` `6b91e9b4…`, `cityman.dtb` `c5d98c7d…` matching `EFIESP`, all 5 files readback OK).
  - `super`: `3181e6fdf0a34d60ebb30a6b7a18e564f5729c1ef9dc6923b63e4f614ba3ba13` (100 MiB / 42 ranges delta over `bea91952…`, written in `4 s`, full 6 GiB eMMC read-back SHA-256 matched, `~/super-live.img` updated).
  - Cold-boot verification on LineageOS `#48` (`audio-state=ok`):
    - `/sys/module/qcom_camss/parameters/vfe46_{wb,ccm,gamma}` verified `cameraserver:camera 0664`; `video5: msm_vfe0_video3` exposed.
    - LineageOS Aperture live preview: `IMX230 VFE 4.6 HW PIX streaming started (2672x2008 -> 1280x960 NV12)` at **`31.711 fps`** (`copy/isp=7.87–12.6 ms`, provider CPU down from ~250% to ~45% of 1 core), live `vfe46_wb=207,128,220` / `vfe46_ccm=543,-234,-53,-100,457,-101,-5,-284,545` / `vfe46_gamma=2,256`.
    - **Zero focus-breathing wave:** `BU242xx CDAF locked: dac=260` once and held steady across the entire session and post-capture recovery.
    - **Native 20 MP capture + HW PIX recovery:** switched to RDI0 `5344×4016 pRCC` (`226 ms`), captured `32,192,256 B` RAW12P (`exp=4082, iso=963, af=260, cct=4300K`), restored VFE 4.6 HW PIX preview (`260 ms`), encoded `5344×4016` JPEG (`8,241,021 B`, `orient=270`), and resumed preview at **`31.7084 fps` (`copy/isp=7.87 ms`)**.
    - Clean session close (`fda0ac00.camss` `runtime_status=suspended`), Quick Settings torch verified (`torch_ok=1`), **0** VFE violations, **0** `VFE reg update timeout`, **0** SMMU faults, and **0** `pp done time out` in `dmesg`. Test capture and temporary files cleaned up.


### 23 Dec 2026, 19:15–21:10: W10M Disassembly-Driven Camera VFE 4.6 v3.1 (LINEARIZATION, 17×13 Carl Zeiss LSC, Native 1080p HW PIX Video & Video OIS, `#16`, Android `#50`, `super` `347ea189…`)

- **W10M Disassembly (`qccamisp8994.sys`, `qccamrearsensor_primarySMIApp8994.sys`, `0AEACA05.dcc`):**
  - Decoded W10M's exact VFE 4.6 front-end `LINEARIZATION` (`0x408..0x448`, DMI `0x01/0x02`), 17×13 `MESH_ROLLOFF` geometry solver (`SUB_00519b20`, `0x5a0..0x5c0`, DMI `0x1d/0x1e` & `0x21/0x22`) + Carl Zeiss lens-shading tables (`D65`/`TL84`/`CIE_A`) from `0AEACA05.dcc`, W10M `vfe_set_scale_cfg()` exact `N/M` ratio fix, IEC-sRGB gamma toe, and `BU242xx` video panning OIS (`0x0521 = 0x06`).
- **Kernel Patch (`0803`) & Camera HAL v3.1 (`f40af04`):**
  - `tools/linux/patches/0803-media-qcom-camss-add-vfe-4-6-for-msm8994.patch`: added front-end `LINEARIZATION` BLC with Q9 full-scale stretch, 17×13 `MESH_ROLLOFF` LSC with live `vfe46_lsc` (`0=off/1=D65/2=TL84/3=CIE_A`), exact W10M scaler `N/M`, and IEC-sRGB tone curve. Verified live in shell: dark frame `Y=0.00, U=128.00, V=128.00` across 100% of frame; mid-gray TPG smooth symmetric corner gain; native `1920×1080` HW PIX 10/10 frames clean.
  - `android/device/microsoft/cityman/camera/{Imx230Camera.{h,cpp},CameraSession.cpp}` + `init/init.cityman.rc`: dynamic HW PIX sizing (`1280×960` Photo, `1920×1440 crop +180 → 1920×1080` Full HD Video, `1280×960 crop +120 → 1280×720` HD), live CCT `vfe46_lsc` switching, `BU242xx` video panning OIS (`ois_mode=2`), and 3-way parallel NV12 copy (`12.6 → 7.24 ms`).
- **Cold-Boot Verification on Android `#50` (`Image` `4a1b7791…`) + `super` `347ea189…` (*Live*):**
  - Aperture Photo (`photo_lsc=2, photo_ois=1`, `7.24 ms` copy, 20 MP `8.02 MB` JPEG) and Full HD 1080p Video (`video_lsc=2, video_ois=2`, native `1920×1080 NV12` @ `31.52 fps`, `1.75 MB` MP4, `c2-service-v4l2` 0.0% idle CPU), `camss_pm=suspended`, `audio-state=ok`, 0 faults.

### 23 Dec 2026, 21:15–22:32: Hardware GPS/GNSS in LineageOS — RAM-Only MSS + Standalone AIDL `IGnss` V3 HAL over `QMI_LOC` (`#18`, Android `#51`, `EFIESP` `152111cd…`, `super` `6adbc09c…`)

- **W10M Modem & QMI Disassembly (`qcremotefs8994.sys`, `qcmbb8994.sys`, `qcqmux8994.sys`, `dsdt.dsl`):**
  - Verified ACPI `PILC.PGCM` (`0x07000000..0x0e900000`) has unused 1 MiB at `0x0e800000..0x0e900000` strictly inside `PGCM` with zero overlap against active Qualcomm Venus (`0x0e200000..0x0e700000`, 5 MiB) or `pil_metadata_mem` (`0x0e700000`, 16 KiB; `qcdsp28994.mbn` metadata is `8,028 B`).
- **Implementation (`78daa0b`):**
  - `tools/linux/dts/cityman-modem.dtsi`: disables bogus `&rfsa_mpss_mem`, tags `&mba_mem` (`0x06e80000`, 1.5 MiB) as `qcom,rmtfs-mem` client `1`, splits `memory@e704000` to carve out `mss_mba_mem` (`0x0e800000`, 1 MiB), and adds `mss_halt` + `remoteproc@fc880000` (`qcom,msm8994-mss-pil`, `rproc->auto_boot = false`).
  - `android/device/microsoft/cityman/init/cityman-modem.sh`: crash-loop-guarded (`/metadata/cityman/modem-state`, `modem-off`), waits uptime `>= 25 s` & `vbat >= 3650 mV`, copies `MODEM_FS1/2/G/C` strictly read-only into tmpfs `/dev/efs` (eMMC never written), starts `cityman-rmtfs -o /dev/efs`, boots MSS, opens `DATA5_CNTL` via DPM, and sets DMS mode `1` (`lowpower`: cellular RF off, GNSS active without SIM).
  - `android/device/microsoft/cityman/gnss/`: standalone pure-C++ AIDL `IGnss` V3 HAL (`android.hardware.gnss-service.cityman`) over `AF_QIPCRTR` speaking `QMI_LOC` v2 (`service 16`), `STANDALONE=4`, WGS-84 ellipsoid (`0x1A`), GPS/GLONASS/BeiDou/Galileo/QZSS/SBAS SVID mapping, UTC time injection, zero coordinate logging, and `EX_UNSUPPORTED_OPERATION` on all unimplemented extensions (required because AOSP's `frameworks/base/services/core/jni/gnss/Gnss.cpp` checks `checkAidlStatus()` without checking returned `sp<>` for null; caught & fixed on first cold boot from `GnssPsdsAidl::setCallback` SIGSEGV).
- **Shell Coexistence Test & Cold-Boot Verification (*Live*):**
  - Shell `#183` + `EFIESP` `152111cd…` (`cityman.dtb` `1f659fc2…`, 156 W10M entries byte-identical): booted Venus (`HFI dec=0x33fe enc=0x3026`) AND MSS (`mba.b00` at `0x0e800000` + `qcdsp28994.mbn`) simultaneously with **0 TZ resets**, `QMI_LOC` v2 service `16` port `37`, and `DATA5_CNTL` → `/dev/wwan0qmi0` DMS `lowpower` OK.
  - Cold-booted LineageOS `#51` (`Image` `ad815d18…`) + `super` `6adbc09c…` (66 MiB delta, full 6 GiB readback matched): `adsp` and `fc880000.remoteproc` both `running` (`29.86 s → 34.03 s`), `modem-state=ok`, `audio-state=ok`, `venus_pm=suspended`, `camss_pm=suspended`, `gps provider` enabled in `dumpsys location` (`Qualcomm MSM8994 QMI_LOC v2 (cityman)`), and a 12-second live `LocationManager` probe verified `QMI_LOC_START_REQ` → `GNSS SV report: count=20` → `QMI_LOC_STOP_REQ` cleanly (0 crashes, zero coordinates logged).

### 23 Dec 2026, 22:33–23:07: W10M Audio Ground-Truth Tuning (`#14`), Performance Lead #1 Audit & `README.md` Refresh (Android `#52`, `EFIESP` `064cdd53…`, `super` `3ef5b01b…`)

- **W10M Audio Disassembly (`qcauddev8994.sys`, `dsdt.dsl` `AUDD.HPAM`, `Global_cal_8994.acdb`, `Codec_cal_8994.acdb`):**
  - **`0409-asoc-tas2552-add-tas2553-battery-tracking-and-apt.patch` + `cityman-audio.dtsi` (`ti,tas2553-hpam-init`):** programs W10M's missing TAS2553 battery-tracking brownout limiter & Class-G APT init registers (`0x0B=0x80`, `0x0C=0x81`, `0x0D=0xA9` active, `0x0E=0x18` idle / `0x38` active, `0x0F=0x08`, `0x14=0x07`, `0x02 |= IVSENSE_EN` → `0x67` idle / `0xEE` active). `Speaker Driver Playback Volume` remains strictly safety-capped at `8` (`+1 dB`) without ADSP FBSP.
  - **`0407` + `0401` + `cityman-audio.dtsi` (WCD9330 MBHC & `INTR1`):** wired TLMM GPIO 72 (`IRQ_TYPE_EDGE_RISING`, pull-down, DSDT `AUDD._CRS` `0x0048`) to `&wcd9330`; applied W10M init fixes (`0x090=0x04`, `0x1A6=0x55`, `MICB_{1,3,4}` pull-downs, `MICB_2_CTL |= 0x10`, `MICB_2_MBHC=0x41`); implemented W10M `PAGEmbha` NC mechanical insert-detect (`0x14D=0x10`, `0x14A=0x1E → 0x1F/0x1D` with 1 ms settle), SAR ADC plug classification (`< 300 mV` 3-pole headphone vs `300..2475 mV` 4-pole headset), and 5-button thresholds (`0–10 / 11–35 / 36–80 / 81–150 mV` → `KEY_MEDIA`, `KEY_VOICECOMMAND`, `KEY_VOLUMEUP`, `KEY_VOLUMEDOWN` in `0401`).
  - **`HiFi.conf` & `cityman-audio.sh` (W10M `Codec_cal_8994.acdb` gains):** `HPHL/HPHR Volume` `14 → 16` (`-6.0 dB` stock W10M), `ADC2 Volume` `12 → 8` (`+12.0 dB`), `DEC5 Volume` `90 → 84` (`0 dB`), HAAC `DEC1/DEC3 Volume` `104 → 96` (`+12 dB` headroom).
- **Performance Lead #1 (`docs/performance.md`) & `README.md` Refresh:**
  - Traced `NotificationShade`'s `4×15 MiB` gralloc churn to `NotificationShadeWindowControllerImpl.applyVisibility()` (`View.INVISIBLE` → WMS destroys `SurfaceControl` → `ViewRootImpl.destroySurface()`). Documented why keeping `45–60 MiB` of unswappable GPU GEM buffers pinned permanently on a 3 GB RAM device would worsen zram/GC pressure on the UI thread (73/78 late frames) merely to save ~0.12% of all-CPU time (0 GPU-late frames); closed Lead #1 cleanly.
  - Updated `README.md` hardware status matrix to match current mainline Linux 6.12 + LineageOS 24.0 reality across all subsystems.
- **Deployment & Cold-Boot Verification on Android `#52` (`Image` `52e74c92…`, `vmlinuz.efi` `53ad1d27…`, `cityman.dtb` `6af17160…`, `EFIESP` `064cdd53…`, `super` `3ef5b01b…`, *Live*):**
  - `EFIESP` `064cdd53…` written & readback-verified (156 W10M entries byte-identical, `SbcpFlightPolicy.p7b` present); `XBOOTLDR` synced (all 5 hashes verified); `super` `3ef5b01b…` (69 MiB delta, 3 s, full 6 GiB readback matched, `~/super-live.img` updated); cooled to `40.7 °C` before reboot.
  - Live cold-boot verification (`uptime=126 s`, 0 crashes, 0 `q6adm`/SLIMbus/SMMU faults):
    - `audio-state=ok`, `modem-state=ok`, `adsp=running`, `fc880000.remoteproc=running`, `camss_pm=suspended`, `venus_pm=suspended`, `gps provider` enabled.
    - TAS2553 I2C2 (`1-0040`) live register readback: `02=67`, `0b=80`, `0c=81`, `0e=18`, `0f=08`, `12=08`, `14=07` — 100% exact W10M `HPAM` match with safety cap preserved.
    - WCD9330 live readback: `msmgpio 72 Edge wcd9330-mbhc` registered (IRQ 88, `cnt=0`, zero false triggers while unplugged), `mbhc_status: 0x20 inserted=0 jack=0x0 mv=0 irq=88 cnt=0`, regs `090=04, 094=7d, 14a=1f, 14d=10, 1a6=55`, `tinymix` `Speaker=8, HPHL/R=16, DEC1/3=96`, `Lumia 950 XL Headset Jack` reporting `KEY_MEDIA/KEY_VOICECOMMAND/KEY_VOLUMEUP/KEY_VOLUMEDOWN` + `SW_HEADPHONE_INSERT/SW_MICROPHONE_INSERT`.

---

## 24 Dec 2026

### 08:30–09:20: Camera VFE 4.6 Green-Preview & Unclocked MMIO Watchdog Crash Fix (`#16`, Android `#53`, `super` `82cfcdf6…`)

- **Morning Unplugged User Test Diagnosis (W10M Disassembly + Live Silicon Reproduction):**
  - Owner tested `#52` unplugged and reported smooth viewfinder FPS but an all-green preview and a sudden death at full battery (~92–94% SOC, warm `48.2 °C`, `-2.015 A` discharge). `resets.log` showed `POFF_REASON1 = 0x04` (PMIC watchdog bite, not thermal `0x10`/`0x40` and not UVLO `0x20`).
  - **Root cause #1 — All-green preview (`LINEARIZATION` Q9 vs Q11):** Disassembling `qccamcore8994.sys` (`0x00528a08..0x00528a26`, `0x005292f0..0x005293d8`) proved VFE 4.6 (`hw_ver == 0x60000000`) uses **14-bit (`0x3fff`)** knee points and **Q11 (`2048 = 1.0x`)** slopes, whereas Q9 (`512`) is only for older VFE 4.0/4.4. With Q9, `LINEARIZATION` ran at `0.266×` slope per segment with `+512` sawtooth jumps at every knee (`736, 1216, ...`). Because IMX230 raw `G` is ~1.6× higher than `R`/`B` before `DEMUX` WB, `G` crossed `736` while `R`/`B` stayed trapped in segment 1 — reproduced live on IMX230 solid-color TPG (`R=150, G=210, B=150`): `lsc=0` gave neutral gray (`R=100.3, G=115.8, B=106.5`) while `lsc=2` exploded to pure green (`R=0.0, G=131.2, B=0.0`), while 20 MP stills bypassed VFE PIX via `RDI0`.
  - **Root cause #2 — `POFF1 = 0x04` PMIC watchdog bite (reproduced live):** `vfe46_isp.active_pix_vfe` was only cleared in `vfe_set_module_cfg(vfe, 0)`. Any halt/reset/error/power-down path left `active_pix_vfe` non-NULL while VFE0 clocks/GDSC were off, so the next `vfe46_{wb,ccm,gamma,lsc}` write touched unclocked VFE0 MMIO (`0xfda10000`), hard-hanging the bus until the PMIC watchdog bit.
- **Fix in `tools/linux/patches/0803-media-qcom-camss-add-vfe-4-6-for-msm8994.patch`:**
  - Updated `vfe46_write_linearization()` to exact 1:1 BLC subtraction across the full 14-bit `[blc..16383]` range with VFE 4.6 Q11 slope `s[1..8] = 2048U`, and updated `vfe46_write_rgb_gamma()` (`lin_active`) to map `[0..full_in - blc]` cleanly when front-end linearization is active.
  - Added `vfe46_clear_active_pix()` in `vfe46_disable()`, `vfe46_pm_domain_off()`, `vfe_global_reset()`, `vfe_halt_request()`, and `vfe_set_module_cfg(..., 0)`, plus `vfe46_get_live_pix_vfe_locked()` (`power_count > 0 && stream_count > 0`) and lock-safe `vfe46_pix_reg_update_nolock()` across all four `vfe46_param_*_set()` handlers.
- **Live Silicon & Cold-Boot Verification (`#53`, `super` `82cfcdf6…`, *Live*):**
  - Shell `qcom-camss.ko` live sweep (`64, 128, 256, 512, 1023`): `lsc=2` now matches `lsc=0` to **0.0 counts** at frame center across the entire range (`0.0`, `78.0`, `129.0`, `186.0`, `254.0`), with clean Carl Zeiss radial corner lift and zero dark-corner lift (`0.0`); room-light gray (`R=150, G=210, B=150`) now renders clean neutral gray (`R=101.2, G=116.7, B=107.4`, matching `lsc=0`); repeated idle/unclocked `vfe46_*` sysfs writes after `STREAMOFF` passed with zero hangs.
  - Delta-flashed `super.img` (`82cfcdf68506a4134bdb860b2b6d89eebbd5388ee4e0fdada0f1f6dd09d86e8a`, 68 MiB / 46 ranges, 3 s write, full 6 GiB readback matched, `~/super-live.img` updated) and synced `XBOOTLDR` (`vmlinuz.efi` `c4810cd6…`, `Image` `a961165d…`, `cityman.dtb` `6af17160…`). Cooled to `40.5 °C` before reboot.
  - Cold-booted LineageOS `#53`: Aperture preview ran at **`31.71 fps`** (`copy/isp=5.40–8.08 ms`, `BU242xx CDAF locked`, `vfe46_lsc=2`, `vfe46_gamma=2,256`), native 20 MP capture (`5344×4016`, `8,874,884 B` JPEG) + `PIX → RDI0 → PIX` recovery passed cleanly, `camss_pm=suspended` on close, `adsp` + `fc880000.remoteproc` running in DMS `low-power` mode, and zero VFE/SMMU/AVC errors. Test JPEG removed.

### 11:00–13:55: UVLO/Thermal Boot-Loop Guard (`#37`/`#45`), Opt-In MSS & Persistent `cityman_rmtfs` (`#18`, `EFIESP` `fdc0d33d…`, `super` `f24bb59e…`)

- **UVLO Boot-Loop Diagnosis & Hardening:**
  - Spare battery #2 (high internal resistance, ~350–400 mΩ: `3.457 V` at `-1.15 A` / 66% SOC) triggered a UVLO shutdown (`POFF1 = 0x08`) followed by 3× Android early-boot UVLO resets (`POFF2 = 0x20`). Because `tools/linux/initramfs/init` only checked `POFF_REASON1 = 0x04` (watchdog bite) and `BATT < 25%`, an aged cell with `SOC >= 25%` could still UVLO boot-loop.
  - **`tools/linux/initramfs/init`:** `boot_android()` now reads both `POFF_REASON1` (`0x80c`) and `POFF_REASON2` (`0x80d`, two single-line `dd` reads only) and stays in the low-power Linux shell on `POFF1 = 0x04` (watchdog bite), `POFF2 = 0x20` (battery UVLO), or `POFF2 = 0x10`/`0x40` (thermal trip). Rebuilt shell kernel `vmlinuz.efi` (`5d3f9873…`) and repacked `EFIESP` (`fdc0d33d61a1b0ebe0a60a22507a0032375f0187ad1345e6fb24b82aec81dfb4`; 156 W10M entries verified byte-identical, `SbcpFlightPolicy.p7b` present, `cityman.dtb` `6af17160…`).
- **Opt-In Hexagon MSS & Persistent `cityman_rmtfs` (`#18`):**
  - Previously `cityman-modem.sh` spawned `cityman-rmtfs` in the background of an `oneshot` `init` service, so Android `init` `SIGKILL`ed `cityman-rmtfs` as soon as `cityman_modem` exited at ~93 s, and MSS stayed powered unconditionally even when GPS was unused.
  - **`android/device/microsoft/cityman/init/init.cityman.rc` + `cityman-modem.sh`:** removed unconditional `start cityman_modem` from `on post-fs`; moved `cityman-rmtfs` into its own persistent `service cityman_rmtfs /vendor/bin/cityman-rmtfs -o /dev/efs` controlled by `vendor.cityman.rmtfs=1|0`; added live property triggers `persist.debug.cityman.modem=1` (`start cityman_modem`) and `persist.debug.cityman.modem=0` (`start cityman_modem_stop` → cleanly stops `remoteproc1` + `cityman_rmtfs`).
- **Flash & Cold-Boot Verification on Battery #1 (*Live*):**
  - Flashed `EFIESP` (`fdc0d33d…`, readback matched) and delta-flashed `super` (`f24bb59e54b6d3c62a5e29315df074297402a6097569f6b104b44166bff0657c`, 66 MiB / 45 ranges, 3 s write, full 6 GiB readback matched, `~/super-live.img` updated). Cooled to `41.2 °C` (`77%`, `4.33 V`, `+718 mA`) before cold boot.
  - Cold-booted LineageOS `#53` (`boot_completed=1`): `EFIESP` passed the `POFF1`/`POFF2` check cleanly; `fc880000.remoteproc` remained off at boot (only `adsp` running, 0 `rmtfs` processes).
  - Verified live opt-in toggle: `setprop persist.debug.cityman.modem 1` started `cityman_rmtfs` in its own `init` service (`PPID 1`, `init.svc.cityman_rmtfs=running`) and booted `fc880000.remoteproc` into DMS `low-power` mode (GNSS `QMI_LOC` ready) in 4 s (`139.11 → 143.04 s`); `setprop persist.debug.cityman.modem 0` cleanly stopped both `fc880000.remoteproc` (`offline`) and `cityman_rmtfs` (`stopped`). `vfe46_lsc=2`, `camss_pm=suspended`, 0 faults; left with `persist.debug.cityman.modem=0`.



### 13:55–14:12: VFE 4.6 Full-Precision PIX (`0x088 = 0x3000`), GNSS `QRTR` Spam Fix & Zero-Wave Camera 3A/CDAF (`#16`, `#18`, Android `#54`, `super` `94a7d9f2…`)

- **VFE 4.6 PIX 6-Bit Posterization Root Cause & Fix (`tools/linux/patches/0803-media-qcom-camss-add-vfe-4-6-for-msm8994.patch`):**
  - Disassembled W10M `qccamisp8994.sys` (`0x0041fa04..0x0041fa98`): at `0x0041fa7e`, W10M unconditionally writes `0x00003000` (bits `[13:12] = 3`) to `VFE_0_BUS_IO_FORMAT_CFG` (`0x088`). Leaving `0x088` at reset default `0x0` truncated the PIX Bayer front-end to 8 bits (dropping bits `[3:0]` before `DEMUX`), crushing 10-bit IMX230 down to 6-bit (~48 discrete brightness levels).
  - Added `VFE_0_BUS_IO_FORMAT_CFG = VFE_0_BUS_IO_FORMAT_CFG_PIX_FULL` (`0x00003000`) in `vfe_set_camif_cfg()`. Verified on live silicon in the Linux shell: TPG sweep (`raw = 15, 16, 20, 24, 31, 32`) moved from `0, 53, 53, 53, 53, 76` to smooth `51, 53, 59, 66, 74, 76`; live `1280×960` NV12 scene reached `241 / 256` unique luma values with zero posterization or banding; 6× consecutive `PIX → RDI0 20 MP → PIX` switches passed cleanly (`~0.8 s/cycle`).
- **GNSS `QRTR` Lookup Leak Fix (`android/device/microsoft/cityman/gnss/QmiLocClient.cpp`):**
  - `readerLoop()` previously re-sent `QRTR_TYPE_NEW_LOOKUP` on every 2 s `poll()` timeout (`pr == 0`) while MSS was off. Because Linux `net/qrtr/ns.c` retains each `NEW_LOOKUP` as a persistent subscription, this leaked lookup slots until `QRTR client node exceeds max lookup limit!` spammed `kmsg`. Removed the redundant re-send so `NEW_LOOKUP` is issued once per socket open.
- **Camera HAL AE Pumping & CDAF Scaling Fix (`android/device/microsoft/cityman/camera/Imx230Camera.{h,cpp}`):**
  - Live Aperture testing on Android `#54` exposed two remaining 3A issues:
    1. `update3A()` wrote exposure/gain on every frame without waiting for IMX230's 2-frame sensor pipeline latency, causing ISO oscillation (`111 ↔ 984`) whose brightness swings tripped the raw 8×6 luma-grid scene-change detector and re-triggered CDAF every ~4 s (the "focus-breathing wave"). Added `mAeSkipFrames = 2` after `applyExposureAndGain()` and exposure-normalized the 8×6 luma grid comparison.
    2. `computeSharpnessNv12()` scaled 8-bit NV12 gradients by `<< 6` before dividing by `lumaSum` (~10M), integer-truncating real viewfinder gradients to `0` (`scores=0/0/0`). Changed scaling to `<< 12` (`minSignal = 64`, `noiseFloor = 8 + iso/64`, center 50% ROI) and extended `kCoarseSweep` macro reach from `670` to `800`.
  - Added PIX-stop timing log in `captureFullResFrame()`.
- **Build, Flash & Live Verification (Android `#54`, `XBOOTLDR` `450b3e14…`, `super` `94a7d9f2…`, *Live*):**
  - Synced `XBOOTLDR` (`Image` `450b3e14…`, `vmlinuz.efi` `db824298…`, `cityman.dtb` `6af17160…`, `ramdisk.img` `64944289…`, `cmdline.txt` `eefae434…`, all readback-verified) and delta-flashed `super.img` (`94a7d9f22c6eef0da62040de2bdcf4db0dd4136b395498045520e6b22e11c4e3`, 66 MiB / 45 ranges, 3 s write, full 6 GiB readback matched, `~/super-live.img` updated).
  - Verified live in LineageOS `#54`: `qrtr_lines=0` at `92.5 s` uptime; Aperture HW PIX preview locked at `31.71 fps` (`copy/isp=5.0–10.5 ms`), completely smooth 10-bit gradients, flat `iso=298` and `cct=3781K` (`±0 K`), single macro CDAF lock (`dac=828`, `scores=65/72/79, settled=83`) with zero focus-breathing waves, and 4 consecutive native 20 MP (`5344×4008`) `PIX → RDI0 → PIX` still captures (`100–104 ms` PIX stop, `~330 ms` 32 MB RAW12P capture, `~5.6 MB` JPEG saved) with zero hangs or watchdog resets.

### 14:45–15:42: Factory IMX230 NVM AF Calibration & BU242xx 12-Bit Focus Range Fix (`#16`, `XBOOTLDR` `753cceda…`, `super` `a0046c8e…`)

- **Root Cause (Live IMX230 NVM Dump + W10M `qccamrearsensor_primarySMIApp8994.sys` Disassembly):**
  - Handheld Aperture testing reported lens buzzing/vibration during focus sweeps and soft room focus with CDAF pegging at `dac=828` (`scores=7908/8056/11833` still rising).
  - Read all 32 SMIA++ NVM pages (`2,048 B`, 4-byte CCI bursts via `0x0A00..0x0A43`) from live IMX230 (`7-0010`) and decoded the AF block at `af_addr = 0x266` using the exact W10M `cam_drv_SMIApp_parse_nvm_af_data` (`0x41a900`) and `cam_drv_calculate_af_details` (`0x41c508`) bit-field layout:
    - `position.rest` (bottom mechanical hard stop) = **`630`** (`0x0276`)
    - `position.far_end / infinity / hyperfocal` = **`900`** (`0x0384`)
    - `position.macro` (10 cm) = **`1161`** (`0x0489`, `900 + 261`)
    - `position.near_end` (top mechanical hard stop) = **`1457`** (`0x05B1`, `1271 + 186`)
  - The previous `150..850` clamp could never even reach infinity (`900`), and every open, coarse sweep (`190..560`), and soft-park (`150 → 1`) drove the closed-loop Hall VCM 70–629 counts past its `630` bottom hard stop, saturating the coil and buzzing/heating the actuator.
- **Fix & Live Verification (*Live*):**
  - Verified `630 → 900 → 1050 → 1161 → 1300 → 1450 → 630` directly on `7-003e` over `/dev/i2c-7` (all read back exact with `0x05F3 = 0x00`).
  - Updated `tools/linux/patches/0806-media-i2c-add-rohm-bu242xx-ois-af-driver.patch` (`BU_FOCUS_MIN=500`, `BU_FOCUS_INF=900`, `BU_FOCUS_MAX=1550`, `BU_FOCUS_PARK=630`, smooth `1100 → 900 → 630` soft-park) and `android/device/microsoft/cityman/camera/Imx230Camera.{h,cpp}` (`kFocusMin=630`, `kFocusInf=900`, `kFocusMacro=1161`, `kFocusMax=1450`, `kCoarseSweep={870, 920, 980, 1050, 1130, 1220, 1320}`, `kFineStepDac=18`).
  - Rebuilt Android + shell kernels, synced `XBOOTLDR` (`Image` `753cceda…`, `vmlinuz.efi` `e18a0a9f…`, `cityman.dtb` `6af17160…`), and delta-flashed `super.img` (`a0046c8e98294fa63e95b2ecc7a713ac2720c75dc987d976e35c4082f136701a`, 94 MiB / 44 ranges, 3 s write, full 6 GiB readback matched, `~/super-live.img` updated).
  - Cold-booted LineageOS (`rohm-bu242xx 7-003e: ROHM BU242xx OIS+AF actuator registered (focus 500..1550)`, 0 `QRTR` errors): Aperture locked cleanly on the first sweep at **`dac=922`** (`center=920, scores=9919/11409/10529, settled=11437`), delivering a razor-sharp `31.71 fps` (`copy/isp=4.97 ms`) preview with flat `iso`/`cct` and a clean `7.76 MB` native 20 MP (`5344×4016`) still (`102 ms` PIX stop, `343 ms` RAW12P capture, 0 errors).

### 15:55–16:52: Software Thermal & Power Wins — W10M QFPROM CPR Open-Loop CPU Voltages, `schedutil`/RT-uclamp Tuning, CAMSS Clock Scaling & Camera HAL Polish (`#19`, `#16`, `EFIESP` `5ecded94…`, `XBOOTLDR` `28eac7a6…`, `super` `a7ad1b3d…`)

- **Profiling & W10M `QCpep8994.sys` Disassembly:**
  - Live Android idle profiling (`cityman950xl`, `500 mA` USB) exposed three major software power sinks:
    1. Both CPU clusters ran at worst-case open-loop CPR corner ceilings (`A53 1.000–1.180 V`, `A57 0.900–1.225 V`), heating idle A57 cores to `68–74 °C` (`cpu-spc-a57` stays disabled due to TZ USB hangs).
    2. Mainline Linux defaults `sched_util_clamp_min_rt_default = 1024` and `schedutil/rate_limit_us = 412 us` slammed both clusters to max frequency on every 60 Hz RT wakeup (`SurfaceFlinger`/`hwc3`), generating `147,692` A53 transitions in ~23 min and burning `12.9%` CPU in `sugov:0` alone.
    3. `qcom-camss` pinned `csi0..3 = 266.67 MHz` (`MMPLL0`), `csiphy_timer = 200 MHz`, and `vfe0/1 >= 400 MHz`; Camera HAL woke 2 helper threads (`parallelForRows`) 32×/sec for `1280×960` NV12 copies and ran 3A luma grids on every frame.
  - **Hardware safety note (24 Dec):** reading the full 4 KiB `/sys/bus/nvmem/devices/qfprom0/nvmem` (`0xfc4bc000`–`0xfc4bcfff`) hit a TrustZone XPU-protected fuse row and triggered an immediate hardware reset (cleanly recovered via `EFIESP`). Documented in `CLAUDE.md` to read only verified HLOS-readable offsets.
  - Disassembled W10M `QCpep8994.sys` (`0x489c78` QFPROM reader, `0x481030` open-loop voltage math, `0x489dd2` PVS margin table, `0x4bd334` corner table): confirmed W10M reads only 5 HLOS-readable QFPROM words (`+0xb0` speed bin, `+0x1f4` PVS version, `+0x450..+0x458` 6-bit sign-magnitude CPR offsets at `10 mV/step` subtracted from corner ceiling when `bit 5 == 1`) and never touches `mem-acc`. Live reads on this unit (`speed_bin=0`, `pvs_ver=4`, `apc0` `0x21/0x28/0x2a/0x2a`, `apc1` `0x27/0x27/0x2a/0x2a`) yield raw fused open-loop voltages `-70` to `-100 mV` below ceiling while retaining `+25..35 mV` extra headroom above W10M's own PVS-v4 closed-loop reductions.
- **Changes Implemented:**
  - `tools/linux/dts/cityman-thermal.dtsi` + `cityman-cpufreq.dtsi`: exposed the 3 HLOS-readable QFPROM CPR cells (`cpr_apc0@450`, `cpr_apc1_lo@454`, `cpr_apc1_hi@458`), wired them to `cityman_cpu_clk`, and widened PM8994 `s8`/`s11` minimum constraints (`850 mV` / `750 mV`).
  - `tools/linux/patches/0049-clk-qcom-msm8994-cpr-open-loop-voltages.patch`: hooks `CPUFREQ_CREATE_POLICY` in `clk-cpu-8994.c` to apply each chip's own QFPROM CPR raw open-loop offsets to the shared A53 and A57 OPP tables right before `cpufreq-dt` registers the Energy Model (toggleable via `clk_cpu_8994.cpr_open_loop=0`, safe no-op on older DTBs).
  - `tools/linux/patches/0802-media-qcom-camss-add-msm8994-support.patch`: added lower safe steps (`csiphy_timer: 100/200 MHz`, `csi0..3: 100/240/266.67 MHz`, `vfe0/1: 320..600 MHz`), moving `csi0` off `MMPLL0` onto `240 MHz` `GPLL0` and `vfe0` RDI0 from `400 -> 320 MHz`.
  - `android/device/microsoft/cityman/init/init.cityman.rc`: sets `sched_util_clamp_min_rt_default = 256` and `schedutil/rate_limit_us = 4000` at boot (plus `debug.cityman.{rt_uclamp,sugov_rate_us}` A/B properties).
  - `android/device/microsoft/cityman/camera/Imx230Camera.cpp`: switched 1:1 NV12 viewfinder copy to single-threaded contiguous `memcpy`/NEON (eliminating 2 helper-thread wakeups 32×/sec), throttled locked/converged 3A grid & AE/AWB sampling to every 4th frame, and tightened CDAF blank-surface fallback (`minSignal=140`, `125%` peak-to-valley ratio) so tapping featureless surfaces holds infinity instead of wandering to macro.
- **Verification & Live Benchmarks (*Live*):**
  - **Linux shell (`EFIESP` `5ecded94…`, `cityman.dtb` `3a368dba…`):** verified live PMIC rails dropped to `A53: 920/920/1015/1080 mV` (`384/768/960/1555 MHz`) and `A57: 830/830/930/1060/1125 mV` (`384/633.6/960/1536/1958 MHz`). Under 8-core `1555/1536 MHz` SHA-256 load (`1200 mA` USB), mean draw dropped `-603 -> -523 mA` and minimum battery voltage rose **`+245 mV`** (`3484 -> 3729 mV`). Full 30 s all-OPP `dvfs-torture.sh 30 88` passed cleanly (`hops=126`, `hashes=188`, `result=OK`, `thermal_stop=0`).
  - **LineageOS 24.0 (`XBOOTLDR` `Image` `28eac7a6…`, `vmlinuz.efi` `18af83bf…`, `super` `a7ad1b3d…`, delta 68 MiB / 46 ranges, 6 GiB readback matched, `~/super-live.img` updated; cold-booted at `41.2 °C`):**
    - Confirmed `s8=920 mV`, `s11=1060 mV @ 1536 MHz`, `rt_uclamp=256`, `sugov_rate_us=4000`, `sugov:0` eliminated from top processes.
    - Settled lockscreen idle (`500 mA` USB): **`-382 -> -208 mA`** (`~174 mA` / `~0.7 W` saved). Direct 2-round live A/B of `rt_uclamp=256, sugov=4000` vs `1024, 412`: **`-83 mA`** settled idle (`-549 -> -466 mA`), **`2.3×` fewer A53** (`1758 -> 778`) and **`3.7×–4.8×` fewer A57** (`595 -> 160`) frequency transitions per 10 s window.
    - Aperture live viewfinder (`31.71 fps`, `csi0_clk_src=240 MHz`, 0 overflows, CDAF lock `dac=882`): **`-1108 -> -999 mA`** even with unthrottled `1536 MHz` A57 (vs `960 MHz` cap before). Native 20 MP capture (`5344×4016`, `8.06 MB` JPEG, `103 ms` PIX stop, clean `PIX -> RDI0 -> PIX`): peak burst dropped **`-1706 -> -1525 mA`** (`-181 mA`), battery peak **`48.5 -> 45.5 °C`** (`-3.0 °C`).


### 19:00–22:40: Zero-Copy DMABUF Camera Viewfinder, Pure-NEON 20 MP Pipeline, `v4l2_codec2` Overload Fix & W10M Per-Frequency CPR Interpolation (`#16`, `#19`, `#42`, Android `#60`, `EFIESP` `e59eb415…`, `super` `0e9d1a54…`)

- **Camera HAL Zero-Copy `V4L2_MEMORY_DMABUF` Viewfinder & Pure-NEON 20 MP Pipeline (`android/device/microsoft/cityman/camera/{Imx230Camera,CameraSession}.{h,cpp}`):**
  - Replaced `V4L2_MEMORY_MMAP` + CPU NV12 copy in `Imx230Camera` / `CameraSession` with direct `V4L2_MEMORY_DMABUF` import of SurfaceFlinger's `1280×960` gralloc NV12 buffers (`yStride=1280, cStride=1280, cStep=2, uvOff=1228800, zeroCopy=YES`) directly into VFE 4.6 PIX DMA.
  - Resolved an AB-BA lock inversion (`processCaptureRequest` `mLock → mQueueLock` vs `workerLoop` `mQueueLock → mLock`) by precomputing `PendingRequest::dmabufEligible` under `mLock` and raised DMABUF in-flight depth from `2 → 3` (Ping + Pong + 1 queued) so VFE 4.6 never drops every 3rd frame (`21.14 → 31.71 fps`).
  - Rewrote the 20 MP `5344×4016` software ISP post-pass (`enhanceRgbRow` + 5×5 Hamilton-Adams demosaic) using pure ARM64 NEON (`vqtbl1_u8` Q15 reciprocal LUT + `vqrdmulhq_s16`, branchless 2-pixel Bayer pair loops, 4 threads, `JDCT_IFAST`).
  - Verified *Live* in Aperture off flashed `super` `0e9d1a54…`: `IMX230 HW-PIX-DMABUF rate: 31.7104 fps, copy/isp=0.00 ms`, `camera.provider` CPU dropped **`46.8 % → 7.3–8.0 %`** (`~6×` reduction), steady viewfinder net-charged on 1200 mA CDP while cooling, and native 20 MP `5344×4016` Q=95 JPEG capture dropped from **`2.70 s → 1.42–1.50 s`** (`demosaic+enhance=979..993 ms`, `jpeg=488..522 ms`, `7.2–8.2 MB` JPEG).
- **W10M Camera PDAF & VFE 4.6 ISP Blocks Disassembly (`qccamrearsensor_primarySMIApp8994.sys`, `qccamisp8994.sys`):**
  - Mapped IMX230 PDAF ROI registers (`0x31b0`, `0x3150..0x3156`, `0x31b4..0x31bb`) and bottom CSI-2 ancillary frame-stats unpacker (`0x40ec80`, 772 bytes RAW10-to-u32); PDAF-to-DAC conversion sits in closed userspace DLLs and needs CSI-2 VC/DT metadata streams not in mainline `ccs`, so factory-NVM 12-bit BU242xx CDAF remains the active path.
  - Mapped VFE 4.6 ISP blocks (`0x400..0x778`, including 3-register `CHROMA_SUPPRESSION` at `0x74c/0x750/0x754`, `MODULE_COLOR_EN BIT(6)`); deferred enabling hardcoded `CHROMA_SUPPRESSION` until daylight visual tuning is available.
- **Qualcomm Venus / `v4l2_codec2` Overload Fix & Video Verification (`android/patches/external/v4l2_codec2/0004-decoder-init-size-zero-and-cap-input-buf.patch`):**
  - Root-caused `qcom-venus: HW is overloaded, needed: 1966080 max: 1281600`: `V4L2Decoder::setupInputFormat()` passed default-constructed `ui::Size()` (`-1×-1` → `0xffffffff` → clamped to `4096×4096`), slamming `vcodec0_clk_src` to `510 MHz` / `VDDCX` turbo before `SOURCE_CHANGE`, and allocated `8 × 8 MiB = 64 MiB` of contiguous DMA input buffers.
  - Patched `V4L2Decoder::setupInputFormat()` to pass `ui::Size(0, 0)` and cap non-secure MMAP `inputBufferSize` to `2 MiB` (`16 MiB` total CMA, saving `48 MiB` per decoder).
  - Stress-tested Venus in Linux shell across H.264 1080p60 (`52.6–149.0 fps`), HEVC 1080p60 (`70.5 fps`), VP8 720p60 (`149.1 fps`), 25-DMABUF `msm_gem` `V4L2Decoder` teardown loops (`5×`), 2× concurrent 25-DMABUF instances (`156 MiB` mapped), abrupt mid-decode close, and concurrent 8-core SHA-256 `dvfs-torture` (`hops=102, hashes=156, OK`) — all clean.
  - Verified *Live* in LineageOS `#60` (`super` `0e9d1a54…`): Glimpse H.264 1080p60 (`c2.v4l2.avc.decoder`, `0%` `media.swcodec`), HEVC 1080p60 (`c2.v4l2.hevc.decoder`, `0%`), VP8 720p30 (`c2.v4l2.vp8.decoder`, `0%`), H.264+AAC with mid-decode `am force-stop` (`SURVIVED_FORCE_STOP=YES`, `+409 mA` net charging), and live NewPipe YouTube playback (`c2-service-v4l2=22.5%`, `650%` idle, 0 crashes) all ran cleanly with **0 `HW is overloaded` warnings** and **0 IOMMU faults**.
- **W10M Per-Frequency CPR Interpolation (`tools/linux/patches/0049-clk-qcom-msm8994-cpr-open-loop-voltages.patch`) & `cpu-spc-a57` Investigation (`QCpep8994.sys`):**
  - Disassembled `QCpep8994.sys` `0x4899e4` and dumped the W10M per-OPP ceiling/floor tables (`0xd63d4..0xd66b0`): implemented exact linear MHz interpolation between the 4 fused corners (`SVS2/SVS/NOM/TUR`), rounded up to PMIC `5 mV` steps and clamped to W10M per-OPP floors while retaining `+25..35 mV` open-loop headroom. Intermediate OPPs dropped by `-25..-70 mV` (`A53`: `384 MHz 920→890 mV`, `864 MHz 1015→970 mV`, `1248 MHz 1080→1050 mV`; `A57`: `768 MHz 930→875 mV`, `1248 MHz 1060→990 mV`, `1344 MHz 1060→1005 mV`, `1728 MHz 1125→1080 mV`).
  - Live RAM-only `kexec` verification on Linux shell `#203` (`500 mA` USB baseline): `A53@864MHz` dropped `-313.6 → -265.7 mA` (`-47.9 mA`), `A57@1728MHz` dropped `-1133.1 → -1076.2 mA` (`-56.9 mA`), and a full **60 s 8-core all-OPP SHA-256 `dvfs-torture.sh 60 88`** passed cleanly (`hops=252, hashes=378, result=OK, tmax=88, thermal_stop=0`).
  - Confirmed from `QCpep8994.sys` that W10M has zero PSCI/HVC calls and drives all 11 SAW2/SPM + Q-channel blocks directly (`SPM_PHYS_CONFIG`/`SPM_QCHANNEL_CONFIG`), explaining why the signed Qualcomm EL2 HYP PSCI `0x00010003` path on A57 hung during USB traffic on 16 Dec; `cpu-spc-a57` stays disabled. Hardware safety note: probing `0xf908b060`/`0xf9019000` via `devmem` triggered an immediate reset (documented in `CLAUDE.md`); hardware closed-loop RBCPR was left unimplemented in favor of the race-free interpolated open-loop table.
- **Audio, Connectivity, GNSS & Full Regression Suite (*Live*, Android `#60`, `EFIESP` `e59eb415…`, `XBOOTLDR` `Image` `04b37bfc…`, `super` `0e9d1a54…`, delta 67 MiB / 45 ranges, 6 GiB readback matched, `~/super-live.img` updated):**
  - Audio speaker (`MultiMedia1` TAS2553, PGA capped at `8`) + HAAC stereo mic (`MultiMedia3` `DMIC1+DMIC3`) 1000 Hz loopback verified (`+26.6 dB` / `+35.5 dB` SNR, 0 glitches).
  - Wi-Fi 5 GHz 802.11ac (`780/866 Mbps`, `-41 dBm`, `0%` ping loss, `7.84 ms` avg); Bluetooth enable/profiles (`GattService`/`A2dpService`/`HeadsetService`/`AVRCP`) verified; opt-in MSS/GNSS (`persist.debug.cityman.modem=1 → 0`) verified clean boot/shutdown with `qrtr_spam=0`.
  - Final `tools/android/fps-bench.sh weekend-final-k60` at native `1440×2560` (`1200 mA CDP`, `jeita t3`, `0` `pp done` timeouts): **Settings `60.0 fps`** (`p50=9 ms`, `+135 mA` net charging), **Drawer `58.1 fps`** (`+254 mA`, `0` client composition), **Shade `55.4 fps`** (`208/228` at 16 ms, `p50/p90/p99 21/48/69 ms`, `+130 mA`, `0` client composition), **Recents `58.0 fps`** (`0` client composition).


## 2026-12-25

### 23:00–09:40: Windows Hello 850 nm NIR Iris Camera (`CAMT`), Eye-Safe PMI8994 IR Illuminator (`FLHT`), AIDL `IFace` V5 Biometric HAL, Dark-Office Flash & Idle Polish (Android `#62`, `EFIESP` `c2c23562…`, `super` `9393e156…`)

- **W10M Disassembly & Hardware Bring-Up (`CAMT` / `FLHT` / `HWN0`):**
  - Disassembled `qccamsensor_tertiarySMIApp8994.sys`, `qccamplatform8994.sys`, `qccamflash8994.sys`, `qcpmic8994.sys`, and decoded `0C086101.dcc`:
    - Iris sensor is **"Siiri"** (`model_id = 0x0861` at 16-bit reg `0x0000`, 7-bit I2C `0x36` on HW CCI Master 0 `&cci_i2c0`, MCLK1 `9.6 MHz` on TLMM GPIO 14, XSHUTDOWN TLMM GPIO 102, supplies `L17 2.8 V` / `LVS1 1.8 V` / `S3 1.3 V` / `L3 1.2 V`), outputting native **`1920×1088` RAW10 (`Y10P`)** @ `29.90 fps` over 1 MIPI CSI-2 lane (`350.4 MHz` link frequency, `700.8 Mbps`) into **CSIPHY2** (`2+1` combo mode: `clock-lanes = <3>`, `data-lanes = <4>`, `lane_mask = 0x18`, `LN3_MISC1 = 0x06`, `LN4_MISC1 = 0x0a`, `GLBL_RESET = 0x10`) → **CSID3** (`CORE_CTRL_0 = 0x40`) → **ISPIF3** → **`VFE1_RDI0`** (leaving rear IMX230 on `VFE0` untouched).
    - IR illuminator (`FLHT`) is **PMI8994 SID 3 `0xD300`** (`type=0x18, subtype=0x01`, `vph_pwr_bbyp` raised to `4.0 V` only while active) driving LED1 (`<= 0x0A` = `137.5 mA`) + LED2 (`<= 0x0B` = `150.0 mA`, `287.5 mA` max combined) with `0xD340 = 0x15` (`220 ms` hardware safety cutoff) + hardware watchdog + `0xD3D0=0xA5`/`0xD3E4=0x01` torch enable.
    - Front scanning indicator LED is **PMI8994 SID 3 LPG** (`0xD000` / `0xB100..0xB300`, `qcom,pmi8994-lpg`).
- **Kernel Drivers & DT (`0802`, `0804`, `0808`, `0809`, `cityman-camss.dtsi`):**
  - `0802`: mapped `vfe_parent_dev_ops_{get,put}` `id %= vfe_num` on `CAMSS_8x94` so `CSID2`/`CSID3` power up cleanly on 4-CSID / 2-VFE hardware (fixes `-EINVAL` on `CSID3`).
  - `0804`: fixed `csiphy_get_lane_mask()` and `csiphy_lanes_disable()` to use `lane_cfg->clk.pos` instead of hardcoded lane 1, auto-enabled `cfg->combo_mode = 1` when `lane_mask == 0x18`, and OR'd bit 1 (`0x02`) into `LN3/4_MISC1` (`0x06`/`0x0a`) matching W10M bit-for-bit.
  - `0808` (`drivers/media/i2c/siiri-ir.c`): clean V4L2 subdev using exact 87 MSR + 30 mode writes from `0C086101.dcc`, plus 10 ms LVS1-held `-ETIMEDOUT` retry matching `leds-ms-hill` for 100% deterministic cold-boot probe on CCI master 0.
  - `0809` (`drivers/leds/leds-qcom-pmi8994-ir.c`): eye-safety-hardened `"ir:iris"` LED driver enforcing `<= 287.5 mA` ceiling, `220 ms` HW safety cutoff, `1800 ms` kernel auto-cutoff (strictly under W10M's `2000 ms`), and mandatory `2000 ms` cooldown (`<= 47%` duty cycle), plus `fault` and `cooldown_ms` sysfs attributes.
  - Live Linux shell verification (`#205`): `siiri-ir` streamed `1920×1088` `Y10P` (`2,611,200 B/frame`), IR-OFF mean `36.0` → IR-ON mean `182.0` (`+5×` 850 nm response in dark room), eye-safety auto-cutoff fired at `1876 ms` (`fault=0x00`, cooldown blocked re-enable), and rear 20 MP IMX230 streamed cleanly right after (`REAR_RC=0`).
- **Android AIDL `IFace` V5 Biometric HAL (`android/device/microsoft/cityman/biometrics/`):**
  - Built standalone `android.hardware.biometrics.face-service.cityman` (`FaceSensorType::IR`, `SensorStrength::WEAK`, `android.hardware.biometrics.face.xml`), discovering `siiri-ir → csiphy2 → csid3 → ispif3 → vfe1_rdi0` dynamically, rendering live mirrored grayscale NIR frames to `FaceEnrollOptions::surfacePreview`, driving eye-safe pulsed `ir:iris` + indicator LED, and running IR-ON minus IR-OFF anti-spoof differential checks + 256-dim HOG orientation matching with private `0600` per-user template & lockout persistence in `/data/vendor/cityman_iris/`.
- **Camera Flash Polish, GPU 388 MHz A/B, Idle CPU Audit & Cellular Blueprint:**
  - `CameraSession.cpp` / `Imx230Camera.cpp`: fixed Flash ON / Auto-Flash pre-capture + 6-frame flash-lit AE settle across `PIX → 20 MP RDI0` still capture (`ANDROID_FLASH_STATE_FIRED`, clean shutoff).
  - 2-round native 1440p A/B of `gpu_max=388000000` vs `628000000`: `388 MHz` regressed Settings (`59.9/59.6 → 56.6/55.3 fps`, `p50 9 → 17–20 ms`, `6×` more >16.7 ms frames) with no power win — kept `628 MHz` default (`docs/performance.md`).
  - `cityman-chg-watch.sh`: eliminated 9 `cat`/`sed` subshell forks per 5 s loop using pure `mksh` `read -r` + parameter expansion, cutting idle CPU from `6.5 %` to `< 0.5 %` (`3 s` CPU over 10 min).
  - Documented verified W10M QMI services (`/dev/wwan0qmi0`) and LineageOS 24.0 AIDL `IRadio` V4 (`libminradio`) architecture in `docs/cellular-blueprint.md`.
- **Cold-Boot LineageOS Verification & 10-Cycle Mixed Soak (*Live*, Android `#62`, `EFIESP` `c2c23562…`, `XBOOTLDR` `Image` `a8ab2e72…`, `vmlinuz.efi` `406c08cf…`, `cityman.dtb` `c8c329c5…`, `super` `9393e156…`, delta 68 MiB / 46 ranges, 6 GiB readback matched, `~/super-live.img` updated):**
  - 100% automatic cold-boot probe of `/dev/media0`, `siiri-ir`, `qcom-camss`, `leds-qcom-pmi8994-ir`, `leds-qcom-lpg`, and `leds-ms-hill`. `BiometricService` registered `ID(1), oemStrength: 255 (BIOMETRIC_WEAK), modality 8 (TYPE_FACE), state: 0`.
  - Live `dumpsys android.hardware.biometrics.face.IFace/default selftest`: `okOff=1 (mean=15.9)` → `okIr=1` → `okOn=1 (mean=162.1)` → `irDelta=200.8`, `sharp=25.4`, `qr=0 (OK)`, `fault=0x00`, `cooldown_ms=108`.
  - 10/10 consecutive mixed soak cycles (rear 20 MP DMABUF still + back-to-back Iris HAL live IR selftest + alternating 1080p30 Venus H.264 video & native 1440p Settings scroll) passed with **`0` HAL deaths, `0` crashes, `0` `pp done` timeouts, `0` IR faults**, settling cool and net-charging at **`75 %`, `42.0 °C`, `4.194 V`, `+283 mA` (`1200 mA target, jeita t3`)**.

### 09:45–11:46: USB-C DisplayPort Alt-Mode Blueprint, Padded-NV12 CAMSS Zero-Copy (`0810`), 4-Frame NEON 20 MP Night Stacking & Stage-1 Cellular/RIL AIDL `IRadio` V4 (`#16`, `#18`, Android `#63`, `XBOOTLDR` `Image` `dc4ade57…`, `super` `749b4aac…`)

- **USB-C DisplayPort Alt-Mode Read-Only W10M Disassembly (`docs/usbc-displayport-blueprint.md`):**
  - Disassembled `ice5lp_2k.sys`, `typecmux.sys`, `hdmidpi.sys`, and `qcdxkm8994.sys` (100% read-only; zero live `HD3SS460`/`UC120`/VBUS register touches):
    - Proved MSM8994 HDMI TX is at **`0xFD9A8000`** (not `0xFD9A0000`, which is `mdss_dsi1`) with a 6-region 20 nm QSERDES HDMI PHY/PLL (`0xFD9A8600..0xFD9A9200`, missing in mainline 6.12 `hdmi_phy.c`).
    - Proved `HDDP` (`MSHW1007`) is Analogix **`ANX7816`** (1-lane HBR2 `5.4 Gbps`, max `1920×1200@60` / `1080p60`, on `IC11` `0x38/0x39/0x3D/0x3F/0x40`) clocked at **`19.2 MHz`** (`PM8994 DIV_CLK3`, not mainline's hardcoded `27 MHz`), needing `DRM_BRIDGE_ATTACH_NO_CONNECTOR`, 19.2 MHz timers, and split `TX_P1` swing/pre-emphasis writes.
    - Decoded `UC120` (`LICE` / `MSHW1006`, factory-NVCM Lattice iCE5LP2K on SPI10 TLMM `53..56` CS0 — upstream `msm8994.dtsi` wrongly wired `gpio67` CS1 and `octagon.dtsi` wrongly bound `ice40-fpga-mgr` to its active-low `INT#` TLMM 95): pure SPI CC + USB-PD BMC PHY (`Reg 0x00..0x1B`, 2-byte read turnaround) ready for a ~350–450 LOC `tcpm` driver.
    - Verified `HD3SS460` (`CPSW` / `MSHW1009`) PMI8994 GPIO truth table (`GPIO 8=POL`, `GPIO 9=AMSEL`, `GPIO 10=EN` 1.8 V `M` = Pin Assignment D: 2-lane USB3 + DP, already set by `cityman-usb-ss.dtsi`) and `ANX7816` power/reset sequence (`DIV_CLK3` → 1 ms → `PMI GPIO 6=0` → 20 ms → `PMI GPIO 7=1`, omitting `BOOST1_B` and `PMI GPIO 5`), plus a 4-phase bring-up plan that protects the sole USB 3.0 SuperSpeed lifeline.
- **Padded-NV12 CAMSS Zero-Copy (`0810`) & 4-Frame NEON 20 MP Night Stacking (`#16`, `tools/linux/patches/0810-media-qcom-camss-add-padded-nv12-dmabuf.patch`, `android/device/microsoft/cityman/camera/`):**
  - `0810`: allows line-based PIX callers to place the NV12 UV plane at Android Gralloc's 16-row-aligned slice offset (`1920×1088 = 2,088,960` for `1920×1080`) via `plane_fmt[0].sizeimage = uv_off + uv_bytes` and refreshes `buffer->addr[]` in `video_buf_prepare()` for reused DMABUF slots.
  - Verified *Live* `gralloc 1920x1080 layout check: yStride=1920 cStride=1920 cStep=2 uvOff=2088960 zeroCopy=YES` directly into `VIDEO_ENCODER` buffers; also measured that dual-stream Aperture recording (`1920×1080` `MSM_BO_WC` write-combining encoder buffer + `1280×960` preview downscale) stalls CPU readback at `~70 MB/s` (`~13.8 fps`), whereas cached `V4L2_MEMORY_MMAP` sustains **`22.3–23.9 fps`** (`17 MB` `.mp4` in 10 s). Kept true zero-copy `0810` DMABUF for all single-stream `1280×960` Photo (`30.4–31.7 fps, 0.00 ms` copy) and single-stream `1920×1080` Video, and automatic cached `MMAP` fallback for dual-stream WC encoder + preview.
  - Added automatic **4-frame ARM64 NEON motion-guarded `RAW12P` night stacking** (`ISO >= 800`, 4 threads, `vld3_u8`/`vst3_u8` + adaptive `96 + (ref >> 3)` motion threshold, division-free finalize) in `Imx230Camera::captureFullResFrame()`: verified *Live* across 4 dark-office captures at `ISO 963` (`nightStack=4f`, `stackMs=507–532 ms`, `accepted=99%`, raw Bayer noise sigma dropped **`6.06 → 4.06` / `6.48 → 4.50` / `8.19 → 6.31`**, `-23..33%` raw noise / `+2.3..3.5 dB` SNR).
- **Stage-1 Cellular / RIL AIDL `IRadio` V4 HAL (`#18`, `android/patches/hardware/interfaces/0001-minradio-drop-fuzzer-sanitize.patch`, `android/device/microsoft/cityman/radio/`):**
  - Built `android.hardware.radio-service.cityman` on AOSP `libminradio` + `QmiQmuxClient` over `/dev/wwan0qmi0` (`DATA5_CNTL`), declaring `IRadioConfig/default` + `IRadio{Modem,Sim,Network,Data}/slot1` (V4) and `android.hardware.telephony.data.xml` (no `calling`/`messaging` so `RILJ` skips `IRadioVoice`/`IRadioMessaging`), plus `/dev/wwan0qmi0 0660 radio radio` in `ueventd.cityman.rc` and `hal_radio_default_exec` in `file_contexts`.
  - Uses Bionic's `__system_property_wait()` futex watcher on `vendor.cityman.modem.ready` for **zero idle wakeups (`00:00:00` CPU)** when `persist.debug.cityman.modem=0` (default).
  - Verified *Live* on cold-booted LineageOS `#63` (`super` `749b4aac…`, `XBOOTLDR` `Image` `dc4ade57…`, delta 65 MiB / 46 ranges, 6 GiB SHA-256 readback matched, `~/super-live.img` updated):
    - `modem=0`: `com.android.phone` binds all 5 interfaces cleanly, reports `RadioState::UNAVAILABLE`, `/dev/wwan0qmi0` untouched, `0` crashes.
    - `modem=1`: MSS reaches `ready=1` in `6–8 s`, HAL connects QMUX, sets crisp single-line `gsm.version.baseband=MPSS.BO.2.5.c4.3-00024-M8994FAAAANAZM-1  1`, reads real IMEI privately (`imeiPresent=yes`, never logged), reports real UIM `CARDSTATE_ABSENT` consistently on both `IRadioConfig` and `IRadioSim`, and transitions DMS `lowpower → online` (`RadioState: OFF → ON`).
    - `modem=0`: cleanly releases/closes `/dev/wwan0qmi0` and sends `RadioState::UNAVAILABLE` with zero warnings.
    - End-to-end regression confirmed: 1080p30 video (`22.32 fps`, `17 MB`/10 s), zero-copy `1280×960` Photo (`30.36 fps`, `0.00 ms`), 20 MP 4-frame night stack (`accepted=99%`, `8.19 → 6.31`), Iris HAL (`siiri` + `FLHT`, `fault=0x00`), and DCIM cleaned (`total 0`).



### 10:00–16:40: USB-C DisplayPort Alt-Mode (Phases 1–2 Live on Silicon, Phase 3 Staged), NEON Camera 1080p30 & 20 MP Polish, Iris Timing Hardening, Stage-2 Cellular RIL & NFC Idle Fix (Day-1 `#216`, Android `#64`, `super` `f695ba35…`)

- **Track 1 — USB-C DisplayPort Alt-Mode (`0900`–`0902`, `cityman-usbc-dp{-phase12,}.dtso`, `tools/phone/dp-{bench.c,probe.sh}`, `docs/usbc-displayport-blueprint.md`):**
  - Disassembled W10M `qcdxkm8994.sys` 20 nm QSERDES HDMI PHY/PLL (`0` mismatches across all `45` modes / `1,170` register bytes) and wrote 3 kernel patches built cleanly into both Day-1 (`ANDROID=0`, `#216`) and Android (`ANDROID=1`, `#64`) kernels:
    - `tools/linux/patches/0900-drm-msm-hdmi-add-msm8994-20nm-phy.patch`: adds `drivers/gpu/drm/msm/hdmi/hdmi_phy_8994.c` (GDSC-safe cached `recalc_rate`/`is_enabled`, exact 41 COM + TX0..3 + `COM+0x150`/`PHY+0x0A4` lock poll) and fixes mainline Linux 6.12 `drivers/clk/qcom/mmcc-msm8994.c` (`extpclk_clk_src` `.ops = &clk_byte_ops` + `.name = "hdmipll"` parent fallback).
    - `tools/linux/patches/0901-drm-bridge-anx78xx-19m2-no-connector-typec.patch`: extends `analogix-anx78xx` with optional `19.2 MHz` `xtal` (`SP_XTAL_FRQ_19M2`, `xtal_100k=192`), `20 ms` `PD->RESET` settle, optional `dvdd10`/`hpd-gpios`/`irq`, primary I2C client reuse on `0x38`, `DRM_BRIDGE_ATTACH_NO_CONNECTOR`, and `.hpd_notify`.
    - `tools/linux/patches/0902-usb-typec-tcpm-add-cityman-uc120-driver.patch`: adds strictly sink-only `drivers/usb/typec/tcpm/tcpci_cityman_uc120.c` (`microsoft,cityman-uc120`, 2-byte full-duplex SPI turnaround `rx+2`, rejects VBUS source & VCONN, never touches `BOOST1_B` or PMI8994 GPIO 5).
  - **Verified *Live* on real silicon in RAM-only Day-1 Linux `#216` with PC USB 3.0 RNDIS intact and `HD3SS460` untouched (`cityman-usbc-dp-phase12.dtso`):**
    - **Phase 1A (`UC120` on `blsp2_spi4`, TLMM `53..56` CS0, `RPM_SMD_DIV_CLK3` 19.2 MHz):** `cityman-uc120 spi0.0: Lumia 950 XL UC120 probed: reg05=0x40 (vbus=1) reg07=0x72 (CC2, rp=3) sig=0x84`, `PMI_GPIO4=1`, `TLMM_95=1` — matches live cable orientation (`POL=1`) bit-for-bit.
    - **Phase 1B (`ANX7816` on `blsp2_i2c5`, PMI8994 GPIO 6=`693` PD=0, 25 ms, GPIO 7=`694` RESET_N=1):** read **`chip_id = 0x7816` (`ver = 0xab`)** on `TX_P2 (0x39)` and woke `RX_P0 (0x3F)`.
    - **Phase 2 (MSM8994 20 nm HDMI PHY/PLL + MDP5 `INTF3`):** `msm_hdmi_phy fd9a8600.phy` locked **`pclk = 148,500,000 Hz`** (`VCO = 1,485,000,000 Hz`, `tx_band = 1`); `clk_summary` showed `hdmipll -> extpclk_clk_src -> mdss_extpclk_clk` at `148.5 MHz`; `dp-bench hdmi-scanout` drove live `1920×1080@60` color bars verified on `ANX7816` `RX_P0 (0x3F) 0x14`: `0x88 (CLK_DET=0, DE_DET=0)` → **`0x8b (CLK_DET=1, DE_DET=1)`** (6/6 polls) → `0x88` on disable.
    - **Phase 3 (staged for physical USB-C DP monitor):** `analogix_dp.ko`, `analogix-anx78xx.ko`, `tcpm.ko`, and `tcpci_cityman_uc120.ko` all loaded cleanly on silicon with zero unresolved symbols; full `tools/linux/dtso/cityman-usbc-dp.dtso` ready for monitor plug-in.
- **Track 2 — Camera NEON Video/20 MP Acceleration, Handheld Night-Stack Registration & Iris HAL Hardening (`#16`, `android/device/microsoft/cityman/{camera,biometrics}/`):**
  - Rewrote `Imx230Camera::renderNv12ToYCbCr()` downscale with ARM64 NEON 16-wide vertical blend + `vqtbl1_u8`/`vqtbl2_u8` 8-wide horizontal Y & 16-byte UV resampler: live Aperture dual-stream 1080p30 recording (`1920×1080` encoder + `1280×960` preview) rose from `22.3–23.9 fps` (`17.7 ms`) to **`28.0–30.32 fps`** (`copy/isp 10.86–13.2 ms`), with verified `.mp4` A/V track sync **`+11.6 ms`** (`vide 4.732 s` @ `27.90 fps` / `soun 4.720 s`, `10.2 MB`).
  - Added 16-pixel-wide ARM64 NEON Hamilton-Adams 5×5 demosaic + `processRgb` on the 20 MP `directX` path in `renderToJpeg()`: `demosaic+enhance` dropped from `~950 ms` → **`549 ms`** (`1.73×` faster; `jpeg=542 ms`, **`1.09 s`** total for full `5344×4016` `5.60 MB` JPEG).
  - Added coarse-to-fine NEON handheld Bayer-aligned `(dx, dy)` registration (`±16 px`, step `2`, 2% static-shot deadband) to the 4-frame 20 MP RAW12P night stacker: verified *Live* `nightStack=4f`, `stackMs=524 ms`, `accepted=99%`, `align=(0,0)(0,0)(0,0)`, **`rawNoiseStd 3.45 → 1.82` (`-47.2%`)**.
  - Hardened Iris Biometric HAL (`IrisCamera.{h,cpp}`, `FaceHal.cpp`): `kNumBufs 4 → 6`, integer Y10P 2×2 unpack + immediate `QBUF`, `drainFrames()` + `waitIrCooldown()`, pre-`STREAMON` exposure/gain, `<= 3`-frame IR bursts (`~100 ms < 220 ms` HW cutoff). Verified *Live*: **`9/10`** consecutive zero-sleep `selftest` passes (`okOff=1 okIr=1 okOn=1`, `irDelta=199.9–201.4`, `fault=0x00`).
- **Track 3 — Stage-2 Cellular / RIL (`#18`, `android/device/microsoft/cityman/radio/`, `docs/cellular-blueprint.md`):**
  - Extended `QmiQmuxClient` and `CitymanRadio` with `WDS (1)` & `WDA (26)` services, `UIM 0x0038` provisioning & `0x0020` private transparent EF reads (`iccIoForApp` `0xB0`, in-memory `EF_IMSI`/`EF_ICCID` on `port.iccId`, strictly never logged), `NAS 0x0043` `CellIdentity` (LTE/WCDMA/GSM) & `0x004F` signal info & `0x0022` auto-reg, and `WDA 0x0020` raw-IP + `WDS 0x0020`/`0x0021`/`0x002D` (`setupDataCall`/`deactivateDataCall` guarded on `rmnet_ipa0`/`rmnet0`).
  - Audited mainline Linux 6.12 cellular data-plane options in `docs/cellular-blueprint.md`: `drivers/net/ipa/` starts at GSI-based `IPA v3.1+` (no MSM8994 `IPA v2.5`), whereas `drivers/net/wwan/qcom_bam_dmux.c` (`qcom,bam-dmux`) is present upstream as the clean Stage-3 WWAN netdev path.
  - Verified *Live* on cold-booted LineageOS `#64` (`modem 0 → 1 → 0`): `QMUX connected: baseband='MPSS.BO.2.5.c4.3-00024-M8994FAAAANAZM-1  1' imeiPresent=yes opMode=1 sim=ABSENT apps=0` (confirmed zero IMEI/IMSI/ICCID in `logcat -b radio`), `setRadioPower(ON) -> DMS mode 0`, clean stop to `UNAVAILABLE` at `0.0%` CPU (`00:00:00`), `modem=0 ready=0`.
- **Track 4 — Standby Audit & Batched Flash (`android/patches/hardware/nxp/nfc/0002-pn8x-silence-idle-select-timeout.patch`, Android `#64` `Image` `501f717f…`, `vmlinuz.efi` `a725215b…`, `super` `f695ba35…`):**
  - Audited idle LineageOS logcat and fixed upstream NXP `pn8x` `phTmlNfc_i2c_read()` logging `E/NxpTml: PN54X - Error in I2C Read.....` + sleeping `150 ms` on every normal 2.0 s idle `select()` timeout: returns `-2` and silently re-posts `rxSemaphore`, dropping idle NFC logcat error spam from **`~1,670/hour → 0/hour`** (*Live* verified: `0` idle errors after `logcat -c`).
  - Built Android `#64` (`116` modules) + single batched `super.img` (`f695ba35…`), synced `XBOOTLDR`, delta-flashed `super.img` (`43` ranges, `132 MiB` in `4 s`, full 6 GiB eMMC SHA-256 readback matched `f695ba35…`, `~/super-live.img` updated), cold-booted LineageOS `#64`, verified all 4 tracks live, disabled haptics, cleaned `/sdcard/DCIM/Camera/` (`total 0`), and put screen to sleep.


### 16:45–18:05: Round 5 — Android Continuum Desktop Mode & DP Audio, PureView Pro Tap-to-Focus & 20 MP DNG, Cellular Stage-3 Voice/SMS, Qi Wireless Telemetry & `#44` ADSP Root-Cause Fix (Android `#65`, `super` `83261b99…`)

- **W10M Disassembly & Root-Cause Findings:**
  - **`#44` ADSP Random `PS_HOLD` Boot Reset (Root Cause Solved):** Inspected Linux `6.12.121` `mm/vmalloc.c` (`free_unmap_vmap_area`) vs W10M `qcpil8994.sys`: patch `0406` assumed `iounmap()` / `vunmap()` flushes CPU TLBs before `qcom_scm_pas_auth_and_reset(1)`, whereas Linux 6.12 defers TLB invalidation to the 128 MiB lazy vmap purge list — leaving live Normal-NC (`ioremap_wc`) TLB entries for `0x0ca00000..0x0e200000` on all 8 CPUs after TrustZone locks the ADSP XPU! Updated `0406` to include `<linux/vmalloc.h>` and call **`vm_unmap_aliases(); mb();`** synchronously after `iounmap()` before `auth_and_reset`. Verified *Live*: 2/2 clean cold ADSP boots on Android `#65` (`Lumia_950_XL` ALSA card up, zero resets).
  - **Qi Wireless Charging (`#20`, Read-Only Telemetry):** Full ACPI + 317-driver W10M audit proved W10M has no I2C Qi driver (`PMBT._BQI` returns `0`); wireless charging feeds PMI8994 SMBCHG `DC_CHGPTH` (SPMI SID 2 `0x1400`, `subtype=0x05`, `DCIN_IL_CFG = 700 mA`) supervised by `WC_DET` (`&pm8994_gpios 14`, active-low, `qcbattmngr8994.sys:0x417d14`). Extended `0203-power-supply-add-read-only-qcom-pmi8994-fg-driver.patch` (backwards-compatible 6- or 7-cell `reg` + optional `wc-det` GPIO) and `tools/linux/dts/cityman-battery.dtsi` to register a strictly read-only `wireless` `power_supply` (`POWER_SUPPLY_TYPE_WIRELESS`; takes effect once `EFIESP`'s DT is refreshed from `cityman.dtb` `6aa06a94…`).
  - **MSM8994 Data-Plane & Voice Audio Ground Truth (`#18`):** Proved 5 ways (`dsdt.dsl`, downstream `msm8994.dtsi`, `qcipa8994.sys`, `0` matches in 56.3 MB `qcdsp28994.mbn`, Linux 6.12) that `qcom_bam_dmux` does **not** exist on MSM8994; **IPA v2.0** (`0xFD4C0000` / BAM `0xFD4C4000`, GIC SPI 301/300, `qcom,ee=2`, `QMI_DPM 0x2F` + `QMI_IPA 0x31`) is the sole packet path. Decoded compiled QMI IDL binary tables directly from `qcdsp28994.mbn` for `QMI_VOICE (0x09)` and `QMI_WMS (0x05)` (catching `QMI_WMS_SEND_ACK = 0x0037`, 2-byte LE counts in WMS, and `0x002E`/`0x002F` TLV tag differences), plus `qcadsp8994.mbn` `Q6Voice` CVD (`apr_voice_svc`, `MVM`/`CVS`/`CVP`). Updated `docs/cellular-blueprint.md`.
- **Android Continuum Desktop Mode & USB-C DP Audio (`#20`):**
  - Updated `0901-drm-bridge-anx78xx-19m2-no-connector-typec.patch` with W10M `hdmidpi.sys` `sp_tx_config_audio()` (`0x404a98..0x404c52`: `TX_P1 0x5F/0x60/0x67..0x69`, `TX_P2 0xD0..0xD5`, 5-byte IEC60958 Channel Status copy `RX_P0 0xC7..0xCB`, DP audio unmute) plus no-INTP link training in `anx78xx_bridge_enable()`.
  - Enabled `CONFIG_SND_SOC_HDMI_CODEC=m`, added `#sound-dai-cells = <1>;` + `HDMI_RX` (`dai@8`) + `MultiMedia4` (`dai@3`) + `hdmi-dai-link` in `tools/linux/dtso/cityman-usbc-dp.dtso`, added `SectionDevice."HDMI"` (`HDMI Mixer MultiMedia4`, `hw:${CardId},3`) to `ucm2/HiFi.conf`, enabled Android 17 Desktop Mode (`config_isDesktopModeSupported`, `config_isDesktopModeDevOptionSupported`, `config_enterDesktopByDefaultOnFreeformDisplay`) + `android.software.freeform_window_management.xml`, and added `tools/android/root/dp-enable.sh`.
  - Audited `drm_hwcomposer-upstream`: confirmed multi-display external hotplug (`EnableExternalDisplays=1`) and all 4 custom patches are cleanly scoped to internal/primary displays. Verified *Live* on Android `#65`: `android.software.freeform_window_management` present and all 7 DP + HDMI audio modules (`snd-soc-hdmi-codec`, `analogix_dp`, `analogix-anx78xx`, `roles`, `typec`, `tcpm`, `tcpci_cityman_uc120`) loaded cleanly via `dp-enable.sh` with USB 3.0 ADB intact.
- **PureView Camera Pro (`#16`, `android/device/microsoft/cityman/camera/`):**
  - **Close-up Tap-to-Focus Fix:** Root-caused blurry close-up taps to (1) `kCoarseSweep` stopping at `1320` vs NVM `near_end=1457`, (2) `computeSharpnessNv12()` clipping real high-contrast edges at `dx > 140`, and (3) small/low-ratio tapped ROIs falling back to `kFocusInf (900)`. Latched `mSweepAfRegion` on `AF_TRIGGER_START`, enforced `>= 120×90` ROI around tap center, removed `dx <= 140` clipping on VFE NV12, extended sweep to `{870..1430}`, relaxed user-tap guard (`1.08×` / `40`), and reduced settle to 2 frames. Verified *Live* on Android `#65`: tap-to-focus locked sharply at close-up macro **`dac=1429 (user=1, center=1430, scores=4819/5523/4573, settled=5308)`**, carried `af=1429` into 20 MP 4-frame night stack (`rawNoiseStd 3.39 → 1.80`, `-47.1%`), and rendered 20 MP `5344×4016` (`5.61 MB` JPEG) in **`506 ms` demosaic + `476 ms` JPEG = `0.98 s`**!
  - **Calibrated 20 MP PureView `RAW16` DNG:** Extracted official Microsoft Lumia 950/950 XL `0AEACA05.dcc` `0xFE9C` DNG profiles (`Standard A=17`, `D65=21`, exact `CM1`/`CM2`, Bradford D50 `FM1`/`FM2`), advertised `ANDROID_REQUEST_AVAILABLE_CAPABILITIES_RAW` + `RAW16 5344×4016`, added 4-thread NEON `unpackRaw12ToRaw16()`, and live `NEUTRAL_COLOR_POINT` / `NOISE_PROFILE` / `DYNAMIC_BLACK_LEVEL` metadata. Verified *Live* in `dumpsys media.camera` (`[BACKWARD_COMPATIBLE RAW]`, `colorTransform1/2`, `forwardMatrix1/2`).
- **Cellular Stage-3 Voice & SMS (`#18`, `android/device/microsoft/cityman/radio/`):**
  - Upgraded `QmiQmuxClient` with a single-reader-thread `poll()` + wake-pipe indication demuxer (zero threads / `0%` CPU when `modem=0`), full `QMI_VOICE (0x09)` & `QMI_WMS (0x05)` IDL-verified helpers, and `CitymanRadioVoice` + `CitymanRadioMessaging` (AIDL V4, all 7 interfaces + `android.hardware.telephony.{calling,messaging}.xml`).
  - Verified *Live* on Android `#65`: all 7 V4 interfaces registered (`IRadio{Config,Data,Messaging,Modem,Network,Sim,Voice}`), `modem=1` connected cleanly (`QMUX connected: baseband='MPSS.BO.2.5.c4.3-00024-M8994FAAAANAZM-1  1' imeiPresent=yes opMode=1 sim=ABSENT apps=0 voice=ok wms=ok`) with `0` IMEI/number/SMS leaks in `logcat -b radio`, then returned cleanly to `modem=0` (`00:00:00` CPU).
- **Batched Build, Flash & GitHub Tracker (`#21`):**
  - Built Android kernel `#65` (`Image` `f84f6cad…`, `vmlinuz.efi` `5d428f97…`, `cityman.dtb` `6aa06a94…`, `116` modules) + batched `super.img` (`83261b99…`, delta `43` ranges / `132 MiB` in `4 s`, full 6 GiB SHA-256 readback matched `83261b99…`, `~/super-live.img` updated).
  - Updated GitHub master tracker `#21` and closed 8 completed, live-verified issues (`#5`, `#9`, `#11`, `#12`, `#13`, `#14`, `#15`, `#19`).

### 18:10–19:46: Round 6 — Live `q6voice` CVD on ADSP, Live MSM8994 IPA v2.0 + `QMI_IPA`/`QMI_DPM` on MPSS, Live Qi Wireless DTB Sync & IMX230 Native 16:9 WOI Crop / `720p60` (Day-1 `#221`, `EFIESP` `7c472759…`, Android `#68`, `super` `4ad72672…`)

- **`q6voice` Core Voice Driver (`#18`, `#14`, `tools/linux/patches/0410-asoc-qcom-qdsp6-add-msm8994-q6voice-cvd.patch`, `tools/linux/dts/cityman-audio.dtsi`, `android/device/microsoft/cityman/ucm2/VoiceCall.conf`):**
  - Disassembled W10M `qcadcm8994.sys` and `qcadsp8994.mbn`: proved APPS ↔ LPASS voice CVD runs on the **existing `apr_audio_svc` SMD channel** (`apr_voice_svc` is MODEM ↔ ADSP only) with `MVM (0x09)`, `CVS (0x0A)`, and `CVP (0x0B)`, exact passive control session string `"default modem voice\0"`, `DESTROY_SESSION = 0x0001003C`, `MVM CREATE_PASSIVE = 0x000110FF` / `DUAL_CONTROL = 0x00011327` / `ATTACH_VOCPROC = 0x0001123E` / `START_VOICE = 0x00011190`, `CVS CREATE_PASSIVE = 0x00011140` / `MUTE_V2 = 0x0001138B`, and `CVP CREATE_FULL_V2 = 0x000112BF` (`net=0x00010037`, `prof=0x00010F7C`) / `SET_DEVICE_V2 = 0x000112C6` / `ENABLE = 0x000100C6`.
  - Implemented `q6voice.c` (`MVM`/`CVS`/`CVP` APR drivers, `CS-Voice` FE DAI `id=8` with `SND_SOC_NOPM` DAPM mixers, UCM2 `VoiceCall.conf`, loaded by `cityman-audio.sh`).
  - **Verified *Live* on both Day-1 `#220` and cold-booted LineageOS `#67`/`#68`:** `q6mvm`, `q6cvs`, `q6cvp` bound cleanly on `apr_audio_svc` with zero DAPM warnings; `00-03: CS-Voice (*)` appeared on card `0` (`Lumia 950 XL`); sysfs `selftest` passed full passive voice session create/attach/start/mute/volume/stop/destroy against live Hexagon ADSP (**`PASS mvm=0x0020 cvs=0x0047 cvp=0x0040 rx=0x4000 tx=0x4001`**, `APR_BASIC_RSP_RESULT status=0`).
- **MSM8994 IPA v2.0 + BAM v1.4.0 EE 2 + Live MPSS QMI Handshake (`#18`, `tools/linux/patches/0507-net-wwan-add-msm8994-ipa-v2-driver.patch`, `tools/linux/dtso/cityman-ipa.dtso`, `tools/phone/ipa-qmi-test.c`):**
  - Disassembled W10M `qcipa8994.sys` and `qcdsp28994.mbn`: proved `IPA_REG_BASE_OFST_v2_0 = +0x20000` (IPA Core at **`0xFD4E0000`**, `IPA_VERSION = 0xFD4E0034`, `IPA_SHARED_MEM_SIZE = 0xFD4E0050`), IPA BAM is `qcom,bam-v1.4.0` at `0xFD4C4000` (`qcom,ee = <2>`, `qcom,controlled-remotely`; EE 0 is TZ-protected), pipes `3/2/4/5` (CMD/STATUS/WWAN TX/RX), Cortex-M3 uC FW is embedded in `qcdsp28994.mbn` and loaded by MPSS (zero AP FW load / zero TZ SCM calls), and decoded exact `QMI_IPA (0x31) 0x0021` SRAM layout and `QMI_DPM (0x2F) 0x0020` embedded port mapping.
  - **Verified *Live* in RAM-only Day-1 `#220`:**
    - `cityman-ipa.dtbo` bound `fd4c4000.dma-controller` cleanly to `bam-dma-engine` with zero faults.
    - Read-only probe (`insmod qcom_ipa_v2.ko ro_probe=1`): **`version=0x0a030300 sram_size=0x2000 sram_baddr=0x0100`**, all 4 BAM EE 2 channels bound (`cmd=dma2chan3 status=dma2chan2 tx=dma2chan4 rx=dma2chan5`, `dma=1111`).
    - Full mode (`ro_probe=0`): initialized IPA Core and registered **`rmnet_ipa0`** (`QMAP raw-IP over IPA v2.0 BAM EE 2`) with zero faults.
    - Booted Hexagon MSS in RAM-only low-power mode (`1.09 s`, `4356 mV` steady) and ran `tools/phone/ipa-qmi-test` over `AF_QIPCRTR`: **`QMI_IPA (0x31) INIT_MODEM_DRIVER (0x0021): rc=0 res=0 err=0x0000`** and **`QMI_DPM (0x2F) OPEN_PORT (0x0020, ep=4 if=0 rx=4 tx=5): rc=0 res=0 err=0x0000`**!
- **Qi Wireless Live DTB Sync & `WC_DET` Polarity Fix (`#20`, `tools/linux/dts/cityman-battery.dtsi`, `EFIESP` `7c472759…`):**
  - Synced `EFIESP` via guarded `tools/linux/repack-efiesp.sh` + `tools/write_efiesp.py` (156 stock W10M/systemd-boot entries byte-identical, `SbcpFlightPolicy.p7b` intact, readback SHA-256 verified) so `cityman.dtb` propagates `dc-chgpth` (`0x1400`) + `q6voice` APR nodes into both Day-1 shell and `cityman-kexec` Android boots.
  - Live silicon test on `#220` caught PM8994 `gpio14` (`WC_DET`) is `pull-down 10uA` reading `low` when off a Qi pad (`GPIO_ACTIVE_HIGH`, not `GPIO_ACTIVE_LOW`); fixed in `cityman-battery.dtsi`, repacked `EFIESP` `7c472759…` (`cityman.dtb` `fe36e671…`, Day-1 `#221`), and verified *Live* in cold-booted Android `#67`/`#68`: **`wireless/type=Wireless`, `wireless/online=0`, `wireless/current_max=650000`, `wireless/health=Good` (`dc_base=0x1400, wc_det=yes`)**.
- **IMX230 Native 16:9 Sensor WOI Crop, `720p60` High-Speed Profile & Upstream `ccs` Crop Bug Fix (`#16`, `tools/linux/patches/0805-media-ccs-update-sink-pad-format-in-ccs_set_format.patch`, `android/device/microsoft/cityman/camera/`):**
  - Added native 16:9 sensor WOI readout (`5344×3008 → 2672×1504`, `vblank=520`, `FLL=2024` keeping `30.2 ms` dark-office exposure while cutting CSI-2/VFE rows 25%), `4×4` binned `1284×724` `60 fps` high-speed support (with graceful fallback to `2×2` `2672×1504`), `[30, 60]` / `[60, 60]` AE FPS ranges, and `<EncoderProfile quality="highspeed720p" frameRate="60" />` in `media_profiles_V1_0.xml`.
  - Live Aperture video test on `#67` caught a sibling upstream Linux 6.12 `ccs` bug in `ccs_set_crop()` (updating `sensor->pa_src` on `pixel_array` crop without updating `v4l2_subdev_state_get_format(sd_state, sel->pad)`, causing `-EPIPE` link validation failure against `binner:0`); added the 10-line fix + `ccs_pll_blanking_update()` to `0805`.
  - Flashed Android `#68` (`Image` `d68cd6f4…`, `vmlinuz.efi` `47d7e1d0…`, `cityman.dtb` `fe36e671…`) + `super.img` (`4ad72672…`, delta `68 MiB` in `3 s`, full 6 GiB SHA-256 readback matched, `~/super-live.img` updated) and verified *Live* in Aperture: **`IMX230 VFE 4.6 HW PIX streaming started (... -> 1920x1080 crop +0 -> 1920x1080 NV12, line=15060 ns, maxExp=2004)`**, **`30.67 fps`** (`copy/isp=10.66 ms`), `8.83 MB` 1080p30 MP4 recorded cleanly and deleted (`DCIM total 0`), `[30 60]`/`[60 60]` advertised in `dumpsys media.camera`, 4/4 consecutive clean ADSP cold boots (`#44` closed), haptics OFF, `modem=0`, screen asleep.

### 19:50–23:18: Round 7 — Plug-and-Play Cellular SIM Readiness (`IPA v2.0` QMAP v1 + Mainline Audio HAL `IN_CALL`), PureView Pro v4 (`720p60` + 20 MP NEON HDR+ + W10M PDAF Blueprint), USB-C DP 7-Gap Hardening & Zero-Fork Standby Daemons (Day-1 `#225`/`#228`, `EFIESP` `4ae0b293…`, Android `#72`, `super` `42c96b13…`)

- **Track 1 — Plug-and-Play Cellular SIM Readiness (`#18`, `#14`):**
  - **MSM8994 IPA v2.0 QMAP v1 BAM EE 2 Ring Data-Plane (`0507`, promoted `tools/linux/dts/cityman-ipa.dtsi`, `android/device/microsoft/cityman/radio/cityman-ipa-init.c`):**
    - Upgraded `qcom_ipa_v2.ko` (`0507`) from register-only bring-up to full BAM EE 2 QMAP v1 packet rings (64-slot TX DMA ring prepending 4-byte QMAP v1 `mux_id=1` header + 4-byte zero pad; 64-slot 16 KiB RX DMA ring + NAPI demux stripping QMAP v1 headers and dispatching `ETH_P_IP`/`ETH_P_IPV6`).
    - Promoted `cityman-ipa.dtsi` into base DT with `bam_clk` omitted on `ipa_bam` (`qcom,ee=<2>`, `qcom,controlled-remotely`) so idle `gcc_ipa_clk` stays **`prep=0 en=0`** when `modem=0`.
    - Verified *Live* in Day-1 `#225`: `BEFORE_IPA_CLK: prep=0 en=0`; passed **3× consecutive `insmod → ip link set rmnet_ipa0 up → down → rmmod` cycles** returning `ipa_clk prep=0 en=0` every time (`version=0x0a030300`, `cmd=dma2chan3 status=dma2chan2 tx=dma2chan4 rx=dma2chan5`).
    - Added `/vendor/bin/cityman-ipa-init` (`AF_QIPCRTR` `QMI_IPA 0x0021` + `QMI_DPM 0x0020`), auto-wired `modprobe qcom_ipa_v2` + `cityman-ipa-init` into `cityman-modem.sh` (`start`/`stop`), and upgraded `CitymanRadio`/`QmiQmuxClient` with QMAP v1 `WDA 0x0020`, `WDS 0x00A2` mux bind, and `CAP_NET_ADMIN` IPv4/netmask/MTU/`IFF_UP` setup on `rmnet_ipa0`.
  - **Mainline Audio HAL `AudioMode::IN_CALL` + `ITelephony` (`android/patches/hardware/mainline/common/0001-audio-mainline-q6voice-in-call.patch`, `0410`, `ucm2/{VoiceCall,HiFi}.conf`):**
    - Added `UcmManager::HasVerb`/`SetVerb`, `alsa::SetControlInt`, `VoiceCallController`, `TelephonyMainline`, `IN_TELEPHONY_RX`/`OUT_TELEPHONY_TX` ports, and `ModuleMainline` `updateAudioMode`/`setAudioPatch`/`setMicMute` switching `HiFi ↔ VoiceCall` (`hw:0,3` `CS-Voice`), holding hostless playback+capture PCMs (`0410` `open_substreams` refcount), and driving `Voice RX Volume`/`Voice TX Mute`; moved `HDMI` in `HiFi.conf` to `hw:0,4` (no collision with `CS-Voice`).
- **Track 2 — PureView Pro v4 (`#16`, `0807`, `android/device/microsoft/cityman/camera/`):**
  - Fixed `0807` to set IMX230 `BINNING_WEIGHTING (0x0902) = 2` (Bayer-Corrected) for `4×4` binning (`0xFF0D`), fixed `Imx230Camera::querySensorLineNs()` to use active `mPaW + hBlank`, and added guaranteed `60.0 fps` fallback to W10M `0xFF0E` (`3584×2016 → 2×2 1792×1008`, `VBLANK=99`, `FLL=1107`, exact `60.0 fps` in RAW12 @ 600 MHz).
  - Implemented 20 MP ARM64 NEON 3-bracket `-1.5 / 0 / +1.5 EV` aligned Bayer HDR+ exposure fusion (linear Bayer domain before 16-wide NEON Hamilton-Adams demosaic), advertised via `ANDROID_CONTROL_SCENE_MODE_HDR` (`[0 18]`).
  - Documented exact W10M IMX230 On-Sensor Area-Mode PDAF architecture from `0AEACA05.dcc` + `qccamcore8994.sys` (`0x3121=1, 0x3123=1`, ROI `0x31B0/0x3150..0x3197`, per-mode `0x3A21..0x3A39`, bottom MIPI `VC=0, DT=0x36` 772-byte ancillary line, NIPS3A `conf >= 230`, `target_dac = cur_dac - defocus`).
- **Track 3 — USB-C DisplayPort Alt-Mode 7-Gap Hardening & 3 Live Silicon Fixes (`#20`, `0405`, `0900`–`0902`, `cityman-usbc-dp.{dtsi,dtso}`, `cityman-dp.sh`):**
  - Fixed `0902` (`tcpci_cityman_uc120`: `Reg 0x03=0xFF`, `Reg 0x04 |= 0x07`, W1C `Reg 0x02=0xFF`, `IRQF_ONESHOT` before `tcpm_register_port()`, reject `SOP'`/`SOP''`, `get_vbus()` checks `(r5 & VBUS) || (cc_rp != 0)`, `tcpm_vbus_change()` on CC events) and `0901` (`anx78xx_config_dp_audio()` 48 kHz 2-ch LPCM default fallback).
  - Caught & fixed 3 real upstream/integration bugs on live silicon (`#70`–`#72`):
    1. **`0405` (`q6asm-dai`) `-ENOMEM` (`-12`) on `MultiMedia4`:** `q6asm_dai_pcm_new()` allocated `512 KiB` for capture too (despite `buffer_bytes_max = 32 KiB`), exhausting `3 MiB` `cnss_mem` on 4 PCMs; split to `512 KiB` playback + `32 KiB` capture (`2.125 MiB` total — `hw:0,0..hw:0,4` all probed cleanly on `#70`).
    2. **`0900` (`drm/msm/hdmi/hdmi_audio.c`) unclocked MMIO AXI deadlock:** `msm_hdmi_audio_shutdown()` wrote `0xFD9A8000` with `hdmi->power_on == false`, hanging the AXI bus at `t=28.6 s` until PMIC watchdog bite (`POFF1 0x04`); guarded with `if (!hdmi->power_on) return 0;` (verified clean past `247 s` on `#71`).
    3. **Mainline `mdp5` dual-CRTC `enable_count <= 0` warning storm:** `mdss_hdmi` (`DP-1`, disconnected) in base DTB caused `drm_hwcomposer` disabling CRTC 1 to drop `mdp5_kms->enable_count` to `0` while `DSI-1` vblank IRQs ran (60,000-line warning storm starving CPU 0 & USB). Kept base `cityman-usbc-dp.dtsi` lean (`UC120` + `ANX7816` cleanly inert, verified live in Day-1 `#225`: `ANX7816 ver=171`, `UC120 port0.0 svid=ff01 vdo=0x00000846`) while `mdss_hdmi`/`mdss_hdmi_phy`/`MultiMedia4` remain in `tools/linux/dtso/cityman-usbc-dp.dtso`; added opt-in `/vendor/bin/cityman-dp.sh` (`persist.debug.cityman.dp=1`, default `0`) and `typec_displayport.ko` in `dp-enable.sh`.
- **Track 4 — Zero-Fork Standby Daemons (`cityman-usb-heal.sh`, `cityman-chg-watch.sh`):**
  - Replaced all hot-path `cat`/`getprop` forks (`~20,000` forks / `124 s` CPU over 2.25 h on `#68`) with pure-`mksh` `read -r` builtins, steady-state property caching, and `10 s` steady battery polling while preserving 100% of recovery/JEITA safety logic; verified all 3 `tools/android/usb-heal-test.sh` modes (`link`, `dcp-host`, `resume-ok`: 3/3 PASS) and live fallback recovery on `#71`.
- **Final Cold-Boot Live Verification on LineageOS `#72` (`EFIESP` `4ae0b293…` Day-1 `#228`, `XBOOTLDR` `Image` `9b73cda4…` / `cityman.dtb` `925125f1…` / `vmlinuz.efi` `7ed9c661…`, `super` `42c96b13…` delta `67 MiB` in `3 s`, 6 GiB SHA-256 readback matched, `~/super-live.img` updated):**
  - Cold-booted cleanly at `39.7 °C` (`94%`): `uname -a` `#72`, **`0` `mdp5_kms.h` warnings**, **6/6 clean ADSP cold boots**, `wireless/online=0`, `1200 mA (target), jeita t3`, ALSA `00-00..00-02` + `00-03: CS-Voice (*)`, `VoiceCall: available=yes active=no pcm=hw:0,3 rx=Earpiece tx=Mic vol=0 mute=0`, `AudioPolicy` enumerating `Telephony Rx` + `Telephony Tx`, and all 7 `IRadio` V4 services registered.
  - `persist.debug.cityman.modem=1 → 0`: MSS booted in `3.97 s` (`vbat=4356 mV`), `qcom_ipa_v2` registered `rmnet_ipa0` (`ARPHRD_RAWIP`), `cityman-ipa-init` logged **`IPA v2.0 ready: ipa_init rc=0 res=0 err=0x0000 dest_ep=8 comm_ep=8 dpm_open rc=0 res=0 err=0x0000`**, zero raw IMEI/IMSI/ICCID in `logcat -b radio`, and `modem=0` cleanly removed `rmnet_ipa0` and unloaded `qcom_ipa_v2`.
  - PureView Aperture live test: `availableSceneModes [0 18]` (`HDR`), `aeAvailableTargetFpsRanges` `[30 60] [60 60]`, zero-copy `1280×960` DMABUF preview (`copy/isp=0.00 ms`), CDAF lock `dac=907`, native 20 MP 4-frame night stack (`stackMs=523`, `accepted=99%`, `rawNoiseStd 3.39 → 1.78`, `-47.6%`), **`demosaic+enhance=501 ms + jpeg=438 ms = 0.94 s`** (`5.59 MB` JPEG), cleaned `/sdcard/DCIM/Camera` (`total 0`).
  - Final resting state (`220 s` uptime): `94%`, `42.5 °C`, `4.343 V`, `+116 mA` (`1200 mA target, jeita t3`), `modem=0`, `dp=0`, `haptic=0`, screen asleep, and **`00:00:00` CPU** across `cityman-usb-heal.sh`, `cityman-chg-watch.sh`, `radio-service`, and `audio.service`.

## 26 Dec 2026

### 08:01–09:18: Round 8 — Mainline `mdp5` Dual-CRTC Fix & Promoted Base HDMI/DP DT, Live Sony IMX230 Hardware PDAF (`DT=0x36`), Live `59.98 fps` `720p60` + 20 MP HDR+ + `AudioMode::IN_CALL` (`q6voice`), and Native Zero-Fork C Standby Daemons (Day-1 `#233`, `EFIESP` `6177f0b9…`, Android `#74`, `super` `6174850b…`)

- **Overnight Soak Check (`#72`, `super` `42c96b13…`):** `6 h 45 min` (`24,291 s`) continuous uptime, `96%`, `34.7 °C`, `Good`, zero USB dropouts, `audio`/`radio` `00:00:00` CPU; caught that `mksh` `/system/bin/sleep` forks still cost `144 s` CPU across 6.75 h (`cityman-usb-heal.sh` + `cityman-chg-watch.sh`).
- **Track 1 — Mainline `mdp5` Dual-CRTC Fix & Promoted Base HDMI/DP DT (`#20`, `0903`, `cityman-usbc-dp.dtsi`, `modules.load`, `ucm2/HiFi.conf`):**
  - Root-caused the `#71` `mdp5_kms.h` `WARN_ON(enable_count <= 0)` storm: `msm_hdmi_modeset_init()` unconditionally called `msm_hdmi_hpd_enable()` even when `anx7816` owns `DRM_BRIDGE_OP_HPD`, pinning `MDSS_GDSC` + `MDSS_MDP_CLK` ON while `mdp5_disable()` left MDP5 IRQs unmasked after `enable_count → 0`.
  - Added `tools/linux/patches/0903-drm-msm-mdp5-hdmi-quiesce-irqs-and-hpd-on-idle.patch` (quiesce/mask/clear IRQs in `mdp5_disable()`, flush `priv->wq` + unregister vblank in `mdp5_crtc_atomic_disable()`, skip inactive CRTCs in `atomic_flush()`, order `request_pending()` before `pm_runtime_put_sync()` in `cursor_set()`, skip `msm_hdmi_hpd_enable()` when `next_bridge->ops & DRM_BRIDGE_OP_HPD`, move `hpd_clks` to `power_on()/power_off()`, defer `mode_set()` register writes to `pre_enable()`).
  - Promoted `mdss_hdmi`, `mdss_hdmi_phy`, `anx7816` `ports`, `mdp5_intf3_out`, `HDMI_RX`, `MultiMedia4` (`hw:0,3`), and `hdmi-dai-link` directly into base `tools/linux/dts/cityman-usbc-dp.dtsi`, added `analogix_dp` + `analogix-anx78xx` before `msm` in `modules.load`, and updated `ucm2/HiFi.conf` `HDMI` to `hw:${CardId},3` (keeping `tcpm`/`tcpci_cityman_uc120`/`typec_displayport` opt-in via `persist.debug.cityman.dp=1` in `cityman-dp.sh`).
  - Verified *Live* on Day-1 `#233` (`EFIESP` `6177f0b9…`, blank/unblank stress: `BLANKED: mdss=suspended mdp=suspended hdmi=suspended`, `UNBLANKED: mdss=active mdp=active hdmi=suspended`, **`MDP5_WARNS=0`**) and cold-booted LineageOS `#74` (`MDP5_WARNS=0`, `card0-DP-1=disconnected`, `card0-DSI-1=connected`, `fd9a8000.hdmi-tx` + `fd9a8600.phy` `runtime_status=suspended`).
- **Track 2 — Live Sony IMX230 On-Sensor Hardware PDAF (`#16`, `0807`, `0811`, `Imx230Camera.{h,cpp}`):**
  - Enabled IMX230 Area-Mode PDAF (`0x3121=1, 0x3123=1`, `0AEACA05.dcc` global MSR init + `0xD000..0xD013`, dynamic per-mode `0x3A21..0x3A39`, `8×6` full-frame output-coordinate grid `0x3150..0x3156` inside `0x31B0=0`) in `0807`.
  - Created `tools/linux/patches/0811-media-qcom-camss-add-vfe46-pdaf-sidechannel.patch`: concurrent `CSID0 CID 1 DT=0x36` (`UNCOMPRESSED_8_BIT`, raw dump) → `ISPIF0 RDI1` (50 ms drain + `CMD_DISABLE_IMMEDIATELY` fallback) → `VFE0 WM6` (dedicated UB `1920..2047`, 2×4 KiB coherent SMMU ping-pong buffers re-armed on every ISR, lock-safe `hw_access=false` in `vfe46_pm_domain_off()`), exposing a 1,304-byte binary snapshot via `/sys/module/qcom_camss/parameters/vfe46_pdaf`.
  - Live-calibrated on Day-1 `#233` across `BU242xx` DAC `750..1300`: decoded exact Sony RAW12-packed `DT=0x36` 6-byte window layout (`[conf, phase_hi, 0x55, (phase_lo<<6)|0x15, 0x55, 0x55]`, `phase_q2 = ((int8_t)b1 << 2) | (b2 >> 6)`), verified linear zero-crossing right at the optical sharpness peak (`DAC 932`, `conf=255`, `K_dcc = 1.06 DAC/Q2-LSB`), and wired 1-frame PDAF jump + 3-point `±18 DAC` CDAF micro-polish (with automatic low-confidence CDAF fallback) into `Imx230Camera.cpp`.
- **Track 3 — Live Verification & Fixes for `720p60`, 20 MP `SCENE_MODE_HDR`, and `AudioMode::IN_CALL` (`#16`, `#18`, `#14`):**
  - Caught & fixed 3 real bugs during pre-build live tests on `#72`:
    1. `0805`: fixed one-way `pixel_array` crop ratchet in `ccs_set_crop()` (using `CCS_LIM(sensor, X/Y_ADDR_MAX) + 1` on `pixel_array` so `16:9 → 4:3` switches back seamlessly without `-EPIPE`).
    2. `Torch.cpp` + `CameraSession.cpp` + `Imx230Camera.{h,cpp}`: added `ANDROID_REQUEST_AVAILABLE_SESSION_KEYS = { ANDROID_CONTROL_AE_TARGET_FPS_RANGE }` and dynamic `[60, 60]` request switching.
    3. `0410` + `android/patches/hardware/mainline/common/0001`: added `q6voice_pcm_hardware` + `.open = q6voice_pcm_open` (`snd_soc_set_runtime_hwparams()`) to `q6voice_component` (fixing `snd_pcm_open(CS-Voice)` `-EINVAL`) and `snd_pcm_start(pcm)` to `VoiceCallController`.
- **Track 4 — Native Zero-Fork C Standby Daemons (`cityman-usb-heal.c`, `cityman-chg-watch.c`):**
  - Replaced `mksh` polling scripts with zero-fork native C daemons (`nanosleep()`, raw `open()/read()/write()`, `__system_property_get/set()`, `syscall(__NR_finit_module)` for `chg_icl.ko`), compiled cleanly with `-Wall -Wextra -Werror`, passed 5/5 host regression tests (`link`, `resume-ok`, `dcp-host`, `unplug`, `unbound-ok`).
- **Final Cold-Boot Live Verification on LineageOS `#74` (`XBOOTLDR` `Image` `a25772ab…` / `cityman.dtb` `2c685a95…` / `vmlinuz.efi` `11db80d5…`, `super` `6174850b…` delta `134 MiB` in `4 s`, full 6 GiB SHA-256 readback matched, `~/super-live.img` updated):**
  - Cold-booted cleanly at `40.2 °C` (`92%`): `uname -a` `#74`, **`MDP5_WARNS=0`**, `card0-DP-1=disconnected`, `card0-DSI-1=connected`, `fd9a8000.hdmi-tx` + `fd9a8600.phy` `runtime_status=suspended`, ALSA `00-00..00-03` (`MultiMedia4`) + `00-04` (`CS-Voice`), 7/7 clean ADSP cold boots.
  - **Live `AudioMode::IN_CALL` (`q6voice`):** `VoiceCall: available=yes active=yes pcm=hw:0,4 rx=Earpiece tx=Mic vol=0.428571 mute=1` — opened, prepared, and started hostless 16 kHz 1-ch playback+capture on `hw:0,4`, reached ADSP `q6mvm`/`q6cvs`/`q6cvp`, and tore down cleanly back to `HiFi` (`active=no`).
  - **Live `720p60` + `16:9 → 4:3` + Hardware PDAF + 20 MP HDR+:**
    - `720p60`: **`59.984 fps`** (`1284×724 → 1280×720` `4×4` binned zero-copy DMABUF, `uvOff=942080`, `copy/isp=0.00 ms`, `179` frames).
    - Seamless `16:9 → 4:3` switch (`2672×2008 → 1280×960` + `5344×4016`), zero `-EPIPE`.
    - Hardware PDAF: **`BU242xx PDAF jump: cur=900 -> target=936 (phaseQ2=-34, conf=255)`** → **`BU242xx PDAF+CDAF locked: dac=930 (scores=8810/9079/7945, settled=9241)`** in **`383 ms`**.
    - 20 MP `SCENE_MODE_HDR`: **`hdr3f (hdrMs=803, ratios=2.86/2.08, align=(0,0)(0,0), af=930, cct=5056K)`**, `demosaic+enhance=467 ms`, `jpeg=337 ms`, `done=1`.
  - **Modem & Resting State:** `modem=1 → 0` (`running → offline`), native C `cityman-usb-heal` + `cityman-chg-watch` + `cityman-wdfeed` all at **`00:00:00` CPU** (`1200 mA (target), jeita t3`, `cityman-usb-host` wakelock held), `DCIM total 0`, haptics OFF, `dp=0`, `modem=0`, screen asleep.
