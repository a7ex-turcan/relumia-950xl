# Pre-Arrival Findings: Microsoft Lumia 950 XL (`cityman`)

Everything below is **pre-arrival reading** gathered on 10 Dec 2026 before the physical phone has been inspected. **Nothing here is a claim about our specific unit** until verified against MTP, UEFI, ACPI (`PLAT`), Windows 10 Mobile (`MainOS`), and live Linux probes (`docs/phone.md`, `docs/board.md`, `docs/log.md`).

---

## 1. Hardware Overview (`cityman`)

| Spec | Expected (Pre-arrival — verify on Day 1) |
|---|---|
| Device / Codename | Microsoft Lumia 950 XL / `cityman` (non-XL Lumia 950 is `talkman`, MSM8992) |
| Variants | `RM-1085` (Single-SIM), `RM-1116` (Dual-SIM) — check exact RM & product code on Day 1 |
| SoC | Qualcomm **MSM8994** (Snapdragon 810), 64-bit `arm64`: 4× Cortex-A57 + 4× Cortex-A53 |
| GPU | Qualcomm **Adreno 430** (supported by upstream Mesa `freedreno` / `a4xx`) |
| PMICs | Qualcomm **PM8994** + **PMI8994** (USB-C / Quick Charge / display bias / haptics / flash) |
| RAM / Storage | 3 GB LPDDR4 / 32 GB eMMC + microSD slot |
| Display | 5.7" 1440×2560 AMOLED (DSI / MDP5) |
| Connectivity | USB Type-C (USB 3.0 / DisplayPort alt-mode / Continuum), Wi-Fi 802.11ac + BT 4.1 (typically QCA6174 — verify from ACPI/W10M), NFC, Qi wireless charging |
| Audio | Qualcomm **WCD9330** codec over SLIMbus (verify from ACPI/W10M) |
| Cameras | 20 MP PureView rear camera (OIS + triple-LED natural flash) + 5 MP front camera + iris scanner IR camera/LED |
| Factory OS | Windows 10 Mobile (64-bit capable hardware running 32-bit ARM W10M) |

---

## 2. Bootloader & Boot Chain Landscape

- **Spec-B Secure Boot:** Like other late Lumias, the 950 XL uses Qualcomm/Microsoft Spec-B UEFI Secure Boot.
  - **WPinternals** unlocks UEFI Secure Boot (enabling Mass Storage Mode, custom EFI apps, and root access) using a stock FFU + emergency loaders (`.ede`/`.edp`).
  - Keep the phone's **exact stock FFU** and emergency loaders on disk (`firmware/`, gitignored) before attempting any unlock so soft-brick recovery via WPinternals / `thor2` is guaranteed.
- **Second-stage boot to mainline `arm64` Linux:**
  - Unlike 32-bit MSM8926 Lumias where `BootShim` → ELF `lk1st/lk2nd` provides `fastboot`, Lumia 950 XL (`cityman`) has extensive **AArch64 UEFI** support from the **LumiaWOA** ecosystem (`Lumia950XLPkg` / EDK2 UEFI via `BootShim`) as well as community **lk2nd / fastboot** and UEFI (`GRUB` / `systemd-boot` / EFI stub) boot paths used by postmarketOS / Mainline4Lumia.
  - **Day-1 research task (before Step 5):** check the current state of:
    1. `Mainline4Lumia` / `postmarketOS` (`wiki.nura.eco` / `pmaports` `microsoft-cityman`) recommended bootloader chain (`lk2nd` vs EDK2 UEFI + fastboot/EFI stub).
    2. Whether `lk2nd` (`fastboot boot` over USB) is available and stable on `cityman` — a reliable `fastboot boot` RAM-only loop is huge for fast kernel iteration without touching eMMC.
    3. How to keep Windows 10 Mobile dual-bootable (via `EFIESP` BCD backup/toggle) so stock W10M remains available for safe battery charging and hardware comparisons.

---

## 3. Existing Mainline Linux & Android Efforts

### Mainline Linux (`arm64`)
- Upstream Linux has core **MSM8994** SoC support (`arch/arm64/boot/dts/qcom/msm8994.dtsi`, clocks, pinctrl, SPMI/PM8994/PMI8994, MDP5, Adreno 430 `msm`/`freedreno`, USB DWC3, SDHCI).
- Community `postmarketOS` (`microsoft-cityman`) and `Mainline4Lumia` trees have booted mainline kernels on `cityman` with framebuffer/display and touch, while subsystems like 3D GPU bring-up under Android, audio (SLIMbus/WCD9330), charging/gauge, Wi-Fi/BT, camera/flash, and modem require board-specific DT nodes, firmware extraction, and driver work.
- **Advantage over 32-bit Lumia 830:**
  - **64-bit `arm64`** means modern LineageOS (21/22+) and modern 64-bit Android apps run cleanly without 32-bit ABI deprecation issues.
  - **3 GB RAM** gives real headroom for Android, Mesa/Freedreno, and background services.
  - **Adreno 430** is much better supported and far faster in upstream Mesa `freedreno` than Adreno 305.

