# relumia-950xl: How the Work Is Done Here

The goal is **mainline Linux (`arm64`) + LineageOS** on the owner's **Microsoft Lumia 950 XL** (`cityman`, Qualcomm MSM8994 / Snapdragon 810).

Read [README.md](README.md), [docs/findings.md](docs/findings.md), and [docs/day1-bringup.md](docs/day1-bringup.md) before starting work.

---

## Right Now — Live Snapshot (11 Dec 2026)

> This block goes stale as work progresses. When it disagrees with `README.md`, `docs/log.md`, or GitHub issues, **they are the truth** — check them first and verify the phone's actual state before acting.

- **Phase:** Day-1 Steps 1–3 complete (**Spec-B bootloader unlocked**, dual-boot `EFIESP` flashed and stock W10M boot verified live). **Step 6 done 15 Dec:** mainline 6.12 boots RAM-only from `EFIESP` with a USB RNDIS shell at `172.16.43.1` over **SuperSpeed only** (see `docs/log.md` 15 Dec; the Windows boot menu defaults to Linux, i.e. BootShim → systemd-boot, so pick Windows Loader to charge in W10M). **Step 4 done 15 Dec** (full raw eMMC backup in `backups/`, verified 3 ways; ACPI/W10M extracted). **Step 7 done (#7 closed 15 Dec):** I2C/SPI up (PIO), keys + hall verified. **Touch works** (#10, Synaptics S3708AR). **cpufreq + TSENS thermal throttling built in** (#19: patches 0010/0011, schedutil, A53 384–1555.2 MHz, A57 384–1958.4 MHz since kernel #91: the driver relocks each cluster PLL0 and votes VDD_MX_AO nominal above a 1593.6 MHz VCO; open-loop corner-ceiling voltages; passive trips at 80 and 90 °C; full load holds ~80 °C; never run unthrottled high clocks). **cpuidle on** (core retention + power collapse via the EL2 hypervisor's PSCI, `cityman-idle.dtsi`; new untried states get `linux,bringup-disabled`, patch 0012). **The A57 power collapse (`cpu-spc-a57`) is off since 16 Dec:** with it on, sustained USB traffic hung the phone hard (5 hangs in 50 min), then a watchdog panic/reset; never re-enable it outside a deliberate test. **s2idle suspend works** (16 Dec: patch 0504 keeps the USB30 GDSC on, the PM8994 RTC alarm or the power key wakes it (`tools/phone/pwrkey-wake-test.sh`), USB back in 1 s; test with `tools/phone/suspend-test.sh`, a dead man's switch on the PMIC watchdog). **Bluetooth works** (#12, 16 Dec, modules: `tools/phone/bt-up.sh`, W10M firmware renamed `qca/*_00440302.bin`, `tools/phone/hcitest` scans; the NVM's BD address is a placeholder, so hci0 needs a public address). **Wi-Fi works** (#12, 16 Dec: PCIe1 via our MSM8994 QMP PCIe PHY module + `pcie-qcom` msm8994 support, patches 0100/0101, `cityman-wifi.dtsi`; `ath10k_pci` (MSI on SPI 271, verified) with linux-firmware `firmware-6.bin` + W10M `bdwlan30.bin` as `board.bin`; `tools/phone/wifi-up.sh` loads it, `tools/phone/wifiscan` scans, counts only; `tools/phone/wifi-connect.sh <wpa.conf>` joins a network with Debian's arm64 `wpa_supplicant` (pushed to `/tmp/t/wpa`) + `udhcpc`, verified on the owner's 5 GHz WPA2 AP at ≈108 Mbit/s; the network key lives only in RAM on the phone, never in the repo). **Sensors read** (#13, 16 Dec, IIO modules, `tools/phone/sensors-up.sh`): magnetometer, barometer (polled), prox/ALS (light and proximity verified by the owner covering/lighting it), and the IMU, which is an ICM-20x4x (patch 0200 driver), not the DT's MPU6500. **NFC controller works** (#15, 16 Dec: PN547 via `nxp-nci` + the pin-controlled BB_CLK2, patch 0201, `cityman-nfc.dtsi`; `tools/phone/nfcup` powers it up). **Vibration works** (#10, 16 Dec: PMI8994 haptics block, an ERM motor, via patch 0202 `qcom-pmi8994-haptics` + `ff-memless` modules and `cityman-haptics.dtsi`; it keeps the firmware's motor setup and only writes VMAX/EN_CTL/PLAY in SID 3 `0xC000`–`0xC0FF`; `tools/phone/vibrate [ms] [strength]`, checked by the IMU with `tools/phone/imu-shake`). **Battery telemetry works, read-only** (#11, 16 Dec: PMI8994 FG via patch 0203 `qcom_pmi8994_fg` module + `cityman-battery.dtsi`; `tools/phone/battery.sh` prints charge, voltage, current (+ = charging), temperature and the charger's state, read-only (the firmware caps the USB input at 500 mA, so the phone barely breaks even at idle; owner-approved, `tools/phone/chg-watch.sh` raises it to **1200 mA**, the most this PC port holds under full load (1500 collapses), with `tools/phone/kmod/chg_icl`; it backs off to 500 mA at 45 °C and stops on anything abnormal; the firmware's float voltage, charge current and temperature limits stay). **Display works** (#9, 16 Dec): mainline `msm` DRM, loaded as modules, drives the whole 1440×2560 dual-DSI command-mode panel. Patch 0020 adds the 20nm DSI PLL, 0021 the panel driver, 0022 MDP5 split display; the nodes are in `cityman-display.dtsi`. Run `bash tools/display-up.sh` after session-up. msm's runtime PM really powers MDSS down and up, which needs two fixes. Patch 0024: TrustZone's MDSS access config is lost on every `MDSS_GDSC` collapse and must be restored with `scm_restore_sec_cfg(1, 0)` before any MDSS register access, or the bus hangs. Patch 0023: MMPLL0's FSM takes ~0.8 ms to restart. Never read MDSS/MDP registers while they are unclocked or after a GDSC cycle without that restore: both hang the phone. **GPU works (#9, 16 Dec, kernel #84, behind its own SMMU):** msm + Mesa freedreno render on the Adreno 430 (FD430, GL 3.1 / ES 3.1; GMEM rendering correct, `kmscube` on the panel at 60 fps). Run `ALP=1 bash tools/gpu-up.sh` after display-up (the Alpine+Mesa chroot from `vendor/alpine-mesa/`). The kernel votes VDD_GFX since kernel #81: `vdd_gfx_corner` (a `regulator-fixed-domain` on rpmpd VDDGFX, an SVS floor since #84) is the GX GDSC's supply. Patch 0037 keeps the SMD (RPM) interrupt on through suspend: without it every RPM request from a noirq callback timed out after 5 s, and the GPU hung after resume. **GPU clocks 27–628 MHz** by msm's devfreq (kernel #83): Windows' ACPI plan for this MSM8994 v2.1 / speed bin 0, and the RPM raises VDD_GFX with the clock itself (760 mV at 148 MHz up to 1000 mV at 628, *Live*). The gpu-thermal zone throttles at 80 °C. Checks: `tools/phone/gpu-steps.sh`, `gpu-heat.sh`. Patch 0038 lets suspend work more than once (mdp5 takes its pipes back on resume). GMEM is in OCMEM (patches 0025–0028, 0033: the OCMEM lock must be a SiP call). **The display and the GPU each run behind their own SMMU** (kernel #79; no VRAM carveout any more). Both SMMUs belong to TrustZone; qcom_iommu (`CONFIG_QCOM_IOMMU=y`, patch 0035, `qcom,msm8994-iommu`) drives the OS's banks:
  - The GPU's SMMU is ACPI `MMU3`, `0xfdb10000`: banks 0/1.
  - The display's is `MMU0`, `0xfd9cc000`: bank 0, under the MDSS node, with secure id 1.
  - That SMMU refuses privileged accesses to AP[1]=1 pages, and unprivileged ones to AP[1]=0 pages. The MDP fetches privileged, DSI command DMA unprivileged, so patch 0036 maps display buffers `IOMMU_PRIV` except DSI's. Test tool: `tools/phone/kmod/mdp_ats`.
  - TrustZone's secure page-table pool goes at the first attach (the GPU's bind), **never before msm's first MDSS power-up**: given earlier, display-up reset the phone in 26 of 33 tries.
  - `restore_sec_cfg(18)` and a bank reprogram at every resume.
  - SCTLR.AFFD set (otherwise every AF=1 page faults).
  - Debug tool: `tools/phone/kmod/smmu_probe`.
  - **Never read the SMMU's global registers (`0xfdb10000`–`0xfdb17fff`): even after the restore, a read resets the phone.**
  - Never read a bank's ACTLR, TCR2 or CONTEXTIDR (SError, reset).
  - Never write the banks of an SMMU whose restore failed.
  - The other bank registers (`0xfdb18000`+) read fine after the restore.
  - A reset from TrustZone leaves PON POFF_REASON1 `0x02` (PS_HOLD); a Linux panic leaves `0x04` (the PMIC watchdog's `bite_on_panic`).
  - Read the reset reason with `dd if=/sys/kernel/debug/regmap/0-00/registers bs=9 skip=$((0x808)) count=8`. **Never read the whole PM8994 regmap file (`grep`/`cat` over it): that resets the phone. Never read PM8994 SID 1 (`0-01`) through regmap debugfs at all (#27).** Patch 0030 keeps msm's debugfs register dump out of the SMMU. Patch 0034 keeps `mmss_s0_axi_clk` (the MMSS NoC's DDR port, the GPU's `mem_iface`) always on: without it the GPU's first suspend turned it off and the MDP read black (the console stayed black after any GPU use). Never send the RPM a voltage (`uv`) for PMI8994 S2 (`VDD_GFX`): it resets the phone; corner/enable votes are fine. Mainline's octagon DT drove S2 over SPMI behind the RPM's back; `cityman-gpu.dtsi` disables that. **After every phone boot run `bash tools/session-up.sh`**: it arms the PMIC watchdog feeder, loads the battery driver and starts that governor; the owner approved writes to the FG memory interface's `0x4440`–`0x4443` only, for SRAM reads; anything else in the FG or charger still needs a new OK). **Watchdogs:** the PM8994 PON watchdog (`pm8916_wdt` module, `cityman-safety.dtsi`, `keep_in_suspend=1` for suspend tests) is the reliable one; with patch 0014 it also bites ~1 s after any panic (`bite_on_panic`, default on), because the panic's PSCI reboot can hang in TZ (16 Dec); the APSS watchdog bites but takes ~4 min on an idle phone and is off inside suspend. RAM does not survive resets (no pstore): logs that must outlive one go to the SD card. New drivers are tested as modules first (`CONFIG_MODULES=y`, `out/day1-efi/modules/`, insmod by hand). **EFIESP can now be written from the Linux shell** with `tools/write_efiesp.py` (guarded, verified); it never reboots, and the W10M/WPinternals path stays as recovery.
- **LineageOS 24.0 boots on its own (#8, #29, 17 Dec):** systemd-boot's default entry `lineage.conf` boots the Linux shell's kernel (#96) with `cityman.boot=android`, and its initramfs kexecs Android (`kexec_file_load`, `cityman-kexec`) from XBOOTLDR's `/cityman/android/{Image,ramdisk.img,cmdline.txt}` (write them with `tools/phone/xbootldr-sync.sh`; this firmware's systemd-boot never sees XBOOTLDR itself). **After a reboot expect Android, not the shell.**
  - To the Linux shell: `adb reboot bootloader` (misc's bootloader message), `tools/phone/reboot.sh shell`, or the menu's "Linux shell" entry (volume keys, 3 s). A PMIC watchdog reset (POFF `0x04`) also boots the shell once.
  - In Android: adb only as `vendor/platform-tools/adb.exe -s cityman950xl` (adb root is off by LineageOS's setting). "Stay awake while charging" is on. **A real suspend in Android kills USB for good** (#36): mainline dwc3 soft-disconnects the gadget, adbd's FunctionFS goes down, the reconnect never comes, and the UDC keeps saying `configured` (19 Dec: 9 h stranded until the owner restarted the phone). **Never trigger an Android suspend unless the owner is at the phone.**
    - `cityman-usb-heal.sh` (build 42+) holds a kernel wakelock (`cityman-usb-host`) while a USB host is on VBUS, as Qualcomm's dwc3-msm does, so Android should not suspend on the PC; it is held from ~28 s, but no screen-off has tested it live yet.
    - After a resume it trusts `configured` only once 8+ dwc3 interrupts prove the host enumerated the gadget. If not, it re-binds and alternates the lane polarity, and with `persist.debug.cityman.usb_fallback_min 3` (set) reboots into the shell. **The fallback worked live on 19 Dec 16:05**: a boot with no USB (#38) was back in the shell by itself 6 min later. The post-resume check is tested off the phone only (`tools/android/usb-heal-test.sh`).
    - About one Android boot in several comes up with no USB (#38): after the HAL's double bind, an unbind at ~40 s leaves the configfs gadget's mutex held for good (19 Dec log).
    - Android's kernel is #12 on XBOOTLDR, with #13's modules in super since build 43 (patch 0103: ath10k handles the firmware's suspend NACK, #43).
  - **The battery resets Android on undervoltage under load (#37, POFF2 `0x20`, even at 61 %).** `vendor.prop` caps the A57s at 1536 MHz from the boot (`debug.cityman.a57_max`). Charge to 60–70 % in the shell before heavy runs, and never lift the cap with this battery.
  - Switches over adb's shell (`init.cityman.rc`, `debug.cityman.*`): `a57_max`/`a53_max`/`gpu_max` caps, `a57_min`/`a53_min`/`gpu_min` floors, `topapp_uclamp_min`/`fg_uclamp_min`, `gpu_up`/`gpu_down` (msm devfreq thresholds via a debugfs mounted only for the write), `gpu_poll` (devfreq polling, ms), `eas` (sched_energy_aware), `fw_restart=1` (restarts SurfaceFlinger and zygote, for `debug.sf.*` and Mesa switches in SystemUI; the keyguard returns). Also `debug.hwui.stretch_as_scale` and `debug.mesa.fd.damage`.
  - **Our power HAL** (`android/device/microsoft/cityman/power/`, build 28+) lifts at a touch (600 ms after the last) and while an app starts.
    - Its knobs are `debug.cityman.boost_*` props: `boost_uclamp` (top-app), `boost_fg_uclamp` (SystemUI is in `foreground`, also with the shade open), `boost_a53_khz`/`boost_a57_khz`, `boost_gpu_hz`, `boost_ms`.
    - Defaults since build 32: top-app and foreground at uclamp 50, the GPU floored at 303 MHz. CPU floors were rejected.
    - State: `dumpsys android.hardware.power.IPower/default`.
  - Other build 30+ defaults: SurfaceFlinger in duration mode with a 20.5 ms app window (`debug.sf.use_phase_offsets_as_durations=1`, `debug.sf.late.app.duration`); EAS on (energy model from the DTB).
  - Mesa switches, read per process, all **off**:
    - `debug.mesa.fd.tc` (Gallium threaded context on a4xx, patches 0002/0003). It draws right but gains nothing, costs ~300 mA, and hangs the boot animation (`setprop ctl.stop bootanim`).
    - `debug.mesa.fd.glthread` + `debug.mesa.mesa.glthread` (glthread): no gain.
    - `debug.mesa.no.error`: no gain.
  - Baseline (build 34, 18 Dec): Settings ~59 fps (p50 13 ms), drawer ~59, shade ~50 (SystemUI's UI thread and its layer frames). Benches: `tools/android/fps-bench.sh`, `ab.sh` (`ab.sh` restarts only Settings and the launcher; put `fw_restart` in an arm for SystemUI), `framestats.py`.
  - **Build 35** (super `64f785a0…`, built 18 Dec, written 19 Dec 00:16): the UI renders at 1080×1920 (420 dpi) and the display engine's planes scale it to the panel (`overlay/CitymanFrameworksOverlay`, `config_maxUiWidth` 1080; GPU stage 5.7 → 3.6 ms in Settings, 7.9 → 4.9 ms in the drawer). The cap also applies over any `wm size` (`wm size 1440x2560` still gives 1080×1920), so 1440p needs a build without the overlay. `fps-bench.sh` scales its gestures to `wm size`.
  - **Build 37** (super `0614061d…`, written 19 Dec 03:03): **Wi-Fi works in Android** (#12): 802.11ac, ~285 Mbit/s down. The QCA6174 must be off (WLAN_EN low) >13 s (24 s is enough) before power-up, or it trains the link but never answers on the bus until it has been off that long again. WLAN_EN stays high through a reset and the firmware, so Android's PCIe PHY is not in `modules.load`: `cityman-wlan.sh` loads it at 30 s of uptime (`debug.cityman.wlan_at`), and the shell's `wifi-up.sh` waits for 30 s too.
  - **Build 38** (super `0e0cb04a…`, written 19 Dec 03:40): **Bluetooth works in Android** (#12): on at boot, discovery finds devices. `cityman-btaddr` (vendor, post-fs) gives hci0 a stable public address from a salted hash of the eMMC CID (never printed; not the factory one), without which the kernel keeps hci0 unconfigured and the HAL waits forever; `bluetooth.core.le.vendor_capabilities.enabled=false` because this firmware answers LE_ADV_FILTER with a wrong opcode and the stack aborts. Pairing and audio not tried yet.
  - **Build 41** (super `37a1662a…`, written 19 Dec 05:08): **NFC works in Android** (#15, screen on; no tag tried yet). Our `pn54x_i2c` module (`tools/phone/kmod/pn54x_i2c`, on the `&pn547` node in place of `nxp-nci_i2c`) gives NXP's HAL `/dev/pn54x`; `nfc/` wraps NXP's pn8x HAL (`nfc_nci_nxp`) in an AIDL INfc V1 service. Three fixes make it start:
    - The wrapper passes `core_initialized` one byte (0).
    - It sends PRE_DISCOVER_CPLT from `preDiscover()`; under AIDL the stack waits for it.
    - `android/patches/hardware/nxp/nfc/0001`: the chip comes from `NXP_NFC_CHIP` (pn8x took it for a PN80T), and `set_clock()` keeps the PLL bits.
    - Build 39's pn8x wrote the PN547's clock setting A003 as 0x01; it was restored to Windows' 0x11 (`tools/android/root/nfc-setclk.sh`).
    - `HOST_LISTEN_TECH_MASK=0x03`: the chip refuses a T3T routing entry, so there is no HCE-F.
    - Toggle with `cmd nfc disable-nfc`/`enable-nfc` (`svc nfc` fails for the shell user).
    - Tests as root: `tools/android/root/nfc-state.sh`, `nfc-restart.sh` (NCI logs on; never with a tag near, they carry its ID); `tools/phone/pn54xtest` (`poll`, `conf`, `route`, `setclk`) talks to the chip directly with the HAL stopped.
  - **Screen-off reset fixed (Android kernel #12 on XBOOTLDR, 19 Dec 05:55; patch 0102).** The phone used to reset ~80 s after the screen went off: suspend under a live PCIe link (the Wi-Fi chip) collapsed the PCIe GDSC and hung the bus.
    - Now pcie-qcom puts itself on the awake path while it keeps the link, and the GDSC (`GENPD_FLAG_ACTIVE_WAKEUP`) stays on through that suspend only.
    - Not `PWRSTS_RET_ON`: Android's kernel #11 tried it, and it left the GDSC on from the first deferred probe, so the QCA6174 never answered again (no wlan0).
    - Shell kernel #100 (0102 too) is on EFIESP since 19 Dec 15:40, so it is also the first stage of every Android boot.
    - With Wi-Fi on, ath10k's WoW suspend (AOSP's `wowlan_triggers=magic_pkt`) gets no answer: 3 s, then cfg80211 falls back to a plain stop. The one try in 60 s was aborted by a wake event (#43).
    - `tools/android/root/screen-off-test.sh` tests a screen-off hands-free (RTC alarm, then `KEYCODE_WAKEUP`). USB still dies across a real suspend (#36). On 19 Dec the fallback did not fire either, because the UDC still said `configured` (fixed in build 42, see above).
  - **Root in Android** (build 36+): `bash tools/android/root.sh <script.sh>` runs a script as root (`debug.cityman.root` → `cityman-root.sh` in the userdebug `su` domain, USB stays up; never `adb root`); scripts in `tools/android/root/`.
  - **CPU profile** (build 35+): `bash tools/android/prof.sh <label> shade|settings|drawer [s]` records every CPU with simpleperf as root (`setprop debug.cityman.prof 1` → init runs `cityman-prof.sh` in the userdebug `su` domain) during one fps-bench scenario and reports per thread and by function; `tools/android/prof-sym.sh` gives it Mesa's symbol table.
  - The shade is SystemUI's own CPU work at the A57s' 1536 MHz cap; its touch boost is uclamp 50, and 100 gains nothing. The memory bus already runs at its top clock all the time (#41).
  - The lock screen redraws the whole window ~2 s of every few until the first unlock after a boot (#40). Dismiss the keyguard before idle measurements.
  - New Linux shell kernels: RAM-test them first with `tools/phone/kexec-linux.sh` (kexec from the running shell).
- **Phone state:** Microsoft **Lumia 950 XL Dual SIM (`RM-1116`, product code `059X523`, `PlatformID: Microsoft.MSM8994.P6211.2.1`)**, Windows 10 Mobile **`10.0.15254.0`** (1709), Firmware `01078.00053.16236.35018`, **UEFI Secure Boot: Disabled**, battery `98%` (11 Dec 10:21), connected on rear motherboard USB-C (`AMD USB 3.10`); **USB-C-to-C only, and UEFI USB Mass Storage fails on both of this PC's AMD controllers**. Stock FFU + emergency loaders verified in `firmware/`. `EFIESP` = `efiesp-cityman-k100.bin` (sha256 `adf58ceb…`) since 19 Dec 15:40: kernel #100 = #98 + patch 0102, with #98's DTB unchanged (`3a39022b…`; before it, `efiesp-cityman-eas.bin` `4d098203…`, kernel #98 with a DTB that adds the CPUs' `dynamic-power-coefficient` for Android's energy model; #98: CPU capacities in the DT, and every boot appends the PMIC reset reasons to XBOOTLDR `/cityman/resets.log`; systemd-boot entries LineageOS (default) and Linux shell; repacked from the live image each time, see `docs/log.md`; Windows boot menu, 10 s: Windows Loader · Linux 6.12 BootShim signed · Linux 6.12 BootShim unsigned (the default) · Developer Menu). **W10M boot verified live 11 Dec 10:20 after a crash loop. Every future `EFIESP` must keep `testsigning`+`nointegritychecks` inheritable by Windows Loader AND keep `SbcpFlightPolicy.p7b`, or the Windows kernel stops ~5 s in. Never use Developer Menu UEFI-variable delete options** (see `docs/log.md`, 11 Dec). `BACKUP_EFIESP`, `BACKUP_BS_NV`, `DPP`, `PLAT`, `MODEM_FS*`, `MainOS`, `Data` never written; `UEFI_BS_NV` rewritten once with the unlock image.
- **CRITICAL — Co-attached Nokia Lumia 830 (`../relumia/`):** The owner's Lumia 830 (`VID_0421` / Android `VID_18D1` / USB RNDIS `172.16.42.1/24`) is permanently plugged into this same PC with active sibling agents working on it.
  - **NEVER unplug, reboot, flash, or collide with the Lumia 830 or its agents.**
  - Only use our local `VID_045E`-pinned `vendor/wpinternals-3.0-build/WPinternals.exe` (logs/config isolated at `WPInternals-950xl.log`/`.config`; ignores `VID_0421` and disks `<= 20 GB`).
  - **Mainline Linux USB RNDIS subnet:** use **`172.16.43.1/24`** (never `172.16.42.1/24`, which belongs to the Lumia 830).
  - **Never run bare `fastboot` or `adb`** without pinning `-s <serial>` and ensuring zero collision with 830 agents; prefer zero-`fastboot` boot/dump paths when available.
  - **Desk camera (`tools/cam.py`):** since 17 Dec a Logitech C920 (1920×1080) close over the 950 XL, whose screen fills the frame with the phone's top at the left; `tools/cam-crop.py <frame> <out>` turns it upright, and the console is readable. The Lumia 830 is out of view.

---

## Core Engineering Discipline

1. **Try first; verify on the real hardware.** Do not argue the odds beforehand, and never confuse a claim from web reading, another Lumia model, or a Windows driver with a fact verified on *this* unit. Explicitly label every claim as *Pre-arrival*, *ACPI*, *Windows*, or *Live*.
2. **Full raw eMMC backup before the first permanent write.** Keep it on this PC under `backups/` (gitignored) with verified SHA-256 + standalone copies of device-unique partitions (`DPP`, `MODEM_FS*`, `PLAT`, GPT). The backup is both the safety net and the source of truth for ACPI tables and Windows 10 Mobile drivers/firmware.
3. **RAM-only first.** Always test new kernels, device-tree blocks, and drivers in a RAM-only boot (`fastboot boot` or non-destructive UEFI RAM boot) with `panic=5 oops=panic` before flashing anything to storage.
4. **Log every phone action in order.** Record date/time, exact command/tool, file SHA-256, screen/log observation, and outcome in [docs/log.md](docs/log.md). A phone that won't boot cannot tell you what was flashed last.
5. **The phone is expendable; the PC is NOT.** Ask the owner before installing Windows drivers, triggering UAC/admin prompts, editing `.wslconfig`, running `wsl --shutdown`, or changing Windows OS settings. Keep builds inside Docker or a dedicated WSL distro with explicit memory caps.
6. **Charger & battery safety rule (hard gate).**
   - **Never write to PMIC charger registers (`PMI8994` / SMBCHG / fuel-gauge config) without explicit owner approval**, and **never run custom charging code unattended**.
   - Until native Linux/Android charging is proven safe and approved, keep stock Windows 10 Mobile bootable as the safe charging path.
   - Always check battery level before flashing or heavy tests.
7. **Watchdog & unattended safety.** Do not run untested built-in kernel code unattended without a verified watchdog + `panic=5 oops=panic` path back to fastboot. Load brand-new kernel drivers as modules during initial RAM-only testing so a probe hang doesn't lock the boot before the watchdog feeder starts.
8. **Never auto-kill a flash.** If flashing an FFU or large partition (`super`, `MainOS`), launch it cleanly and let it finish; killing a flash mid-write can hard-brick the device into EDL.

---

## Privacy & Public-Repository Rules (STRICT)

This repository is **PUBLIC** (`a7ex-turcan/relumia-950xl`). **Never commit, push, or paste into GitHub issues or PRs:**
- IMEI, serial number, Wi-Fi or Bluetooth MAC addresses, USB instance IDs, or root key hashes.
- Flash backups, raw partitions, `.ffu`, `.img`, `.bin`, `.mbn`, `.ede`, `.edp`, or unit-specific calibration/provisioning blobs.
- Proprietary Windows 10 Mobile / Microsoft / Qualcomm / OEM driver binaries or firmware files (they stay strictly in gitignored `dumps/` or `firmware/`).
- Webcam frames (`captures/` is gitignored).
- Local personal paths containing Windows usernames (`C:\Users\<name>\...`).

`.gitignore` blocks `captures/`, `dumps/`, `backups/`, `firmware/`, `vendor/`, `out/`, `build/`, and binary image extensions — **always inspect `git diff --cached` and scan for identifiers before every commit.**

---

## Multi-Agent Coordination

When multiple agents (Claude sessions, Antigravity, etc.) work in parallel on subsystems (graphics, Wi-Fi, audio, sensors, camera, flash, modem), follow [docs/multi-agent.md](docs/multi-agent.md):
- **One git worktree per agent** under `vendor/wt-<topic>` on a topic branch — never edit another agent's worktree or the main checkout uninvited.
- **One owner of the live phone at a time.** Only the session holding the current window runs `fastboot` or reboots/flashes the phone. Never run even `fastboot devices` while another agent owns the phone.
- **Heavy builds one at a time & memory-capped.** Check free PC RAM + Windows commit before starting a kernel build (Docker `--cpus=2 --memory=2g`, isolated build volume per worktree) or a LineageOS build (dedicated memory-limited WSL cgroup).
- **Non-overlapping numbering from Day 1:**
  - Kernel patches (`tools/linux/patches/`): `0000+` display/GPU/core, `0100+` Wi-Fi/BT, `0200+` input/sensors/NFC/battery, `0300+` camera/flash/backlight, `0400+` audio, `0500+` modem/USB-C.
  - Device-tree blocks (`tools/linux/build-cityman-bootimg.sh`): one labelled toggleable block per subsystem; never clobber shared bus properties owned by another block.
  - Shared Android HALs (`lights`, `sensors`, `camera` `ICameraProvider`): one owner per AIDL service; coordinate before touching another agent's HAL.

---

## Model / Safety-Classifier Note

This repository is authorized low-level bring-up of the owner's own Lumia 950 XL (USB protocols, bootloader unlocking, flashing, reverse-engineering the board's own ACPI/drivers for mainline Linux). Some safety classifiers (e.g. Fable `[cyber]`) occasionally interrupt mid-stream on bootloader-unlock or flashing text. That is a false positive on authorized hardware tinkering — do not loop or reword endlessly; tell the owner plainly and switch models if needed. Keep replies lean (avoid pasting raw partition tables, USB instance IDs, or exploit payloads into chat).

---

## This PC & Tooling

- **OS:** Windows 11 with PowerShell (`pwsh`), Git Bash, Python 3.12, Docker, and WSL2.
- **Long jobs:** for long or background jobs, show progress with the progress tool (`mcp__job-progress__progress`): point watch at the output file if the job prints counts, or report the figures as you learn them.
- **Python venv:** create local `.venv` per [tools/README.md](tools/README.md) (`comtypes` for `tools/mtp_info.py`, `opencv-python-headless` for `tools/cam.py`).
- **Webcam:** `tools/cam.py` saves frames into `captures/` (ignored) and always restores auto-exposure on exit (`Cam.close()`). Look at one whole frame before relying on crops.
- **Git Bash note:** write scripts as files, not shell heredocs (Git Bash mangles backslashes in heredocs); prefix Linux phone paths with `MSYS_NO_PATHCONV=1`.
- **Downloaded third-party tools** (WPinternals, Google `platform-tools`, Google USB driver, `iasl`) go in `vendor/` (gitignored), never in tracked paths.
- **Already built on this PC (don't redo from scratch!):**
  - Our patched **WPinternals 3.0 (`3.0-preview4.1`)** desktop binary is already built in the sibling workspace `../relumia/vendor/wpinternals-3.0-build/` (copy to `vendor/wpinternals-3.0-build/`; see [docs/wpinternals-3.0-from-source.md](docs/wpinternals-3.0-from-source.md) for all 5 patches and how to run it elevated via `C:\ProgramData\WPInternals\WPInternals.log`). It also contains the `DiscUtils.*.dll` assemblies used by `tools/windows/extract-mainos.ps1`.
  - Portable Google `platform-tools` (`adb.exe`, `fastboot.exe`) and the signed Google USB driver are already unpacked in `../relumia/vendor/platform-tools/` and `../relumia/vendor/google-usb-driver/` (copy into `vendor/` as needed).

---

## GitHub Workflow

- **Remote:** `a7ex-turcan/relumia-950xl` (**public**).
- **Multi-account `gh` auth:** more than one GitHub account is signed in on this PC. Always pin the token before `gh` commands:
  - PowerShell: `$env:GH_TOKEN = (gh auth token -h github.com -u a7ex-turcan)`
  - Git Bash: `export GH_TOKEN=$(gh auth token -h github.com -u a7ex-turcan)`
- **Local git identity:** configured in `.git/config`; leave it as-is.
- **Issues as the plan:** `#21` is the pinned Route & Milestone Tracker. Track each bring-up milestone and subsystem as a GitHub issue with priority (`P0`–`P3`) and `area:` labels; mark `in-progress` when claimed so parallel agents don't duplicate work; close only after **live verification** on the phone with evidence logged.
