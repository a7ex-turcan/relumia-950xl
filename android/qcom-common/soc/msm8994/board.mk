#
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# Qualcomm Snapdragon 810 (msm8994) and 808 (msm8992): 4x Cortex-A57 + 4x Cortex-A53, Adreno 430/418.
# Added to device/mainline/qcom-common/soc/ by tools/lineage/setup-tree.sh (not upstream).

ifneq ($(TARGET_SUPPORTS_64_BIT_APPS),true)
TARGET_ARCH := arm
TARGET_ARCH_VARIANT := armv8-a
TARGET_CPU_ABI := armeabi-v7a
TARGET_CPU_ABI2 := armeabi
TARGET_CPU_VARIANT := cortex-a53
else # TARGET_SUPPORTS_64_BIT_APPS
TARGET_ARCH := arm64
TARGET_ARCH_VARIANT := armv8-a
TARGET_CPU_ABI := arm64-v8a
TARGET_CPU_ABI2 :=
TARGET_CPU_VARIANT := cortex-a53

ifneq ($(TARGET_SUPPORTS_32_BIT_APPS),false)
TARGET_2ND_ARCH := arm
TARGET_2ND_ARCH_VARIANT := armv8-a
TARGET_2ND_CPU_ABI := armeabi-v7a
TARGET_2ND_CPU_ABI2 := armeabi
TARGET_2ND_CPU_VARIANT := cortex-a53
endif # !TARGET_SUPPORTS_32_BIT_APPS
endif # TARGET_SUPPORTS_64_BIT_APPS

# by-name links for the eMMC (sdhc1)
MAINLINE_QCOM_SOC_ANDROIDBOOT_PARAMS := \
    androidboot.boot_devices=soc@0/f9824900.mmc

MAINLINE_QCOM_SOC_KERNEL_PARAMS := \
    clk_ignore_unused \
    pd_ignore_unused

BOARD_FLASH_BLOCK_SIZE := 131072
