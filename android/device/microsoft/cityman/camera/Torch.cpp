/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Lumia 950 XL (cityman) AIDL ICameraProvider V1 (#16, #17): rear 20 MP IMX230 + Hill flash.
 */
#define LOG_TAG "cityman-camera"

#include "Torch.h"
#include "CameraSession.h"
#include "Imx230Camera.h"

#include <aidl/android/hardware/camera/common/Status.h>
#include <aidl/android/hardware/camera/common/TorchModeStatus.h>
#include <aidl/android/hardware/graphics/common/PixelFormat.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <system/camera_metadata.h>
#include <system/graphics.h>

#include <chrono>
#include <thread>

namespace aidl::android::hardware::camera::provider::implementation {

using ::aidl::android::hardware::camera::common::Status;
using ::aidl::android::hardware::camera::common::TorchModeStatus;
using ::aidl::android::hardware::graphics::common::PixelFormat;

namespace {

ndk::ScopedAStatus error(Status s) {
    return ndk::ScopedAStatus::fromServiceSpecificError(static_cast<int32_t>(s));
}

std::vector<uint8_t> characteristics() {
    camera_metadata_t* m = allocate_camera_metadata(128, 8192);
    std::vector<int32_t> keys;
    auto add = [&](uint32_t tag, const void* data, size_t count) {
        if (add_camera_metadata_entry(m, tag, data, count) == 0) {
            keys.push_back(static_cast<int32_t>(tag));
        } else {
            LOG(ERROR) << "metadata tag " << tag << " not added";
        }
    };

    const uint8_t facing = ANDROID_LENS_FACING_BACK;
    add(ANDROID_LENS_FACING, &facing, 1);
    const int32_t orientation = 270;
    add(ANDROID_SENSOR_ORIENTATION, &orientation, 1);
    const uint8_t flash = ANDROID_FLASH_INFO_AVAILABLE_TRUE;
    add(ANDROID_FLASH_INFO_AVAILABLE, &flash, 1);
    const uint8_t level = ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL_EXTERNAL;
    add(ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL, &level, 1);
    const uint8_t caps[] = {ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BACKWARD_COMPATIBLE,
                            ANDROID_REQUEST_AVAILABLE_CAPABILITIES_RAW};
    add(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, caps, std::size(caps));

    // Exact W10M 0AEACA05.dcc (0xFE9C PureView DNG profile) static RAW calibration metadata:
    // 10-bit RGGB sensor unpacked into RAW16 (black=64, white=1023), Standard A (17) & D65 (21).
    const uint8_t cfa = ANDROID_SENSOR_INFO_COLOR_FILTER_ARRANGEMENT_RGGB;
    add(ANDROID_SENSOR_INFO_COLOR_FILTER_ARRANGEMENT, &cfa, 1);
    const int32_t blackLevel[] = {64, 64, 64, 64};
    add(ANDROID_SENSOR_BLACK_LEVEL_PATTERN, blackLevel, 4);
    const int32_t whiteLevel = 1023;
    add(ANDROID_SENSOR_INFO_WHITE_LEVEL, &whiteLevel, 1);
    const uint8_t refIllum1 = ANDROID_SENSOR_REFERENCE_ILLUMINANT1_STANDARD_A;
    const uint8_t refIllum2 = ANDROID_SENSOR_REFERENCE_ILLUMINANT1_D65;
    add(ANDROID_SENSOR_REFERENCE_ILLUMINANT1, &refIllum1, 1);
    add(ANDROID_SENSOR_REFERENCE_ILLUMINANT2, &refIllum2, 1);
    const camera_metadata_rational_t cm1[9] = {
            {13534, 10000}, {-6400, 10000}, {981, 10000},
            {-2048, 10000}, {9491, 10000},  {3123, 10000},
            {791, 10000},   {727, 10000},   {6376, 10000},
    };
    const camera_metadata_rational_t cm2[9] = {
            {10652, 10000}, {-2816, 10000}, {-768, 10000},
            {-4096, 10000}, {12428, 10000}, {1901, 10000},
            {-512, 10000},  {2758, 10000},  {7100, 10000},
    };
    const camera_metadata_rational_t eye[9] = {
            {1, 1}, {0, 1}, {0, 1},
            {0, 1}, {1, 1}, {0, 1},
            {0, 1}, {0, 1}, {1, 1},
    };
    const camera_metadata_rational_t fm1[9] = {
            {6146, 10000},  {3046, 10000},  {451, 10000},
            {1256, 10000},  {10748, 10000}, {-2004, 10000},
            {-2588, 10000}, {-5015, 10000}, {15855, 10000},
    };
    const camera_metadata_rational_t fm2[9] = {
            {7031, 10000}, {2866, 10000},  {-254, 10000},
            {2431, 10000}, {9904, 10000},  {-2335, 10000},
            {-324, 10000}, {-2629, 10000}, {11205, 10000},
    };
    add(ANDROID_SENSOR_COLOR_TRANSFORM1, cm1, 9);
    add(ANDROID_SENSOR_COLOR_TRANSFORM2, cm2, 9);
    add(ANDROID_SENSOR_CALIBRATION_TRANSFORM1, eye, 9);
    add(ANDROID_SENSOR_CALIBRATION_TRANSFORM2, eye, 9);
    add(ANDROID_SENSOR_FORWARD_MATRIX1, fm1, 9);
    add(ANDROID_SENSOR_FORWARD_MATRIX2, fm2, 9);

    const int32_t active[] = {0, 0, Imx230Camera::kFullW, Imx230Camera::kFullH};
    add(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, active, 4);
    add(ANDROID_SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE, active, 4);
    const int32_t pixels[] = {Imx230Camera::kFullW, Imx230Camera::kFullH};
    add(ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE, pixels, 2);
    const float physSize[] = {5.98f, 4.49f};
    add(ANDROID_SENSOR_INFO_PHYSICAL_SIZE, physSize, 2);
    const uint8_t tsSource = ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE_REALTIME;
    add(ANDROID_SENSOR_INFO_TIMESTAMP_SOURCE, &tsSource, 1);
    const int32_t sensRange[] = {100, 3200};
    add(ANDROID_SENSOR_INFO_SENSITIVITY_RANGE, sensRange, 2);
    const int64_t expRange[] = {244000LL, 100000000LL};
    add(ANDROID_SENSOR_INFO_EXPOSURE_TIME_RANGE, expRange, 2);
    const int64_t maxFrameDur = 100000000LL;
    add(ANDROID_SENSOR_INFO_MAX_FRAME_DURATION, &maxFrameDur, 1);

    const float focal[] = {4.5f};
    add(ANDROID_LENS_INFO_AVAILABLE_FOCAL_LENGTHS, focal, 1);
    const float aperture[] = {1.9f};
    add(ANDROID_LENS_INFO_AVAILABLE_APERTURES, aperture, 1);
    const float minFocus = 10.0f;  // ~10 cm macro on ROHM BU242xx
    add(ANDROID_LENS_INFO_MINIMUM_FOCUS_DISTANCE, &minFocus, 1);
    const float hyperfocal = 0.5f;
    add(ANDROID_LENS_INFO_HYPERFOCAL_DISTANCE, &hyperfocal, 1);
    const uint8_t focusCal = ANDROID_LENS_INFO_FOCUS_DISTANCE_CALIBRATION_APPROXIMATE;
    add(ANDROID_LENS_INFO_FOCUS_DISTANCE_CALIBRATION, &focusCal, 1);
    const uint8_t oisModes[] = {ANDROID_LENS_OPTICAL_STABILIZATION_MODE_OFF,
                                ANDROID_LENS_OPTICAL_STABILIZATION_MODE_ON};
    add(ANDROID_LENS_INFO_AVAILABLE_OPTICAL_STABILIZATION, oisModes, std::size(oisModes));

    const int32_t out = ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT;
    const int32_t streams[] = {
            HAL_PIXEL_FORMAT_YCBCR_420_888,          1920, 1080, out,
            HAL_PIXEL_FORMAT_YCBCR_420_888,          1280, 960,  out,
            HAL_PIXEL_FORMAT_YCBCR_420_888,          1280, 720,  out,
            HAL_PIXEL_FORMAT_YCBCR_420_888,          640,  480,  out,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 1920, 1080, out,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 1280, 960,  out,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 1280, 720,  out,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 640,  480,  out,
            HAL_PIXEL_FORMAT_RAW16,                  5344, 4016, out,
            HAL_PIXEL_FORMAT_BLOB,                   5344, 4016, out,
            HAL_PIXEL_FORMAT_BLOB,                   2560, 1920, out,
            HAL_PIXEL_FORMAT_BLOB,                   1920, 1080, out,
            HAL_PIXEL_FORMAT_BLOB,                   1280, 960,  out,
            HAL_PIXEL_FORMAT_BLOB,                   1280, 720,  out,
            HAL_PIXEL_FORMAT_BLOB,                   640,  480,  out,
    };
    add(ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, streams, std::size(streams));

    const int64_t frame = 33333333LL;
    const int64_t durations[] = {
            HAL_PIXEL_FORMAT_YCBCR_420_888,          1920, 1080, frame,
            HAL_PIXEL_FORMAT_YCBCR_420_888,          1280, 960,  frame,
            HAL_PIXEL_FORMAT_YCBCR_420_888,          1280, 720,  16666666LL,
            HAL_PIXEL_FORMAT_YCBCR_420_888,          640,  480,  frame,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 1920, 1080, frame,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 1280, 960,  frame,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 1280, 720,  16666666LL,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 640,  480,  frame,
            HAL_PIXEL_FORMAT_RAW16,                  5344, 4016, 250000000LL,
            HAL_PIXEL_FORMAT_BLOB,                   5344, 4016, 250000000LL,
            HAL_PIXEL_FORMAT_BLOB,                   2560, 1920, 66666666LL,
            HAL_PIXEL_FORMAT_BLOB,                   1920, 1080, 50000000LL,
            HAL_PIXEL_FORMAT_BLOB,                   1280, 960,  frame,
            HAL_PIXEL_FORMAT_BLOB,                   1280, 720,  frame,
            HAL_PIXEL_FORMAT_BLOB,                   640,  480,  frame,
    };
    add(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, durations, std::size(durations));

    const int64_t stalls[] = {
            HAL_PIXEL_FORMAT_RAW16, 5344, 4016, 400000000LL,
            HAL_PIXEL_FORMAT_BLOB, 5344, 4016, 1500000000LL,
            HAL_PIXEL_FORMAT_BLOB, 2560, 1920, 200000000LL,
            HAL_PIXEL_FORMAT_BLOB, 1920, 1080, 150000000LL,
            HAL_PIXEL_FORMAT_BLOB, 1280, 960,  100000000LL,
            HAL_PIXEL_FORMAT_BLOB, 1280, 720,  100000000LL,
            HAL_PIXEL_FORMAT_BLOB, 640,  480,  50000000LL,
    };
    add(ANDROID_SCALER_AVAILABLE_STALL_DURATIONS, stalls, std::size(stalls));

    const float zoom = 4.0f;
    add(ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, &zoom, 1);
    const uint8_t cropType = ANDROID_SCALER_CROPPING_TYPE_FREEFORM;
    add(ANDROID_SCALER_CROPPING_TYPE, &cropType, 1);

    const int32_t jpegMax = 16 * 1024 * 1024;
    add(ANDROID_JPEG_MAX_SIZE, &jpegMax, 1);
    const int32_t thumbSizes[] = {0, 0};
    add(ANDROID_JPEG_AVAILABLE_THUMBNAIL_SIZES, thumbSizes, 2);

    const int32_t outStreams[] = {1, 2, 1};
    add(ANDROID_REQUEST_MAX_NUM_OUTPUT_STREAMS, outStreams, 3);
    const uint8_t depth = 4;
    add(ANDROID_REQUEST_PIPELINE_MAX_DEPTH, &depth, 1);
    const int32_t partial = 1;
    add(ANDROID_REQUEST_PARTIAL_RESULT_COUNT, &partial, 1);

    const uint8_t ctrlModes[] = {ANDROID_CONTROL_MODE_OFF, ANDROID_CONTROL_MODE_AUTO,
                                 ANDROID_CONTROL_MODE_USE_SCENE_MODE};
    add(ANDROID_CONTROL_AVAILABLE_MODES, ctrlModes, std::size(ctrlModes));
    const uint8_t aeModes[] = {ANDROID_CONTROL_AE_MODE_OFF, ANDROID_CONTROL_AE_MODE_ON,
                               ANDROID_CONTROL_AE_MODE_ON_AUTO_FLASH};
    add(ANDROID_CONTROL_AE_AVAILABLE_MODES, aeModes, std::size(aeModes));
    const uint8_t antibanding[] = {ANDROID_CONTROL_AE_ANTIBANDING_MODE_OFF,
                                   ANDROID_CONTROL_AE_ANTIBANDING_MODE_AUTO};
    add(ANDROID_CONTROL_AE_AVAILABLE_ANTIBANDING_MODES, antibanding, std::size(antibanding));
    const int32_t fpsRanges[] = {10, 30, 15, 30, 15, 15, 30, 30, 30, 60, 60, 60};
    add(ANDROID_CONTROL_AE_AVAILABLE_TARGET_FPS_RANGES, fpsRanges, std::size(fpsRanges));
    const int32_t aeCompRange[] = {-6, 6};
    add(ANDROID_CONTROL_AE_COMPENSATION_RANGE, aeCompRange, 2);
    const camera_metadata_rational_t aeCompStep = {1, 3};
    add(ANDROID_CONTROL_AE_COMPENSATION_STEP, &aeCompStep, 1);
    const uint8_t aeLockAvail = ANDROID_CONTROL_AE_LOCK_AVAILABLE_TRUE;
    add(ANDROID_CONTROL_AE_LOCK_AVAILABLE, &aeLockAvail, 1);

    const uint8_t afModes[] = {ANDROID_CONTROL_AF_MODE_OFF, ANDROID_CONTROL_AF_MODE_AUTO,
                               ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO,
                               ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE};
    add(ANDROID_CONTROL_AF_AVAILABLE_MODES, afModes, std::size(afModes));
    const uint8_t awbModes[] = {ANDROID_CONTROL_AWB_MODE_OFF, ANDROID_CONTROL_AWB_MODE_AUTO};
    add(ANDROID_CONTROL_AWB_AVAILABLE_MODES, awbModes, std::size(awbModes));
    const uint8_t awbLockAvail = ANDROID_CONTROL_AWB_LOCK_AVAILABLE_TRUE;
    add(ANDROID_CONTROL_AWB_LOCK_AVAILABLE, &awbLockAvail, 1);
    const uint8_t effects[] = {ANDROID_CONTROL_EFFECT_MODE_OFF};
    add(ANDROID_CONTROL_AVAILABLE_EFFECTS, effects, 1);
    const uint8_t scenes[] = {ANDROID_CONTROL_SCENE_MODE_DISABLED,
                              ANDROID_CONTROL_SCENE_MODE_HDR};
    add(ANDROID_CONTROL_AVAILABLE_SCENE_MODES, scenes, std::size(scenes));
    const uint8_t stab[] = {ANDROID_CONTROL_VIDEO_STABILIZATION_MODE_OFF};
    add(ANDROID_CONTROL_AVAILABLE_VIDEO_STABILIZATION_MODES, stab, 1);
    const int32_t maxRegions[] = {1, 0, 1};
    add(ANDROID_CONTROL_MAX_REGIONS, maxRegions, 3);

    const uint8_t faceModes[] = {ANDROID_STATISTICS_FACE_DETECT_MODE_OFF};
    add(ANDROID_STATISTICS_INFO_AVAILABLE_FACE_DETECT_MODES, faceModes, 1);
    const int32_t maxFaces = 0;
    add(ANDROID_STATISTICS_INFO_MAX_FACE_COUNT, &maxFaces, 1);
    const uint8_t nrModes[] = {ANDROID_NOISE_REDUCTION_MODE_OFF, ANDROID_NOISE_REDUCTION_MODE_FAST};
    add(ANDROID_NOISE_REDUCTION_AVAILABLE_NOISE_REDUCTION_MODES, nrModes, std::size(nrModes));
    const uint8_t abModes[] = {ANDROID_COLOR_CORRECTION_ABERRATION_MODE_OFF,
                               ANDROID_COLOR_CORRECTION_ABERRATION_MODE_FAST};
    add(ANDROID_COLOR_CORRECTION_AVAILABLE_ABERRATION_MODES, abModes, std::size(abModes));
    const int32_t syncLatency = ANDROID_SYNC_MAX_LATENCY_UNKNOWN;
    add(ANDROID_SYNC_MAX_LATENCY, &syncLatency, 1);

    const int32_t reqKeys[] = {
            ANDROID_CONTROL_AE_ANTIBANDING_MODE,
            ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION,
            ANDROID_CONTROL_AE_LOCK,
            ANDROID_CONTROL_AE_MODE,
            ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER,
            ANDROID_CONTROL_AE_REGIONS,
            ANDROID_CONTROL_AE_TARGET_FPS_RANGE,
            ANDROID_CONTROL_AF_MODE,
            ANDROID_CONTROL_AF_REGIONS,
            ANDROID_CONTROL_AF_TRIGGER,
            ANDROID_CONTROL_AWB_LOCK,
            ANDROID_CONTROL_AWB_MODE,
            ANDROID_CONTROL_CAPTURE_INTENT,
            ANDROID_CONTROL_EFFECT_MODE,
            ANDROID_CONTROL_MODE,
            ANDROID_CONTROL_SCENE_MODE,
            ANDROID_CONTROL_VIDEO_STABILIZATION_MODE,
            ANDROID_FLASH_MODE,
            ANDROID_JPEG_ORIENTATION,
            ANDROID_JPEG_QUALITY,
            ANDROID_JPEG_THUMBNAIL_QUALITY,
            ANDROID_JPEG_THUMBNAIL_SIZE,
            ANDROID_LENS_FOCUS_DISTANCE,
            ANDROID_LENS_OPTICAL_STABILIZATION_MODE,
            ANDROID_SCALER_CROP_REGION,
            ANDROID_STATISTICS_FACE_DETECT_MODE,
            ANDROID_NOISE_REDUCTION_MODE,
            ANDROID_COLOR_CORRECTION_ABERRATION_MODE,
    };
    add(ANDROID_REQUEST_AVAILABLE_REQUEST_KEYS, reqKeys, std::size(reqKeys));

    const int32_t resKeys[] = {
            ANDROID_CONTROL_AE_EXPOSURE_COMPENSATION,
            ANDROID_CONTROL_AE_LOCK,
            ANDROID_CONTROL_AE_MODE,
            ANDROID_CONTROL_AE_REGIONS,
            ANDROID_CONTROL_AE_STATE,
            ANDROID_CONTROL_AE_TARGET_FPS_RANGE,
            ANDROID_CONTROL_AF_MODE,
            ANDROID_CONTROL_AF_REGIONS,
            ANDROID_CONTROL_AF_STATE,
            ANDROID_CONTROL_AWB_LOCK,
            ANDROID_CONTROL_AWB_MODE,
            ANDROID_CONTROL_AWB_STATE,
            ANDROID_CONTROL_MODE,
            ANDROID_CONTROL_SCENE_MODE,
            ANDROID_FLASH_MODE,
            ANDROID_FLASH_STATE,
            ANDROID_JPEG_ORIENTATION,
            ANDROID_JPEG_QUALITY,
            ANDROID_JPEG_THUMBNAIL_SIZE,
            ANDROID_LENS_APERTURE,
            ANDROID_LENS_FOCAL_LENGTH,
            ANDROID_LENS_FOCUS_DISTANCE,
            ANDROID_LENS_OPTICAL_STABILIZATION_MODE,
            ANDROID_LENS_STATE,
            ANDROID_REQUEST_PIPELINE_DEPTH,
            ANDROID_SCALER_CROP_REGION,
            ANDROID_SENSOR_DYNAMIC_BLACK_LEVEL,
            ANDROID_SENSOR_DYNAMIC_WHITE_LEVEL,
            ANDROID_SENSOR_EXPOSURE_TIME,
            ANDROID_SENSOR_NEUTRAL_COLOR_POINT,
            ANDROID_SENSOR_NOISE_PROFILE,
            ANDROID_SENSOR_SENSITIVITY,
            ANDROID_SENSOR_TIMESTAMP,
    };
    add(ANDROID_REQUEST_AVAILABLE_RESULT_KEYS, resKeys, std::size(resKeys));

    const int32_t sessionKeys[] = {
            ANDROID_CONTROL_AE_TARGET_FPS_RANGE,
    };
    add(ANDROID_REQUEST_AVAILABLE_SESSION_KEYS, sessionKeys, std::size(sessionKeys));

    keys.push_back(ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS);
    add_camera_metadata_entry(m, ANDROID_REQUEST_AVAILABLE_CHARACTERISTICS_KEYS, keys.data(),
                              keys.size());
    sort_camera_metadata(m);

    camera_metadata_t* compact = clone_camera_metadata(m);
    free_camera_metadata(m);
    const uint8_t* p = reinterpret_cast<const uint8_t*>(compact);
    std::vector<uint8_t> bytes(p, p + get_camera_metadata_size(compact));
    free_camera_metadata(compact);
    return bytes;
}

}  // namespace

ndk::ScopedAStatus TorchDevice::getCameraCharacteristics(CameraMetadata* out) {
    out->metadata = characteristics();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchDevice::getPhysicalCameraCharacteristics(const std::string&,
                                                                 CameraMetadata*) {
    return error(Status::ILLEGAL_ARGUMENT);
}

ndk::ScopedAStatus TorchDevice::getResourceCost(CameraResourceCost* out) {
    out->resourceCost = 100;
    out->conflictingDevices.clear();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchDevice::isStreamCombinationSupported(const StreamConfiguration& cfg,
                                                             bool* out) {
    if (cfg.streams.empty() || cfg.streams.size() > 3) {
        *out = false;
        return ndk::ScopedAStatus::ok();
    }
    for (const auto& s : cfg.streams) {
        switch (s.format) {
            case PixelFormat::BLOB:
            case PixelFormat::RAW16:
            case PixelFormat::YCBCR_420_888:
            case PixelFormat::YV12:
            case PixelFormat::IMPLEMENTATION_DEFINED:
                break;
            default:
                *out = false;
                return ndk::ScopedAStatus::ok();
        }
    }
    *out = true;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchDevice::open(const std::shared_ptr<ICameraDeviceCallback>& callback,
                                     std::shared_ptr<ICameraDeviceSession>* out) {
    if (!callback) return error(Status::ILLEGAL_ARGUMENT);
    if (mProvider->isCameraOpen()) return error(Status::CAMERA_IN_USE);
    mProvider->onCameraOpened();
    auto session = ndk::SharedRefBase::make<CameraSession>(mProvider, callback);
    *out = session;
    LOG(INFO) << "rear IMX230 camera opened";
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchDevice::openInjectionSession(
        const std::shared_ptr<ICameraDeviceCallback>&,
        std::shared_ptr<ICameraInjectionSession>*) {
    return error(Status::OPERATION_NOT_SUPPORTED);
}

ndk::ScopedAStatus TorchDevice::setTorchMode(bool on) {
    if (mProvider->isCameraOpen()) return error(Status::CAMERA_IN_USE);
    return mProvider->setTorch(on) ? ndk::ScopedAStatus::ok() : error(Status::INTERNAL_ERROR);
}

ndk::ScopedAStatus TorchDevice::turnOnTorchWithStrengthLevel(int32_t) {
    return error(Status::OPERATION_NOT_SUPPORTED);
}

ndk::ScopedAStatus TorchDevice::getTorchStrengthLevel(int32_t*) {
    return error(Status::OPERATION_NOT_SUPPORTED);
}

ndk::ScopedAStatus TorchProvider::setCallback(const std::shared_ptr<ICameraProviderCallback>& cb) {
    if (!cb) return error(Status::ILLEGAL_ARGUMENT);
    std::lock_guard<std::mutex> l(mLock);
    mCallback = cb;
    mQueued.notify_one();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchProvider::getVendorTags(std::vector<VendorTagSection>* out) {
    out->clear();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchProvider::getCameraIdList(std::vector<std::string>* out) {
    *out = {kDeviceName};
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchProvider::getCameraDeviceInterface(const std::string& name,
                                                           std::shared_ptr<ICameraDevice>* out) {
    if (name != kDeviceName) return error(Status::ILLEGAL_ARGUMENT);
    std::lock_guard<std::mutex> l(mLock);
    if (!mDevice) mDevice = ndk::SharedRefBase::make<TorchDevice>(this);
    *out = mDevice;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchProvider::notifyDeviceStateChange(int64_t) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchProvider::getConcurrentCameraIds(
        std::vector<ConcurrentCameraIdCombination>* out) {
    out->clear();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchProvider::isConcurrentStreamCombinationSupported(
        const std::vector<CameraIdAndStreamCombination>&, bool* out) {
    *out = false;
    return ndk::ScopedAStatus::ok();
}

TorchProvider::TorchProvider() : mNotifier(&TorchProvider::notifier, this) {}

void TorchProvider::notifier() {
    std::unique_lock<std::mutex> l(mLock);
    for (;;) {
        mQueued.wait(l, [this] { return !mNews.empty() && mCallback; });
        const TorchModeStatus st = mNews.front();
        mNews.pop_front();
        auto cb = mCallback;
        l.unlock();
        cb->torchModeStatusChange(kDeviceName, st);
        l.lock();
    }
}

void TorchProvider::queueTorchStatusLocked(TorchModeStatus st) {
    mNews.push_back(st);
    mQueued.notify_one();
}

bool TorchProvider::setFlashHardware(bool on) {
    bool ok = false;
    for (int i = 0; i < 20 && !ok; i++) {
        ok = ::android::base::WriteStringToFile(on ? "1" : "0", kLed);
        if (!ok) std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }
    if (!ok) {
        PLOG(ERROR) << "flash " << (on ? "on" : "off") << ": " << kLed;
    }
    return ok;
}

bool TorchProvider::setTorch(bool on) {
    std::lock_guard<std::mutex> l(mLock);
    if (!setFlashHardware(on)) return false;
    LOG(INFO) << "torch " << (on ? "on" : "off");
    queueTorchStatusLocked(on ? TorchModeStatus::AVAILABLE_ON : TorchModeStatus::AVAILABLE_OFF);
    return true;
}

void TorchProvider::onCameraOpened() {
    std::lock_guard<std::mutex> l(mLock);
    mCameraOpen = true;
    setFlashHardware(false);
    queueTorchStatusLocked(TorchModeStatus::NOT_AVAILABLE);
}

void TorchProvider::onCameraClosed() {
    std::lock_guard<std::mutex> l(mLock);
    mCameraOpen = false;
    queueTorchStatusLocked(TorchModeStatus::AVAILABLE_OFF);
}

bool TorchProvider::isCameraOpen() {
    std::lock_guard<std::mutex> l(mLock);
    return mCameraOpen;
}

}  // namespace aidl::android::hardware::camera::provider::implementation
