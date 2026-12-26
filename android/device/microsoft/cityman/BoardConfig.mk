#
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#

DEVICE_PATH := device/microsoft/cityman

include device/mainline/qcom-common/BoardConfigMainlineQcomCommon.mk

AB_OTA_UPDATER := false

# Boot: no boot partition. UEFI -> systemd-boot on EFIESP -> a loader entry on the XBOOTLDR
# partition with the kernel, ramdisk.img and the DTB (docs/android-partitions.md, #29).
# boot.img is still built, only as a container for the build's own checks.
TARGET_NO_BOOTLOADER := true
TARGET_PREBUILT_KERNEL := device/microsoft/cityman-kernel/Image
BOARD_KERNEL_IMAGE_NAME := Image
BOARD_RAMDISK_USE_LZ4 := true

# What the kernel command line needs on this board, on top of the mainline-common set:
# no ACPI (the DT describes the board), clocks/power domains the firmware left on stay on, and a
# reboot 5 s after a panic (no serial console, and RAM does not survive a reset here). The adb
# serial is a fixed made-up name (not the phone's), so `adb -s cityman950xl` can pin it next to the
# Lumia 830, which also uses Google's USB IDs when it runs Android. The USB3 QMP PHY (patch 0502)
# holds its init until armed: init.cityman.rc arms it in early-init, as the Linux shell's
# initramfs does a few seconds into the boot. Armed from this command line instead, the PHY
# started at ~0.9 s and the phone hung (17 Dec, #32). The Type-C lane switch's orientation (POL)
# is set by the DT. tools/lineage/make-boot-files.sh
# writes this command line into the systemd-boot entry. watchdog.open_timeout (#46): the kernel feeds
# a watchdog it finds running (the PMIC one, armed by the Linux shell's initramfs before the jump;
# the APSS one) for at most 180 s unless userspace opens it first (cityman-wdfeed at post-fs,
# watchdogd), so a boot that hangs before then resets the phone.
BOARD_KERNEL_CMDLINE := \
    $(MAINLINE_COMMON_ANDROIDBOOT_PARAMS) \
    $(MAINLINE_COMMON_KERNEL_PARAMS) \
    $(MAINLINE_QCOM_SOC_ANDROIDBOOT_PARAMS) \
    $(MAINLINE_QCOM_SOC_KERNEL_PARAMS) \
    androidboot.hardware=cityman \
    androidboot.serialno=cityman950xl \
    androidboot.verifiedbootstate=orange \
    androidboot.selinux=permissive \
    acpi=off \
    audit=0 \
    panic=5 \
    watchdog.open_timeout=180 \
    console=tty0 \
    fbcon=font:TER16x32

# Kernel modules: everything our kernel build makes as a module goes to /vendor/lib/modules;
# init.cityman.rc loads them with modprobe (dependencies from depmod)
BOARD_VENDOR_KERNEL_MODULES := $(wildcard device/microsoft/cityman-kernel/modules/*.ko)
BOARD_VENDOR_KERNEL_MODULES_LOAD := $(strip $(shell cat $(DEVICE_PATH)/modules.load))
BOARD_KERNEL_MODULES_LOAD_ALLOW_MISSING := true
TARGET_AUTO_COLLECT_KERNEL_MODULE_DEPS := true

# Partitions (eMMC, 512-byte sectors). super holds the dynamic partitions.
BOARD_FLASH_BLOCK_SIZE := 131072
BOARD_SUPER_PARTITION_SIZE := 6442450944
BOARD_SUPER_PARTITION_GROUPS := cityman_dynamic_partitions
BOARD_CITYMAN_DYNAMIC_PARTITIONS_SIZE := 6438256640
BOARD_CITYMAN_DYNAMIC_PARTITIONS_PARTITION_LIST := system system_ext product vendor
BOARD_BUILD_SUPER_IMAGE_BY_DEFAULT := true
BOARD_USES_METADATA_PARTITION := true

BOARD_SYSTEMIMAGE_FILE_SYSTEM_TYPE := erofs
BOARD_SYSTEM_EXTIMAGE_FILE_SYSTEM_TYPE := erofs
BOARD_PRODUCTIMAGE_FILE_SYSTEM_TYPE := erofs
BOARD_VENDORIMAGE_FILE_SYSTEM_TYPE := erofs
TARGET_COPY_OUT_SYSTEM_EXT := system_ext
TARGET_COPY_OUT_PRODUCT := product
TARGET_COPY_OUT_VENDOR := vendor

BOARD_USERDATAIMAGE_FILE_SYSTEM_TYPE := f2fs
TARGET_USERIMAGES_USE_F2FS := true
TARGET_USERIMAGES_USE_EXT4 := true

# Recovery: a second loader entry (kernel + recovery ramdisk), not a partition
TARGET_RECOVERY_FSTAB := $(DEVICE_PATH)/fstab/fstab.cityman
TARGET_RECOVERY_PIXEL_FORMAT := RGBX_8888
TARGET_RECOVERY_DENSITY := xxxhdpi

# Triple-buffered client target for SurfaceFlinger (avoids double-buffer stalls when client
# composition is used)
NUM_FRAMEBUFFER_SURFACE_BUFFERS := 3

TARGET_VENDOR_PROP += $(DEVICE_PATH)/properties/vendor.prop

BOARD_VENDOR_SEPOLICY_DIRS += \
    $(DEVICE_PATH)/sepolicy/vendor

# Optional Lineage METRO boot animation staged by tools/lineage/setup-tree.sh from ../metro-reborn
ifneq ($(wildcard vendor/microsoft/cityman-metro/bootanimation.zip),)
TARGET_BOOTANIMATION := vendor/microsoft/cityman-metro/bootanimation.zip
endif
