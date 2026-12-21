# Host & Dump Tools

Reusable PC-side helpers for bringing up mainline Linux and LineageOS on the Lumia 950 XL (`cityman`).

## Python virtual environment (one-time)

```powershell
python -m venv .venv
.venv\Scripts\python -m pip install comtypes opencv-python-headless capstone pefile unicorn
```

## Scripts

| Tool | Purpose |
|---|---|
| `tools/mtp_info.py` | Read-only Windows Portable Devices (MTP) query while Windows 10 Mobile runs: model, OS version, battery level. Never reads or prints the serial number or USB instance ID. |
| `tools/cam.py` | Capture a frame (`captures/<name>.jpg`) or 16-frame averaged PNG (`--photo`) from the desk webcam. Always restores auto-exposure on exit. `captures/` is gitignored. |
| `tools/shell.py` | Interactive shell or single-command runner over USB RNDIS telnet (`172.16.42.1:23`) while the phone runs a RAM-only Linux image. |
| `tools/push.py` | Copy files onto the RAM-only Linux image over USB RNDIS (`nc` port 24) with MD5 verification. |
| `tools/pull.py` | Pull files/directories from the RAM-only Linux image into a local `.tar` (`nc` port 25). |
| `tools/windows/extract-mainos.ps1` | Read-only NTFS file extractor for the `MainOS` partition inside a raw full-eMMC backup (`backups/`). Extracts drivers, firmware, and registry hives into `dumps/` (gitignored). |
| `tools/windows/hive-key.py` | Read-only parser for Windows registry hive files (`SYSTEM`, `SOFTWARE`) extracted into `dumps/`. |
| `tools/windows/re/pexref.py` | Strings, functions, callers and disassembly of a Windows ARM (Thumb-2) driver, by function (`.pdata` + relocations). |
| `tools/windows/re/oempanel-seq.py` | Runs a DSI sequence builder of Windows' panel driver `oempanel.sys` in Unicorn and prints the panel commands it emits (#49: the Glance sequence). |
