# Building LineageOS 24.0 for the Lumia 950 XL (#8)

Why 24.0, and on which device trees: [lineageos-version.md](lineageos-version.md). The partitions it
runs from: [android-partitions.md](android-partitions.md). Started 17 Dec 2026.

## The build machine

- **WSL2 distro `relumia-build`** (Ubuntu 22.04, disk `D:\relumia-build\wsl\ext4.vhdx`, user
  `builder`).
  - It was made for the Lumia 830's LineageOS 21. The owner dropped Android on the 830 (17 Dec), and
    that tree (195 GB) and its ccache were deleted.
  - The distro and `D:\relumia-build\` stay: the 830's W10M scripts still run in it.
- **Sources:** `/home/builder/cityman-24.0`. Shallow `repo` checkout of `lineage-24.0` plus the local
  manifest [tools/lineage/local_manifests/cityman.xml](../tools/lineage/local_manifests/cityman.xml).
  - The local manifest adds the mainline device projects, i.e. everything the `lineage.dependencies` of
    `device/mainline/{common,qcom-common,generic}` pull in, recursively.
  - 134 GB checked out (17 Dec).
- **Memory:** the build runs inside a cgroup (16 GB by default) with a 32 GB swap file. A loop drops the
  page cache whenever the VM grows past its start plus the limit plus 3 GB, so the VM gives the memory
  back to Windows. The 830's builds in this distro showed (8–10 Dec) that a cgroup alone is not enough.

| Step | Command (Git Bash, repo root) |
|---|---|
| Fetch, or catch up | `MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/sync.sh` |
| How far the fetch is | `… -u builder -- bash …/tools/lineage/progress.sh` |
| The Android kernel | `ANDROID=1 bash tools/linux/docker-build.sh` (own volume `relumia-950xl-kbuild-android`, output `out/android-kernel/`) |
| Device tree, SoC, kernel, firmware into the tree | `… -u builder -- bash …/tools/lineage/setup-tree.sh` |
| Build | `MEM_GB=16 WSLENV=MEM_GB MSYS_NO_PATHCONV=1 wsl -d relumia-build -u root -- bash …/tools/lineage/build-limited.sh [goal]` |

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

## Status

- 17 Dec: sync done; `lunch` resolves the device (msm8994 family, legacy, Mesa, drm_hwcomposer, AIDL
  health, 6 GiB super). The first analysis (`m nothing`) failed on two missing repos
  (`external/libdisplay-info-upstream`, `prebuilts/mesa-build-dep`), now in the local manifest.
