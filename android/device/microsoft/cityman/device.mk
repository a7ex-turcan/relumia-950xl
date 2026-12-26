#
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# Microsoft Lumia 950 XL (cityman), Qualcomm MSM8994, on a mainline 6.12 kernel (#8).
# The kernel comes prebuilt from this repo's Docker build (tools/lineage/stage-kernel.sh).

DEVICE_PATH := device/microsoft/cityman

# SoC: qcom-common has no msm8994 family upstream; tools/lineage/setup-tree.sh adds soc/msm8994
TARGET_QCOM_SOC := msm8994
TARGET_QCOM_SOC_FAMILY := msm8994

# Power HAL: our own (power/), not device/mainline's example APEX, which answers every call and
# does nothing. Set before the inherit, whose options.mk only fills in what is unset
TARGET_POWER_HAL := cityman

# Hardware video decode/encode via Qualcomm Venus V4L2 M2M (#42)
TARGET_MEDIA_C2_HAL := v4l2_codec2
TARGET_V4L2_CODEC2_USE_EXAMPLE_CONFIGURATION := false

$(call inherit-product, device/mainline/qcom-common/mainline_qcom-common.mk)

# Display: 1440x2560, 5.7" (515 ppi)
# Native 1440x2560 by default; drm_hwcomposer exposes 1080x1920 as a scaled display mode
# (vendor.hwc.drm.scaled_modes=1080x1920), unlocking Settings -> Display -> Screen resolution
# to switch live between 1440x2560 and 1080x1920 with hardware plane scaling and no reboot.
# displayconfig/default.xml maps 1080x1920 -> 420 dpi and 1440x2560 -> 560 dpi so UI elements
# keep the exact same physical size when switching resolutions.
PRODUCT_COPY_FILES += \
    $(DEVICE_PATH)/displayconfig/default.xml:$(TARGET_COPY_OUT_VENDOR)/etc/displayconfig/default.xml
PRODUCT_AAPT_CONFIG := normal
PRODUCT_AAPT_PREF_CONFIG := xxxhdpi
TARGET_SCREEN_HEIGHT := 2560
TARGET_SCREEN_WIDTH := 1440
$(call inherit-product, frameworks/native/build/phone-xhdpi-2048-dalvik-heap.mk)

# Always-on display (#49, docs/aod.md), tap-to-wake, and proximity pocket guard:
PRODUCT_PACKAGES += \
    CitymanFrameworksOverlay \
    CitymanLineageOverlay \
    CitymanSystemUIOverlay

# Touch key layout (tap-to-wake KEY_WAKEUP -> WAKEUP, kernel patch 0204)
PRODUCT_COPY_FILES += \
    $(DEVICE_PATH)/keylayout/Synaptics_S3708AR.kl:$(TARGET_COPY_OUT_VENDOR)/usr/keylayout/Synaptics_S3708AR.kl

# Pre-forked Zygote app pool for faster cold app launches (overrides runtime_libart.mk ?=false)
PRODUCT_SYSTEM_PROPERTIES += \
    dalvik.vm.usap_pool_enabled=true

# s2idle works on this kernel (Live, 16 Dec)
TARGET_SUPPORTS_SUSPEND := true

# Storage: internal emulated storage; the SD card is adoptable (owner's decision, fstab)
$(call inherit-product, $(SRC_TARGET_DIR)/product/emulated_storage.mk)

# Init, fstab
PRODUCT_PACKAGES += \
    cityman-audio.sh \
    cityman-chg-watch \
    cityman-chg-watch.sh \
    cityman-dp.sh \
    cityman-modem.sh \
    cityman-prof.sh \
    cityman-root.sh \
    cityman-usb-heal \
    cityman-usb-heal.sh \
    cityman-wlan.sh \
    cityman-btaddr \
    cityman-wdfeed \
    cityman-rmtfs \
    cityman-qmi-peek \
    fstab.cityman \
    fstab.cityman.ramdisk \
    init.cityman.rc \
    init.recovery.cityman.rc \
    ueventd.cityman.rc \
    zram.rc

PRODUCT_PACKAGES += \
    vndservicemanager

# The CPUs at a touch and while an app starts (#9): power/Power.h
PRODUCT_PACKAGES += \
    android.hardware.power-service.cityman

