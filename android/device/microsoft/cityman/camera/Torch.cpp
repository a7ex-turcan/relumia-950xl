/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * The torch-only camera provider (#17): see Torch.h.
 */
#define LOG_TAG "cityman-torch"

#include "Torch.h"

#include <aidl/android/hardware/camera/common/Status.h>
#include <aidl/android/hardware/camera/common/TorchModeStatus.h>
#include <android-base/file.h>
#include <android-base/logging.h>
#include <system/camera_metadata.h>
#include <system/graphics.h>

#include <chrono>
#include <thread>

namespace aidl::android::hardware::camera::provider::implementation {

using ::aidl::android::hardware::camera::common::Status;
using ::aidl::android::hardware::camera::common::TorchModeStatus;

namespace {

ndk::ScopedAStatus error(Status s) {
    return ndk::ScopedAStatus::fromServiceSpecificError(static_cast<int32_t>(s));
}

// The static metadata: a back camera with a flash, 640x480 outputs it never produces
std::vector<uint8_t> characteristics() {
    camera_metadata_t* m = allocate_camera_metadata(32, 1024);
    std::vector<int32_t> keys;
    auto add = [&](uint32_t tag, const void* data, size_t count) {
        if (add_camera_metadata_entry(m, tag, data, count) == 0) keys.push_back(tag);
        else LOG(ERROR) << "metadata tag " << tag << " not added";
    };
    const uint8_t facing = ANDROID_LENS_FACING_BACK;
    add(ANDROID_LENS_FACING, &facing, 1);
    const int32_t orientation = 90;
    add(ANDROID_SENSOR_ORIENTATION, &orientation, 1);
    const uint8_t flash = ANDROID_FLASH_INFO_AVAILABLE_TRUE;
    add(ANDROID_FLASH_INFO_AVAILABLE, &flash, 1);
    const uint8_t level = ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL_EXTERNAL;
    add(ANDROID_INFO_SUPPORTED_HARDWARE_LEVEL, &level, 1);
    const uint8_t caps[] = {ANDROID_REQUEST_AVAILABLE_CAPABILITIES_BACKWARD_COMPATIBLE};
    add(ANDROID_REQUEST_AVAILABLE_CAPABILITIES, caps, 1);
    const int32_t active[] = {0, 0, 640, 480};
    add(ANDROID_SENSOR_INFO_ACTIVE_ARRAY_SIZE, active, 4);
    add(ANDROID_SENSOR_INFO_PRE_CORRECTION_ACTIVE_ARRAY_SIZE, active, 4);
    const int32_t pixels[] = {640, 480};
    add(ANDROID_SENSOR_INFO_PIXEL_ARRAY_SIZE, pixels, 2);
    const int32_t out = ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS_OUTPUT;
    const int32_t streams[] = {
            HAL_PIXEL_FORMAT_YCBCR_420_888,         640, 480, out,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 640, 480, out,
            HAL_PIXEL_FORMAT_BLOB,                  640, 480, out,
    };
    add(ANDROID_SCALER_AVAILABLE_STREAM_CONFIGURATIONS, streams, 12);
    const int64_t frame = 33333333;
    const int64_t durations[] = {
            HAL_PIXEL_FORMAT_YCBCR_420_888,         640, 480, frame,
            HAL_PIXEL_FORMAT_IMPLEMENTATION_DEFINED, 640, 480, frame,
            HAL_PIXEL_FORMAT_BLOB,                  640, 480, frame,
    };
    add(ANDROID_SCALER_AVAILABLE_MIN_FRAME_DURATIONS, durations, 12);
    const int64_t stalls[] = {HAL_PIXEL_FORMAT_BLOB, 640, 480, frame};
    add(ANDROID_SCALER_AVAILABLE_STALL_DURATIONS, stalls, 4);
    const float zoom = 1.0f;
    add(ANDROID_SCALER_AVAILABLE_MAX_DIGITAL_ZOOM, &zoom, 1);
    const int32_t jpeg = 640 * 480 * 3 / 2 + 8192;
    add(ANDROID_JPEG_MAX_SIZE, &jpeg, 1);
    const int32_t outStreams[] = {0, 2, 1};
    add(ANDROID_REQUEST_MAX_NUM_OUTPUT_STREAMS, outStreams, 3);
    const uint8_t depth = 4;
    add(ANDROID_REQUEST_PIPELINE_MAX_DEPTH, &depth, 1);
    const int32_t partial = 1;
    add(ANDROID_REQUEST_PARTIAL_RESULT_COUNT, &partial, 1);
    const uint8_t aeModes[] = {ANDROID_CONTROL_AE_MODE_ON};
    add(ANDROID_CONTROL_AE_AVAILABLE_MODES, aeModes, 1);
    const int32_t noKeys[] = {ANDROID_FLASH_MODE};
    add(ANDROID_REQUEST_AVAILABLE_REQUEST_KEYS, noKeys, 1);
    add(ANDROID_REQUEST_AVAILABLE_RESULT_KEYS, noKeys, 1);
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
    out->resourceCost = 50;
    out->conflictingDevices.clear();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchDevice::isStreamCombinationSupported(const StreamConfiguration&,
                                                             bool* out) {
    *out = false;
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus TorchDevice::open(const std::shared_ptr<ICameraDeviceCallback>&,
                                     std::shared_ptr<ICameraDeviceSession>*) {
    LOG(INFO) << "open refused: this camera is only a torch (#16)";
    return error(Status::OPERATION_NOT_SUPPORTED);
}

ndk::ScopedAStatus TorchDevice::openInjectionSession(const std::shared_ptr<ICameraDeviceCallback>&,
                                                     std::shared_ptr<ICameraInjectionSession>*) {
    return error(Status::OPERATION_NOT_SUPPORTED);
}

ndk::ScopedAStatus TorchDevice::setTorchMode(bool on) {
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
        const bool on = mNews.front();
        mNews.pop_front();
        auto cb = mCallback;
        l.unlock();
        cb->torchModeStatusChange(kDeviceName, on ? TorchModeStatus::AVAILABLE_ON
                                                  : TorchModeStatus::AVAILABLE_OFF);
        l.lock();
    }
}

bool TorchProvider::setTorch(bool on) {
    std::lock_guard<std::mutex> l(mLock);
    // The LED comes with the CCI's and the flash's modules (modules.load): give them a moment
    bool ok = false;
    for (int i = 0; i < 20 && !ok; i++) {
        ok = ::android::base::WriteStringToFile(on ? "1" : "0", kLed);
        if (!ok) std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    if (!ok) {
        PLOG(ERROR) << "torch " << (on ? "on" : "off") << ": " << kLed;
        return false;
    }
    LOG(INFO) << "torch " << (on ? "on" : "off");
    mNews.push_back(on);
    mQueued.notify_one();
    return true;
}

}  // namespace aidl::android::hardware::camera::provider::implementation
