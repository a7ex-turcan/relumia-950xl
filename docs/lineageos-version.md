# Which LineageOS for the Lumia 950 XL: the decision (#22)

Written 16 Dec 2026. **LineageOS 24.0 (Android 17), on LineageOS's own mainline Qualcomm common
tree (`device/mainline/qcom-common`), with a new `msm8994` SoC family.** Fallback: LineageOS 23.2
(Android 16 QPR2), which has the same tree. Nothing was synced or built yet. The source facts were read
from GitHub on 16 Dec 2026; facts about the phone are marked *Live*.

## The phone, as it constrains the choice

- **64-bit**: MSM8994 v2.1 (*Live*, SMEM socinfo), 4 × A53 + 4 × A57, arm64 kernel and userspace.
- **3 GB of RAM**. **32 GB of eMMC**, which also holds Windows 10 Mobile. Android goes on the eMMC; the SD
  card is only for adoptable storage (owner's decision).
- **Mainline kernel 6.12** (ours), with what Android needs from the hardware working, all *Live*:
  - display (msm DRM, dual DSI, command mode);
  - **GPU: Adreno 430 under Mesa freedreno, OpenGL ES 3.1 with Mesa 24.2.8**, clocked 27–628 MHz;
  - both SMMUs, s2idle, Wi-Fi, Bluetooth, touch, sensors, battery telemetry, NFC, vibration.
- **No Vulkan, ever:** Mesa's Vulkan driver for Adreno (turnip) starts at a6xx; the Adreno 430 is a4xx.
  So the Android version must run with OpenGL ES only.

## What exists for Android on mainline Qualcomm

**LineageOS's own mainline trees**, all with branches `lineage-22.2`, `23.0`, `23.1`, `23.2` and
`24.0`. Default is `lineage-24.0`, with commits into Dec 2026:

| Repository | What it is |
|---|---|
| `android_device_mainline_common` | The common tree for any mainline device |
| `android_device_mainline_qcom-common` | The common tree for mainline Qualcomm devices |
| `android_kernel_mainline_configs` | The GKI defconfig plus Android's base fragments (`android-base-pre`, `android-base-conditional`) |
| `android_hardware_mainline_qcom`, `android_hardware_mainline_common`, `android_vendor_mainline`, `android_external_linux-firmware-mainline` | The HALs, the vendor side and the firmware packages |

Devices on it are all Xiaomi so far: `mi89xx-mainline`, `mi7150-mainline`, `mi710-mainline`,
`pyxis_mainline`. SoC families in `qcom-common/soc/` on 24.0: msm8916, msm8937, msm8953, msm8956, msm8998,
sdm670, sm7150, sm7750, sm8550, sm8750. **No msm8994.**

**Graphics on that tree:**

- `BOARD_MESA3D_GALLIUM_DRIVERS += freedreno`, built by LineageOS's Mesa (`android_external_mesa`).
- minigbm (`TARGET_MINIGBM_PLATFORM := msm`) and drm_hwcomposer, from `android_external_minigbm-upstream` and `android_external_drm_hwcomposer-upstream`.
- **Every `msm*` SoC family is "legacy"** (`optional/options.mk`: `TARGET_QCOM_SOC_FAMILY_IS_LEGACY`). For those:
  - no Vulkan driver, no `TARGET_USES_VULKAN`: GLES only;
  - `msm_drm_quirks`;
  - the legacy sensors HAL.
- msm8916, whose Adreno 306 is even older than ours (a3xx), is one of them. So a GPU without Vulkan is a case this tree already handles on its newest branch.
- msm8916's product makefile already packages `linux_firmware_qcom-a420`, the microcode our Adreno 430 loads (`a420_pm4.fw`, `a420_pfp.fw`).

**Mesa in LineageOS** (`android_external_mesa`, `VERSION` per branch):

| Branch | Mesa |
|---|---|
| lineage-21.0 | none (the branch does not exist) |
| lineage-22.2 | 24.3.4 |
| lineage-23.0 | 25.2.3 |
| lineage-23.2 | 25.3.3 |
| lineage-24.0 | 26.2.3 |

**The Lumia trees (Mainline4Lumia)** are older and stalled:
- `android_device_linux_mainline-common`: `lineage-21` only, last commit Oct 2024.
- `android_device_msft_talkman` (Lumia 950, the 950 XL's sibling): its `lineage-22.2` branch is one initial commit, on a 5.15 GKI kernel with `video=efifb` (no GPU).

The Lumia 830 project (`../relumia`) chose LineageOS 21 because its phone is 32-bit. That reason does not
apply here.

## The decision, and why

1. **LineageOS 24.0 (Android 17).**
   - It is where the mainline Qualcomm work is now.
   - It has the legacy (no-Vulkan) path for exactly our kind of GPU.
   - It has the newest Mesa: a4xx freedreno is in all of them, and ours ran on 24.2.8.
   - The device would be `device/microsoft/cityman` inheriting `device/mainline/qcom-common`, plus `soc/msm8994`:
     - `options.mk`: `msm8994` → family `msm8994`, so it is legacy;
     - `board.mk`: arm64, with 32-bit apps as msm8916 does;
     - `product.mk`: a420 firmware, rmtfs, our init.
   - That SoC family could later go upstream to LineageOS.
2. **Fallback: LineageOS 23.2 (Android 16 QPR2).** Same trees, same legacy switch. Use it if 24.0's
   Android 17 needs something our kernel or GPU cannot give.
3. **Not 21 or 22.2:**
   - 21 has no LineageOS Mesa and no official mainline tree (only Mainline4Lumia's, stalled since 2024).
   - 22.2 is the first branch of the official trees, without the legacy switch's later work.

## What 24.0 needs from our kernel

- **Done (16 Dec, kernel #88):** `tools/linux/android.config` comes from AOSP's `kernel/configs`
  `c/android-6.12/android-base.config` (Android 17), plus LineageOS's fragments
  (`kernel/mainline/configs/fragments/android-base-pre/common.config`). It covers binder/binderfs,
  SELinux, audit, BPF, cgroups, netfilter, xfrm, fs-verity/fscrypt, dm-verity, FUSE, PSI and the rest.
  - It is built with `ANDROID=1 bash tools/linux/docker-build.sh`.
  - LineageOS's `utilities/validate_kernel_config.py` finds **no mismatch** and one missing option:
    `NETFILTER_XTABLES_LEGACY`, which 6.12 does not have.
  - Left out:
    - the Android-common-kernel-only `CPU_FREQ_TIMES`, `DM_DEFAULT_KEY`, `UID_SYS_STATS`, `QUOTA2`;
    - `ASHMEM` (memfd instead);
    - the clang markers: we build with GCC.
  - Kept on for the bring-up, though Android wants them off: `DEVMEM`, `SYSVIPC`, `FHANDLE`, `FW_CACHE`.
- **That kernel is 6.64 MB, more than `EFIESP` holds** next to Windows' files (#29). Android's kernel and
  ramdisk go on an XBOOTLDR partition that systemd-boot reads; the default bring-up kernel stays
  without `android.config`.
- The network BPF loader: Android 16/17 refuse 32-bit kernels and 32-bit userspace on new kernels
  (see `../relumia/docs/lineageos-version.md`). We are 64-bit on 64-bit, so we are not affected. To be
  confirmed by reading the 24.0 loader once synced.
- SELinux starts permissive, as the common tree does (`androidboot.selinux=permissive`).
- `CONFIG_STATIC_USERMODEHELPER=y`: Android runs no kernel usermode helpers. Our Linux initramfs
  uses none (no hotplug helper, no mdev), so it still works with this kernel.

## The cost, and what blocks #8

**Disk:**
- The 830's LineageOS 21 sync was 118 GB of shallow sources (147 GB of distro disk), plus 70 GB of `out/` (`../relumia/docs/build-lineage.md`). Plan for about **250 GB** for 24.0.
- This PC has **40.9 GB free on D: and 69.4 GB on C:** (16 Dec 2026, 23:05). **#8 cannot start until the owner frees space or adds a disk.** The 830 project's synced tree and distro (`relumia-build`) are theirs: never touched.

**RAM:** the 830 build needed a memory-limited cgroup (24 GB, plus swap) inside WSL's 30 GB. The same
approach in our own distro, one heavy build at a time.

**On the phone:** a `super` of about 4–6 GB plus userdata on the eMMC, without touching `EFIESP`'s
recovery path or Windows 10 Mobile's boot. The layout is #8's first design step.