# Rear 20 MP Sony IMX230 (#16) + Hill triple-LED flash/torch (#17) + 1080p/720p stereo-HAAC profiles
PRODUCT_PACKAGES += \
    android.hardware.camera.provider-service.cityman \
    android.hardware.camera.flash.cityman.xml \
    media_profiles_cityman.xml
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.camera.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.camera.xml

# Hardware GPS/GNSS (#18): AIDL IGnss V3 HAL over QMI_LOC v2 (AF_QIPCRTR service 16)
PRODUCT_PACKAGES += \
    android.hardware.gnss-service.cityman
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.location.gps.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.location.gps.xml

# Cellular/RIL Stage 3 (#18): AIDL IRadio V4 HAL (Config/Modem/Sim/Network/Data/Voice/Messaging)
# via libminradio + /dev/wwan0qmi0 (opt-in via persist.debug.cityman.modem=1, 0% idle CPU when 0)
PRODUCT_PACKAGES += \
    android.hardware.radio-service.cityman \
    cityman-ipa-init
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.telephony.data.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.telephony.data.xml \
    frameworks/native/data/etc/android.hardware.telephony.calling.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.telephony.calling.xml \
    frameworks/native/data/etc/android.hardware.telephony.messaging.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.telephony.messaging.xml

# Windows Hello 850 nm NIR Iris Biometric HAL: AIDL IFace V5 backed by Siiri (0x0861) + eye-safe PMI8994 IR LED
PRODUCT_PACKAGES += \
    android.hardware.biometrics.face-service.cityman
PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.biometrics.face.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.biometrics.face.xml

# NFC (#15): NXP's pn8x HAL for the PN547 behind an AIDL service (nfc/Nfc.h), on /dev/pn54x
# (the pn54x_i2c module); reader mode, host card emulation and MIFARE Classic
PRODUCT_PACKAGES += \
    android.hardware.nfc-service.cityman \
    android.hardware.nfc.prebuilt.xml \
    android.hardware.nfc.hce.prebuilt.xml \
    com.nxp.mifare.prebuilt.xml \
    libnfc-nci.conf.cityman \
    libnfc-nxp.conf.cityman

# Audio (#14): cityman-audio.sh boots the ADSP, loads SLIMbus + WCD9330 + TAS2553 + snd-soc-msm8994,
# and sets safe mixer defaults. The UCM2 profile below gives the mainline audio HAL native routing
# for Speaker (TAS2553 on hw:0,0), Earpiece and 3.5 mm Headphones (WCD9330 on hw:0,1), and internal
# HAAC DMICs / 3.5 mm Headset Mic (WCD9330 on hw:0,0 capture), while keeping TAS2553 gain capped at 8.
# mixer.init stays false as a safety net so generic mixer init can never raise TAS2553 gain to +24 dB.
PRODUCT_PACKAGES += \
    tinymix.vendor

PRODUCT_COPY_FILES += \
    $(DEVICE_PATH)/ucm2/Lumia_950_XL.conf:$(TARGET_COPY_OUT_VENDOR)/etc/alsa/ucm2/conf.d/Lumia_950_XL/Lumia_950_XL.conf \
    $(DEVICE_PATH)/ucm2/HiFi.conf:$(TARGET_COPY_OUT_VENDOR)/etc/alsa/ucm2/conf.d/Lumia_950_XL/HiFi.conf \
    $(DEVICE_PATH)/ucm2/VoiceCall.conf:$(TARGET_COPY_OUT_VENDOR)/etc/alsa/ucm2/conf.d/Lumia_950_XL/VoiceCall.conf

PRODUCT_VENDOR_PROPERTIES += \
    vendor.audio.mainline.mixer.init=false \
    vendor.audio.mainline.latency_ms=40

# Sensors on IIO (Live, #13): accelerometer and gyroscope (ICM-20x4x), magnetometer,
# barometer, light and proximity
PRODUCT_PACKAGES += \
    android.hardware.sensor.accelerometer.prebuilt.xml \
    android.hardware.sensor.barometer.prebuilt.xml \
    android.hardware.sensor.compass.prebuilt.xml \
    android.hardware.sensor.gyroscope.prebuilt.xml \
    android.hardware.sensor.light.prebuilt.xml \
    android.hardware.sensor.proximity.prebuilt.xml

