# What This Phone Has Said About Itself

Populate this file during Day-1 read-only inspection ([docs/day1-bringup.md](day1-bringup.md), Step 1) and full eMMC backup verification (Step 4).

**Never put in this file:** IMEI, serial number, Wi-Fi/Bluetooth MAC addresses, USB instance ID, or root key hash. Note `"read, kept out"` where observed.

---

## Identity (Read-Only, Non-Identifying)

| Field | Value | Source |
|---|---|---|
| Model | Microsoft **Lumia 950 XL Dual SIM** (`RM-1116_15169`) | `tools/mtp_info.py`, USB PnP, WPinternals `-ShowPhoneInfo` |
| Variant (`RM-xxxx`) | **`RM-1116`** (Dual SIM, `VAR EURO A6 CV BLACK`) | USB PnP (`VID_045E&PID_0A00`), WPinternals `-ShowPhoneInfo` |
| Product code | **`059X523`** (Operator `000-MD`, HW version `4031`) | WPinternals `-ShowPhoneInfo` (Normal mode NCSd) |
| Platform ID | **`Microsoft.MSM8994.P6211.2.1`** | WPinternals `-ShowPhoneInfo` (FlashApp) |
| Windows 10 Mobile build | **`10.0.15254.0`** (1709) | `tools/mtp_info.py` |
| Lumia firmware revision | **`01078.00053.16236.35018`** (FlashApp `FVER`: `01078.00053.16236.35000`) | WPinternals `-ShowPhoneInfo` |
| Flash app / protocol version | Flash app **`2.75`**, protocol **`2.41`** (Spec-B) | WPinternals `-ShowPhoneInfo` |
| SecureBoot state | **Unlocked (10 Dec 2026)** — Platform Secure Boot: Enabled, **UEFI Secure Boot: Disabled**; Flash app security: Enabled (`RDC: Not found`); JTAG: Disabled; root key hash: read, kept out | WPinternals 3.0 `-ShowPhoneInfo` (post-unlock, 10 Dec 2026) |
| Battery (initial read) | `91%` (MTP power source `0` over PC USB) | `tools/mtp_info.py` (10 Dec 2026) |
| eMMC chip & raw size | **`31,268,536,320` bytes** (`61,071,360` sectors of 512 B / 29.12 GiB); part TBD under Linux | WPinternals `-ShowPhoneInfo` (FlashApp) |
| microSD card (detected) | **`32,227,983,360` bytes** (`62,945,280` sectors of 512 B / 30.01 GiB) | WPinternals `-ShowPhoneInfo` (FlashApp) |
| Stock FFU (in `firmware/`, ignored) | `RM1116_1078.0053.10586.13169.15169.034DAE_retail_prod_signed.ffu` (`3,130,261,504` B, SHA-256 `8429a6db51bd…`) | Step 2 (LumiaDB) |
| Full eMMC backup (in `backups/`, ignored) | TBD (size + SHA-256 prefix) | Step 4 |

---

## GPT Partition Layout (Read from `-BackupGPT` / Full Backup)

Read read-only via `VID_045E`-pinned WPinternals 3.0 `-BackupGPT` on 10 Dec 2026 (38 stock partitions; raw XML saved in gitignored `dumps/wpinternals/gpt.xml`; no partition GUIDs or device identifiers included). Verify against the full raw eMMC backup in Step 4.

