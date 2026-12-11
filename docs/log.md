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