# The mainline Sensors HAL (TARGET_SENSORS_HAL ?= mainline) finds them through IIO; its settings:
# IIO backend only, the proximity near level (sensors/sensors.conf). It waits for all six at
# start (qcom-common asks for 1, up to 30 s): a sensor missing from the framework's first list
# stays missing until a restart.
PRODUCT_COPY_FILES += \
    $(DEVICE_PATH)/sensors/sensors.conf:$(TARGET_COPY_OUT_VENDOR)/etc/sensors/sensors.conf

PRODUCT_VENDOR_PROPERTIES += \
    vendor.sensors.wait_for_sensors=6 \
    vendor.sensors.wait_for_sensors_timeout_ms=10000

PRODUCT_COPY_FILES += \
    frameworks/native/data/etc/android.hardware.touchscreen.multitouch.jazzhand.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.hardware.touchscreen.multitouch.jazzhand.xml \
    frameworks/native/data/etc/android.software.freeform_window_management.xml:$(TARGET_COPY_OUT_VENDOR)/etc/permissions/android.software.freeform_window_management.xml

PRODUCT_VENDOR_PROPERTIES += \
    ro.sf.lcd_density=560

# The kernel is 6.12, older than Android 17's launch kernels
PRODUCT_OTA_ENFORCE_VINTF_KERNEL_REQUIREMENTS := false
TARGET_FOLLOWS_LATEST_SHIPPING_API_LEVEL := true
TARGET_FOLLOWS_LATEST_VINTF_TARGET_LEVEL := true

PRODUCT_SOONG_NAMESPACES += \
    $(DEVICE_PATH)

# Optional Lineage METRO app suite (Launcher, Camera, Keyboard, Clock) staged by setup-tree.sh
-include vendor/microsoft/cityman-metro/cityman-metro.mk

# Dynamic partitions (super): each image gets the size of its contents, not a fixed one
PRODUCT_USE_DYNAMIC_PARTITIONS := true
PRODUCT_USE_DYNAMIC_PARTITION_SIZE := true

# Leave what a phone build never uses out of Soong's analysis. Android 17's soong_build needs about
# 36 GB for the whole tree (17 Dec), more than the WSL VM's 30 GB: tests, automotive, Google's own
# devices and HALs, and Qualcomm's CAF HALs (the mainline trees do not use them). Modules kept here
# that depend on skipped ones need ALLOW_MISSING_DEPENDENCIES=true (tools/lineage/build.sh sets it);
# a namespace that kept files import cannot be skipped (hardware/google/interfaces), so their
# importers go too, and neither can a team module that kept files name (the longest matching
# prefix wins, so a subdirectory can stay). tools/lineage/soong-ns-check.py checks a list before a
# run. The power HAL is default-aidl, not perfmgr. Kept because product modules need them (the first
# builds, 17 Dec): platform_testing/libraries (SystemUI's motion values, Health Connect's
# annotations), hardware/google/pixel (the mainline USB gadget HAL uses its usb library),
# cuttlefish's APEX keys (the non-secure KeyMint, Gatekeeper and StrongBox APEXes are signed with
# them), cts/libs/json (protologtool, which the framework build runs) and packages/services/Car
# (the boot image's combined-removed-dex reads Car's removed APIs)
PRODUCT_SOURCE_ROOT_DIRS += \
    -cts \
    cts/libs/json \
    -platform_testing \
    platform_testing/libraries \
    -system/software_defined_vehicle \
    -device/google \
    device/google/cuttlefish/apex/keys \
    -hardware/google/pixel-sepolicy \
    -hardware/google/camera \
    -hardware/qcom-caf \
    -hardware/qcom/sm7250 \
    -hardware/qcom/sm8150 \
    -hardware/lineage/interfaces/power-libperfmgr \
    -vendor/qcom/opensource

# Firmware and modules that are not open (W10M's Wi-Fi board data, BT): extracted locally,
# never committed (tools/lineage/extract-files.sh)
$(call inherit-product-if-exists, vendor/microsoft/cityman/cityman-vendor.mk)