| # | Name | Start LBA | End LBA | Size | Role / Notes |
|---:|---|---:|---:|---:|---|
| 1 | `DPP` | 4,096 | 20,479 | 8.00 MiB | Device Provisioning Partition (device-unique) |
| 2 | `MODEM_FSG` | 20,480 | 23,551 | 1.50 MiB | Golden modem EFS (device-unique) |
| 3 | `MODEM_FS1` | 24,576 | 27,647 | 1.50 MiB | Modem EFS 1 (device-unique) |
| 4 | `MODEM_FS2` | 28,672 | 31,743 | 1.50 MiB | Modem EFS 2 (device-unique) |
| 5 | `MODEM_FSC` | 32,768 | 32,799 | 16.0 KiB | Modem cookie (device-unique) |
| 6 | `DDR` | 36,864 | 38,911 | 1.00 MiB | DDR calibration (device-unique) |
| 7 | `SEC` | 40,960 | 41,215 | 128.0 KiB | Qualcomm SEC data |
| 8 | `APDP` | 45,056 | 45,567 | 256.0 KiB | Debug policy |
| 9 | `MSADP` | 49,152 | 49,663 | 256.0 KiB | Microsoft debug policy |
| 10 | `DPO` | 53,248 | 53,279 | 16.0 KiB | Debug policy override |
| 11 | `LogFS` | 57,344 | 90,111 | 16.00 MiB | UEFI/firmware log partition |
| 12 | `SSD` | 90,112 | 90,143 | 16.0 KiB | Secure Software Download (device-unique) |
| 13 | `UEFI_BS_NV` | 94,208 | 94,719 | 256.0 KiB | UEFI Boot Services NV (Spec-B unlock target) |
| 14 | `UEFI_RT_NV` | 98,304 | 98,815 | 256.0 KiB | UEFI Runtime NV |
| 15 | `LIMITS` | 102,400 | 102,431 | 16.0 KiB | Thermal/power limits |
| 16 | `SBL1` | 106,496 | 108,543 | 1.00 MiB | Secondary Boot Loader 1 |
| 17 | `PMIC` | 110,592 | 111,615 | 512.0 KiB | PMIC init image |
| 18 | `DBI` | 114,688 | 114,783 | 48.0 KiB | Debug image |
| 19 | `UEFI` | 118,784 | 122,879 | 2.00 MiB | UEFI firmware (`BootMgrApp`, `FlashApp`) |
| 20 | `RPM` | 122,880 | 123,879 | 500.0 KiB | Resource Power Manager |
| 21 | `TZ` | 126,976 | 129,023 | 1.00 MiB | TrustZone |
| 22 | `HYP` | 131,072 | 132,071 | 500.0 KiB | Hypervisor |
| 23 | `WINSECAPP` | 135,168 | 136,191 | 512.0 KiB | Windows Security App |
| 24 | `TZAPPS` | 139,264 | 172,031 | 16.00 MiB | TrustZone apps |
| 25 | `BACKUP_SBL1` | 172,032 | 174,079 | 1.00 MiB | Backup `SBL1` |
| 26 | `BACKUP_PMIC` | 176,128 | 177,151 | 512.0 KiB | Backup `PMIC` |
| 27 | `BACKUP_DBI` | 180,224 | 180,319 | 48.0 KiB | Backup `DBI` |
| 28 | `BACKUP_UEFI` | 184,320 | 188,415 | 2.00 MiB | Backup `UEFI` |
| 29 | `BACKUP_RPM` | 188,416 | 189,415 | 500.0 KiB | Backup `RPM` |
| 30 | `BACKUP_TZ` | 192,512 | 194,559 | 1.00 MiB | Backup `TZ` |
| 31 | `BACKUP_HYP` | 196,608 | 197,607 | 500.0 KiB | Backup `HYP` |
| 32 | `BACKUP_WINSECAPP` | 200,704 | 201,727 | 512.0 KiB | Backup `WINSECAPP` |
| 33 | `BACKUP_TZAPPS` | 204,800 | 237,567 | 16.00 MiB | Backup `TZAPPS` |
| 34 | `PLAT` | 237,568 | 253,951 | 8.00 MiB | Platform data / ACPI tables (device-unique) |
| 35 | `EFIESP` | 253,952 | 319,487 | 32.00 MiB | FAT EFI System Partition (`EFI`, `Windows\System32\Boot`) |
| 36 | `MMOS` | 319,488 | 331,775 | 6.00 MiB | Manufacturing/MMOS partition |
| 37 | `MainOS` | 344,064 | 6,119,423 | 2.75 GiB | NTFS Windows 10 Mobile OS (5,775,360 sectors) |
| 38 | `Data` | 6,127,616 | 61,071,326 | 26.20 GiB | User data (54,943,711 sectors) |

### Post-Unlock GPT Delta (41 Partitions, Verified 10 Dec 2026)

Verified via `VID_045E`-pinned WPinternals 3.0 `-BackupGPT` (`dumps/wpinternals/gpt-unlocked.xml`, gitignored). All other partitions (`DPP`, `MODEM_FS*`, `PLAT`, `MainOS`, `Data`, etc.) remained at their exact stock LBAs and contents:

| Name | Start LBA | End LBA | Size | Role / Notes |
|---|---:|---:|---:|---|
| `IS_UNLOCKED` | 64 | 64 | 512 B | WPinternals unlock marker |
| `BACKUP_BS_NV` | 94,208 | 94,719 | 256.0 KiB | Untouched original `UEFI_BS_NV` |
| `UEFI_BS_NV` | 94,720 | 95,231 | 256.0 KiB | Patched NV (`UEFI Secure Boot: Disabled`) |
| `BACKUP_EFIESP` | 253,952 | 286,719 | 16.00 MiB | Untouched original 1709 `EFIESP` |
| `EFIESP` | 286,720 | 319,487 | 16.00 MiB | Unlocked `EFIESP` (dual-boot `BCD`: default W10M, Vol Up BootShim/`lk2nd`, Vol Down Developer Menu) |
