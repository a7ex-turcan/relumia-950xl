# Multi-Agent Coordination Protocol

When more than one agent (e.g. Claude sessions + Antigravity) works on `relumia-950xl` in parallel, follow these rules strictly to prevent clobbered files, OOM crashes on the host PC, or corrupted flashes on the phone.

---

## 1. Git Worktree Isolation

- The **main checkout** (`D:\Projects\relumia-950xl`, branch `main`) is held by one coordinating session (typically display/GPU/core Android integration) that merges reviewed branches and owns Android flashes.
- Every parallel subsystem agent works in its **own git worktree** under `vendor/wt-<topic>` (gitignored) on its own branch (e.g., `wifi/qca6174`, `audio/wcd9330`, `camera/cci`, `flash/torch`):
  ```powershell
  git worktree add vendor/wt-<topic> -b <topic-branch> main
  ```
- **Never** modify another agent's worktree, `main`, shared Docker volumes, or the shared LineageOS build tree without explicit coordination.
- Keep isolated build outputs per worktree (e.g. Docker volume `relumia950xl-kernel-build-<topic>` and output dir `vendor/wt-<topic>-out/`).

---

## 2. Live-Phone Ownership & RAM-Only Windows

- **Only one agent holds the live phone at any time.**
- Short, strictly **read-only** `adb shell` commands may be allowed when agreed, **but never run `fastboot` (not even `fastboot devices`)**, never reboot, and never write to sysfs/devices while another agent owns the phone.
- **Test new kernel drivers in a RAM-only window** (`fastboot boot` / non-destructive RAM boot with `panic=5 oops=panic`, zero storage writes). Ask for a window, run the test, log everything in `docs/log.md`, and hand the phone back in a clearly stated state (e.g., waiting in `fastboot`).
- **Unattended safety:** do not boot untested built-in kernel code while nobody is at the desk unless the watchdog + `panic=5 oops=panic` reset path back to fastboot has been live-verified on this phone.

---

## 3. Host PC RAM & Build Discipline

The host PC runs Windows 11 + WSL2 + Docker (which share the WSL2 VM memory budget) alongside the owner's own apps:
- **Heavy builds one at a time, announced:** never overlap two LineageOS builds or an Android build + unthrottled kernel build.
- **Check free physical RAM and Windows commit** before launching any build.
- **Cap Docker kernel builds** politely (e.g. `--cpus=2 --memory=2g`) when parallel agents are active.
- **Never** edit `.wslconfig`, run `wsl --shutdown`, install Windows drivers, or trigger UAC prompts without owner permission.

---

## 4. Non-Overlapping Numbering & Shared Subsystems

Reserve ranges up front so parallel branches merge cleanly into `main`:

### Kernel Patches (`tools/linux/patches/`)

| Range | Area |
|---|---|
| `0001`–`0099` | Display, GPU (`msm`/`freedreno`), `simpledrm`, core Android/cgroup/SoC fixes |
| `0100`–`0199` | Wi-Fi & Bluetooth |
| `0200`–`0299` | Input (touch, keys, haptics), sensors, NFC, fuel gauge / battery |
| `0300`–`0399` | Camera sensors, CAMSS, camera flash / torch, display brightness/backlight |
| `0400`–`0499` | Audio (SLIMbus, WCD9330, ADSP audio) |
| `0500`–`0599` | Modem, GPS, USB-C / PD / wireless charging |

### Device-Tree Blocks (`tools/linux/build-cityman-bootimg.sh`)

- Give each subsystem **one clearly numbered block** guarded by an environment toggle (e.g. `WIFI=1`, `AUDIO=1`, `CAMERA=1`, `FLASH=1`, `NFC=1`).
- On **shared buses** (e.g. CCI shared by cameras and flash, I2C shared by multiple sensors, SPMI shared by PMIC blocks):
  - Never overwrite shared bus properties (`clocks`, `clock-names`, `assigned-clocks`, `pinctrl-0`) set by another block.
  - Guard `fdtput -d` / `fdtput -c` idempotently (`fdtget ... || fdtput -c ...`) so blocks work in any combination (`A=1 B=0`, `A=0 B=1`, `A=1 B=1`).

### Shared Android HALs & Charger Safety

- **One owner per Android AIDL service** (`lights`, `sensors`, `camera` `ICameraProvider`, `health`, `power`, `vibrator`). If an interim HAL (such as a torch-only `ICameraProvider`) is created ahead of the full subsystem HAL, document the handoff explicitly so the full HAL cleanly replaces it later.
- **Charger safety gate:** nobody writes to charger registers (`PMI8994` SMBCHG / input limits / watchdogs) without explicit owner sign-off and coordination with the main session.
