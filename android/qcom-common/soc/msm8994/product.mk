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

# Media: Qualcomm Venus hardware video decode/encode via v4l2_codec2 (#42)
ifeq ($(TARGET_MEDIA_C2_HAL),v4l2_codec2)
PRODUCT_COPY_FILES += \
    $(MAINLINE_QCOM_COMMON_SOC_PATH)/media/media_codecs_c2.xml:$(TARGET_COPY_OUT_VENDOR)/etc/media_codecs_c2.xml

PRODUCT_VENDOR_PROPERTIES += \
    ro.vendor.v4l2_codec2.decoder.supported.h264=true \
    ro.vendor.v4l2_codec2.decoder.supported.hevc=true \
    ro.vendor.v4l2_codec2.decoder.supported.vp8=true \
    ro.vendor.v4l2_codec2.encoder.supported.h264=true \
    ro.vendor.v4l2_codec2.encoder.supported.vp8=true \
    ro.vendor.v4l2_codec2.decode_concurrent_instances=8 \
    ro.vendor.v4l2_codec2.encode_concurrent_instances=8 \
    debug.stagefright.c2-poolmask=0x1f50000

TARGET_V4L2_CODEC2_USE_EXAMPLE_CONFIGURATION := false
endif # TARGET_MEDIA_C2_HAL
