#
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#

# Graphics: Adreno 430 (a4xx); freedreno gives GLES 3.1, no Vulkan
PRODUCT_PACKAGES += \
    linux_firmware_qcom-a420

ifeq ($(TARGET_GRAPHICS),mesa)
PRODUCT_VENDOR_PROPERTIES += \
    ro.opengles.version=196609
endif