### Community Downstream Reference (`Android4Lumia950`)
- An active community port (`Android4Lumia950`) runs modern unofficial LineageOS (up to Android 16 / LineageOS 23.2) on the Lumia 950 / 950 XL using a heavily backported legacy **3.10** kernel with adapted blobs, with AMOLED, touch, Wi-Fi, BT, LTE/SMS/calls, and cameras working.
- **How we use it:** Our target is **clean mainline Linux + LineageOS** (not a 3.10 downstream kernel), **but** `Android4Lumia950`'s public device trees and kernel DTS files are an excellent cross-check for board-specific GPIOs, regulators, panel init sequences, and sensor orientations — alongside the phone's own ACPI (`PLAT`) and Windows 10 Mobile (`MainOS`) files.

---

## 4. Hard-Earned Lessons Carried Over From Lumia 830 Bring-Up

1. **ACPI + Windows registry/drivers beat guesswork every time.** Decompile `DSDT`/`SSDT` from `PLAT` with `iasl`, extract `SYSTEM`/`SOFTWARE` registry hives + `.sys`/`.dll`/`.mbn`/`.bin` driver inventory from `MainOS` (read-only into ignored `dumps/`), and inspect actual registry keys before writing any driver — never assume a chip is on the PMIC if Windows configures a discrete I2C IC (or vice versa).
2. **USB ports matter during WPinternals unlock/flashing.** Rear motherboard USB 2.0 ports are significantly more reliable than front-panel or picky USB 3.0 ports for Lumia FlashMode / Emergency Download handoffs.
3. **Never touch charger registers without explicit owner approval.** Bring up read-only fuel-gauge telemetry first, verify every register by hand, and use stock Windows 10 Mobile to charge safely until native charging is proven and approved.
4. **Watchdog + `panic=5 oops=panic` + `EFIESP` BCD backup.** Before running unattended or rapid kernel loops, verify that a kernel panic actually resets back into your fastboot/bootloader menu, and always keep a verified copy of the stock Windows 10 Mobile `BCD` so you can switch back to W10M cleanly.
   - **On the 950 XL (Live, 15 Dec 2026):**
     - The APSS watchdog (`qcom_wdt`, `f9017000`) **does reset the phone (PS_HOLD), but its timeout stretches when the CPUs idle.** With a CPU busy, a 30 s timeout bit after about 30 s. With the phone idle, the same timeout took about 4 minutes, because its counter slows down while the CPUs are power collapsed. A first test on 15 Dec gave up after 3.7 minutes and wrongly concluded that it never bites. `qcom_wdt` also stops it from the late suspend phase on, so it guards nothing inside suspend.
     - The **PM8994 PON watchdog** (`pm8916_wdt`, node in `cityman-safety.dtsi`) **does reset it**: a PMIC hard reset when the timeout runs out, POFF reason `PMIC_WD`.
     - A kernel panic reboots via PS_HOLD in about 60 s.
     - PS_HOLD is configured as a hard reset, and **RAM does not survive any of these resets**, so pstore/ramoops cannot carry a log across them. Use the SD card instead.
     - A userspace feeder keeps the PMIC watchdog quiet even when the kernel is stuck in `reboot` or driver shutdown, so a fallback must kill the feeder before trying to reboot.
     - **Make test fallbacks a dead man's switch.** Stop feeding the watchdog before the risky step and restart the feeder only on positive proof. For suspend tests on 16 Dec, the proof was packets from the PC arriving on `usb0`. The UDC `state` file still said `configured` on a dead link, which fooled the first harness for three runs while the phone sat alive with USB dead.
     - **Keep the console loglevel low during PM tests.** Drawing `pm_print_times`' ~700 lines on the efifb console took 9 s each way, long enough for the APSS watchdog to bite while its feeder was frozen.
5. **Minimal AIDL HALs over `mainline-common` stubs.** Clean, focused vendor AIDL HALs (`vibrator`, `lights`, `sensors`, `health`, `power`, interim torch `camera`) compile quickly offline with `clang++` against AOSP/LineageOS AIDL headers and avoid broken generic stubs.
6. **Memory-cap heavy builds.** Always cap Docker kernel builds (`--cpus=2 --memory=2g`) and run LineageOS builds inside a memory-limited cgroup/WSL distro so builds never starve the host PC.
