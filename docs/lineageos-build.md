# Building LineageOS 24.0 for the Lumia 950 XL (#8)

Why 24.0, and on which device trees: [lineageos-version.md](lineageos-version.md). The partitions it
runs from: [android-partitions.md](android-partitions.md). Started 17 Dec 2026.

## The build machine

- **WSL2 distro `relumia-build`** (Ubuntu 22.04, disk `D:\relumia-build\wsl\ext4.vhdx`, user
  `builder`).
  - It was made for the Lumia 830's LineageOS 21. The owner dropped Android on the 830 (17 Dec), and
    that tree (195 GB) and its ccache were deleted.
  - The distro and `D:\relumia-build\` stay: the 830's W10M scripts still run in it.
- **Host packages beyond the 830's setup:** Mesa's Meson build needs Python modules that the build
  does not bring: `apt-get install python3-mako python3-yaml python3-packaging python3-ply
  python3-pycparser ninja-build` (installed 17 Dec, after builds failed on `mako`, then on Meson not
  finding `ninja` in `/usr/bin`).
- **Sources:** `/home/builder/cityman-24.0`. Shallow `repo` checkout of `lineage-24.0` plus the local
  manifest [tools/lineage/local_manifests/cityman.xml](../tools/lineage/local_manifests/cityman.xml).
  - The local manifest adds the mainline device projects, i.e. everything the `lineage.dependencies` of
    `device/mainline/{common,qcom-common,generic}` pull in, recursively.
  - 134 GB checked out (17 Dec).
- **Memory:** the build runs inside a cgroup (16 GB by default) with a 32 GB swap file. A loop drops the
  page cache whenever the VM grows past its start plus the limit plus 3 GB, so the VM gives the memory
  back to Windows. The 830's builds in this distro showed (8–10 Dec) that a cgroup alone is not enough.
  - **Soong's analysis is the peak.** Android 17's `soong_build` is one Go process, and it reached
    about 41 GB (21 GB resident, the rest in swap) even with the trees below left out. The VM has 30 GB.
    So use `MEM_GB=22` for any run that analyses again (first build, a changed `.mk` or `Android.bp`).
    The analysis then takes about 5½ minutes; at 16 GB it swapped for over 8 minutes before it was stopped.
  - A `GOMEMLIMIT` in the build's environment changed nothing: it did not show in `soong_build`'s
    environment (soong_ui starts it through `nsjail`), and its memory was the same. Swap is the only relief.
  - `device.mk` leaves tests, automotive, Google's devices and HALs, and Qualcomm's CAF HALs out of
    the analysis (`PRODUCT_SOURCE_ROOT_DIRS`). `build.sh` sets `ALLOW_MISSING_DEPENDENCIES=true` so
    that kept modules that depend on them fail only if built.
  - Two references still fail the analysis, and [soong-ns-check.py](../tools/lineage/soong-ns-check.py)
    finds both before a run: a `soong_namespace` import of a skipped tree, and a `team`/`default_team`
    whose module is in one. Blueprint matches the list as string prefixes, and the longest wins, so
    `packages/services/Car/teams` stays while the rest of `packages/services/Car` goes.

| Step | Command (Git Bash, repo root) |
|---|---|
| Fetch, or catch up | `MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/sync.sh` |
| How far the fetch is | `… -u builder -- bash …/tools/lineage/progress.sh` |
| The Android kernel | `ANDROID=1 bash tools/linux/docker-build.sh` (own volume `relumia-950xl-kbuild-android`, output `out/android-kernel/`) |
| Device tree, SoC, kernel, firmware into the tree | `… -u builder -- bash …/tools/lineage/setup-tree.sh` |
| Build | `MEM_GB=22 WSLENV=MEM_GB MSYS_NO_PATHCONV=1 wsl -d relumia-build -u root -- bash …/tools/lineage/build-limited.sh [goal]` |
| The phone's files from a build | `… -u builder -- bash …/tools/lineage/make-boot-files.sh` (into `~/android-boot` in the distro: XBOOTLDR files with loader entries, raw `super.img`, `SHA256SUMS`; copy the small ones to `out/android-boot/` from `\\wsl.localhost\relumia-build\home\builder\android-boot`) |

Do not edit `sync.sh` while it runs. bash reads a script as it goes, so an edit garbles the rest of the run
(17 Dec: `repo sync` had finished, then the tail failed).

## The device

[android/device/microsoft/cityman](../android/device/microsoft/cityman) (`lineage_cityman`,
`lunch lineage_cityman-cp2a-userdebug`) is built on LineageOS's mainline trees:

- **`device/mainline/qcom-common`, with a new SoC family `msm8994`.**
  - Its files are in [android/qcom-common/soc/msm8994](../android/qcom-common/soc/msm8994); `setup-tree.sh` copies them in.
  - The device sets `TARGET_QCOM_SOC_FAMILY` itself, so qcom-common's own files need no patch.
  - Every `msm*` family counts as legacy: GLES only (freedreno, ES 3.1 on the Adreno 430), no Vulkan, `msm_drm_quirks`.
- **64-bit only** (`core_64_bit_only.mk`).
- **Kernel:** prebuilt (`TARGET_PREBUILT_KERNEL`). It is this repo's 6.12 build with [tools/linux/android.config](../tools/linux/android.config) merged.
  - `setup-tree.sh` stages it as `device/microsoft/cityman-kernel`, with every module except the test and probe modules (`tools/phone/kmod`) and the wrong IMU driver.
  - `chg_icl`, which writes the charger's input limit, is never on Android.
  - [modules.load](../android/device/microsoft/cityman/modules.load) lists what `init.cityman.rc` loads; `modprobe` resolves the rest.
- **Firmware:**
  - Adreno microcode: linux-firmware (`linux_firmware_qcom-a420`).
  - Wi-Fi: linux-firmware's `firmware-6.bin` / `board-2.bin`, plus W10M's `bdwlan30.bin` as `board.bin`.
  - BT: W10M's `rampatch`/`nvm` under their Linux names.
  - The W10M files go into a local `vendor/microsoft/cityman` that `setup-tree.sh` writes and git never sees.
- **Partitions:**
  - `super` (6 GiB): `system`, `system_ext`, `product`, `vendor`, all erofs.
  - `metadata` (ext4), `misc`, and `userdata` (f2fs, not encrypted for bring-up: mainline has no `dm-default-key`, the SoC no inline crypto).
  - The SD card is adoptable storage (`voldmanaged=…,encryptable=userdata`).
- **Boot:** no boot partition. UEFI, then systemd-boot on EFIESP, then a loader entry on the XBOOTLDR partition with `vmlinuz.efi`, `ramdisk.img` and the DTB (#29).
  - For the first tests, the Linux shell `kexec`s the Android kernel and ramdisk instead (`CONFIG_KEXEC`, kexec-tools in the Alpine chroot), so nothing in EFIESP or the UEFI variables changes.
- **Bring-up aids:** SELinux permissive; adb on from the first boot; `panic=5`.
  - The kernel log is copied to `/metadata/cityman/kmsg.txt` (and the previous boot's to `kmsg-prev.txt`), because RAM does not survive a reset on this phone.

## First boot: kexec from the Linux shell

Until XBOOTLDR boots it (#29), Android starts by kexec from the Linux shell (kernel #92 or later,
`CONFIG_KEXEC`; #93 or later keeps the EFI framebuffer for it, patch 0041). Every step is RAM-only
apart from the partitions and `super`. A bad boot comes back on its own: Android's kernel feeds
the PMIC watchdog only for `watchdog.open_timeout` (300 s by default), and the reset boots the
Linux shell (the boot menu's default).

Once, after a W10M boot check (the owner picks Windows Loader: W10M starts, keeps its data, charges):

| Step | Command |
|---|---|
| Fresh boot, session-up only (no display-up/gpu-up: #25) | `bash tools/session-up.sh` |
| Tools chroot | `push.py tools/phone/alt.sh tools/phone/android-parts.sh tools/phone/kexec-android.sh vendor/alpine-tools/alpine-tools-arm64.tar.gz /tmp/t`, then unpack the tarball into `/tmp/alt` |
| Partitions (pretend, then write) | `sh /tmp/t/android-parts.sh`, then `MODE=write sh /tmp/t/android-parts.sh` |
| `super` (6 GiB raw, hashed both ends and read back) | `.venv/Scripts/python tools/write_block.py super '\\wsl.localhost\relumia-build\home\builder\android-boot\super.img'` |

Each boot:

| Step | Command |
|---|---|
| Fresh boot, session-up only | `bash tools/session-up.sh` |
| Kernel, ramdisk, command line | `push.py out/android-kernel/Image out/android-boot/xbootldr/cityman/android/ramdisk.img out/android-boot/cmdline.txt /tmp/alt/android` |
| Check and load | `sh /tmp/t/kexec-android.sh load` |
| Jump (desk camera running: `out/cam-seq.py`) | `sh /tmp/t/kexec-android.sh go` (`OPEN_TIMEOUT=0` to keep it running) |
| adb | `vendor/platform-tools/adb.exe -s cityman950xl …` (never bare: the Lumia 830 used Google's USB IDs too) |
| After a reset | `bash tools/session-up.sh`, then `sh /tmp/t/android-log.sh` (push it first) and `pull.py /tmp/android-kmsg.txt out/android-logs/`: Android's kernel log from early-init on, up to ~5 s before the reset (ext4's commit interval), off `metadata` |

### Debugging a boot that resets: logwrap

A failed Android boot ends in a reset, and RAM does not survive it. Android's kernel log can still
come back through xbootldr: `tools/lineage/logwrap/logwrap.c` runs as `rdinit=/cityman/init`, keeps
Android's `/init` as PID 1, and copies the kernel log into free space in xbootldr every 0.25 s.

| Step | Command |
|---|---|
| Compile logwrap (static arm64) | the `docker run` line at the top of `logwrap.c`, giving `out/logwrap` |
| Ramdisk + command line | `MSYS_NO_PATHCONV=1 wsl.exe -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/logwrap/make-ramdisk.sh`, then copy `~/android-boot/logwrap/*` to `out/android-boot/logwrap/` |
| Clear the log area | `push.py tools/phone/logwrap-read.sh /tmp/t`, then `sh /tmp/t/logwrap-read.sh clear` |
| Boot | push `out/android-boot/logwrap/ramdisk.img` and `cmdline.txt` to `/tmp/alt/android` instead of the usual ones, then `kexec-android.sh load` and `go` |
| After the reset | session-up, push the tools again, `sh /tmp/t/logwrap-read.sh`, then `pull.py out/android-logs/logwrap.tar /tmp/android-logwrap.txt` |

The log stops when init's reboot kills the logger: the error lines come before that, because init's
reboot takes seconds. Wrappers that ran Android's init as a child, or left mounts behind, made init
fail in ways of their own (17 Dec, `docs/log.md`).

## Status

- 17 Dec: sync done; `lunch` resolves the device (msm8994 family, legacy, Mesa, drm_hwcomposer, AIDL
  health, 6 GiB super). The first analysis (`m nothing`) failed on two missing repos
  (`external/libdisplay-info-upstream`, `prebuilts/mesa-build-dep`), now in the local manifest.
- 17 Dec 00:36–01:03: the second analysis swapped at the 16 GB cap (`soong_build` 16.5 GB resident +
  20 GB swap) and was stopped. With the trees left out, missing dependencies allowed and a 22 GB cap,
  `m nothing` passed: **build completed successfully (05:29)**.
- The kernel config now merges LineageOS's own fragments
  (`kernel/mainline/configs/fragments/common.config` and the arm64 conditionals): EROFS, F2FS,
  dm-verity/crypt/snapshot, zram, loop, memcg v1, cpusets, `BOOT_CONFIG`, the LSM order SELinux needs.
  The first Android kernel (17 Dec 00:42) had none of the file systems for `super`.
- Shared memory is memfd: 6.12 has no `/dev/ashmem`, and libcutils only picks memfd by itself on vendor
  API level 202604 with the `memfd_class` SELinux capability, so `init.cityman.rc` sets
  `sys.use_memfd true` at early-init.
- adb's serial is a fixed made-up name (`androidboot.serialno=cityman950xl`), so `adb -s` can pin it
  next to the Lumia 830.
- **USB on Android** needs what the Linux shell's initramfs does by hand. The QMP PHY is armed on the
  command line (`phy_qcom_qmp_usb_msm8994.armed=1`). The Type-C lane switch's POL now starts high in
  the DT, the orientation that gives U0 SuperSpeed with the phone's cable; the initramfs ladder tries
  high first too. `sys.usb.controller` is `f9200000.usb`.
- **Watchdogs on Android:** `pm8916_wdt` is loaded at early-init. A PMIC watchdog that is already
  running (armed by the Linux shell before a kexec) is then fed by the kernel until userspace opens
  it, so a kernel hang or panic resets the phone. Android's `watchdogd` feeds `/dev/watchdog`, the
  slow APSS one.
- The Android kernel has no built-in initramfs any more (its ramdisk comes from the loader or kexec),
  and `MISC_FILESYSTEMS`, which EROFS sits behind, is on: the first rebuild still had no EROFS.
- **17 Dec 04:14: the first complete build** (`build completed successfully`; four `-k` runs in all,
  01:44–04:14, each fixing what the previous one showed):
  - `super.img` 1.28 GB sparse (6 GiB raw), with erofs `system` 606 MB, `system_ext` 260 MB,
    `product` 352 MB and `vendor` 59 MB. `vendor` holds the 37 modules with `modules.dep`, Mesa's
    EGL/GLES (freedreno), the firmware and `init.cityman.rc`.
  - `ramdisk.img` 1.8 MB, with `fstab.cityman` at `/system/etc`, one of first-stage init's
    early-boot paths.
  - No recovery ramdisk yet.
  - `make-boot-files.sh` puts everything into `~/android-boot` in the distro: the raw `super.img`
    (sha `9862d08b…`, 1.2 GB on disk), the XBOOTLDR files and the loader entry.
- **17 Dec 04:4x: kernel #95** (ANDROID=1): `pm8916_wdt` built in, since Android's first stage
  has no `/vendor` to load it from and a kexec hands over an armed PMIC watchdog. It also has the
  ARMv8 crypto options and patch 0041 (the EFI screen_info table survives kexec, so a kexec'd
  kernel has efifb). `modules.load` and `init.cityman.rc` no longer load it, and
  `build-day1-efi.sh` now collects only the modules in `modules.order` (a driver that went
  built-in left its old `.ko` behind).
- **17 Dec 04:54: rebuilt with kernel #95** (`setup-tree.sh`, then `build-limited.sh`: 8:21, no
  Soong re-analysis). `vendor` has 36 modules and no `pm8916_wdt.ko`; `super.img` raw sha
  `c3541921…`. The swap file went away at the end as planned (ext4 back to 240 GB); D: 18 GB free.
- **17 Dec 05:09:** build 6 (the PHY armed from `init.cityman.rc`, #32): 8:13. D: went 18 → 16 GB
  free; each build grows the vhdx by 2–3 GB, partly through the new swap file's fresh blocks. Incremental builds
  now run with `SWAP_GB=0` (no swap file; Soong's analysis does not re-run for device-file changes).
- **17 Dec 05:14:** builds 7–8 (`SWAP_GB=0`, 1:30 each, D: held at 16 GB). Build 7 missed the
  early-init log change: `setup-tree.sh` synced with `rsync -a`, which kept the repo file's mtime
  (03:01), older than build 6's copy (03:08), so ninja skipped it. It now syncs by content
  without times. `super.img` raw sha `bddb3311…`, with the PHY armed and the kernel log copied
  from early-init.
- **17 Dec 05:35: kernel #96** (`SWAP`, `TMPFS_XATTR`, `TMPFS_POSIX_ACL`; it matches Android's
  `android-base.config` for 6.12 apart from Android-common-only features and the Clang symbols),
  build 9. `super.img` raw `61cbc3cd…`. This is the set for the first boot.
- **Disk:** D: had 38 GB free when the first full build started (17 Dec 01:2x). The distro's vhdx
  (272 GB) holds about 92 GB that ext4 no longer uses, left by the 830's deleted tree; ext4 reuses
  it, but Windows does not get it back without compacting the vhdx. `build-limited.sh` now stops the
  build when D: drops under 15 GB. ccache is off by default (`USE_CCACHE=1` turns it on): turning
  it on or off changes every compile command, so the next build redoes ~150,000 actions (17 Dec).
