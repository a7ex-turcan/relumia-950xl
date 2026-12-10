# What This Phone Has Said About Itself

Populate this file during Day-1 read-only inspection ([docs/day1-bringup.md](day1-bringup.md), Step 1) and full eMMC backup verification (Step 4).

**Never put in this file:** IMEI, serial number, Wi-Fi/Bluetooth MAC addresses, USB instance ID, or root key hash. Note `"read, kept out"` where observed.

---

## Identity (Read-Only, Non-Identifying)

| Field | Value | Source |
|---|---|---|
| Model | TBD (`Lumia 950 XL`) | `tools/mtp_info.py` |
| Variant (`RM-xxxx`) | TBD (`RM-1085` or `RM-1116`) | WPinternals `-ShowPhoneInfo` |
| Product code | TBD | WPinternals `-ShowPhoneInfo` |
| Windows 10 Mobile build | TBD | `tools/mtp_info.py` |
| Lumia firmware revision | TBD | WPinternals `-ShowPhoneInfo` |
| Flash app / protocol version | TBD | WPinternals `-ShowPhoneInfo` |
| SecureBoot state | TBD | WPinternals `-ShowPhoneInfo` |
| eMMC chip & raw size | TBD | Mass Storage Mode / Linux `dmesg` |
| Stock FFU (in `firmware/`, ignored) | TBD (size + SHA-256 prefix) | Step 2 |
| Full eMMC backup (in `backups/`, ignored) | TBD (size + SHA-256 prefix) | Step 4 |

---

## GPT Partition Layout (Read from `-BackupGPT` / Full Backup)

Populate after Step 1 (`-ReadGPT` / `-BackupGPT`) and verify against the raw backup in Step 4. Record partition index, name, start LBA, end LBA, size, and role (especially `EFIESP`, `PLAT`, `DPP`, `MODEM_FS*`, `MainOS`, and `Data`).

| # | Name | Start LBA | End LBA | Size | Role / Notes |
|---|---|---|---|---|---|
| — | TBD | — | — | — | Populate on Day 1 |
