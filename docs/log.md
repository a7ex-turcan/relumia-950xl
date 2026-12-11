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
