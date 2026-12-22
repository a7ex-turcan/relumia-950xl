/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Lumia 950 XL (cityman) AIDL ICameraProvider V1 (#16, #17):
 * - Rear 20 MP Sony IMX230 over MSM8994 CAMSS (2x2 hardware-binned 2672x2008 SRGGB12P
 *   live preview + still JPEG capture with real-time AE/AWB).
 * - Rear triple-LED flash (Microsoft "Hill", kernel patch 0300) via /sys/class/leds/white:torch
 *   for both Quick Settings Flashlight (setTorchMode) and in-session camera flash.
 */
#pragma once

#include <aidl/android/hardware/camera/device/BnCameraDevice.h>
#include <aidl/android/hardware/camera/provider/BnCameraProvider.h>

#include <condition_variable>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace aidl::android::hardware::camera::provider::implementation {

using ::aidl::android::hardware::camera::common::CameraResourceCost;
using ::aidl::android::hardware::camera::common::TorchModeStatus;
using ::aidl::android::hardware::camera::common::VendorTagSection;
using ::aidl::android::hardware::camera::device::BnCameraDevice;
using ::aidl::android::hardware::camera::device::CameraMetadata;
using ::aidl::android::hardware::camera::device::ICameraDevice;
using ::aidl::android::hardware::camera::device::ICameraDeviceCallback;
using ::aidl::android::hardware::camera::device::ICameraDeviceSession;
using ::aidl::android::hardware::camera::device::ICameraInjectionSession;
using ::aidl::android::hardware::camera::device::StreamConfiguration;

class TorchProvider;
class CameraSession;

class TorchDevice : public BnCameraDevice {
  public:
    explicit TorchDevice(TorchProvider* provider) : mProvider(provider) {}

    ndk::ScopedAStatus getCameraCharacteristics(CameraMetadata* out) override;
    ndk::ScopedAStatus getPhysicalCameraCharacteristics(const std::string& id,
                                                        CameraMetadata* out) override;
    ndk::ScopedAStatus getResourceCost(CameraResourceCost* out) override;
    ndk::ScopedAStatus isStreamCombinationSupported(const StreamConfiguration& streams,
                                                    bool* out) override;
    ndk::ScopedAStatus open(const std::shared_ptr<ICameraDeviceCallback>& callback,
                            std::shared_ptr<ICameraDeviceSession>* out) override;
    ndk::ScopedAStatus openInjectionSession(
            const std::shared_ptr<ICameraDeviceCallback>& callback,
            std::shared_ptr<ICameraInjectionSession>* out) override;
    ndk::ScopedAStatus setTorchMode(bool on) override;
    ndk::ScopedAStatus turnOnTorchWithStrengthLevel(int32_t level) override;
    ndk::ScopedAStatus getTorchStrengthLevel(int32_t* out) override;

  private:
    TorchProvider* mProvider;
};

class TorchProvider : public BnCameraProvider {
  public:
    static constexpr const char* kDeviceName = "device@1.1/internal/0";
    static constexpr const char* kLed = "/sys/class/leds/white:torch/brightness";

    ndk::ScopedAStatus setCallback(const std::shared_ptr<ICameraProviderCallback>& cb) override;
    ndk::ScopedAStatus getVendorTags(std::vector<VendorTagSection>* out) override;
    ndk::ScopedAStatus getCameraIdList(std::vector<std::string>* out) override;
    ndk::ScopedAStatus getCameraDeviceInterface(const std::string& name,
                                                std::shared_ptr<ICameraDevice>* out) override;
    ndk::ScopedAStatus notifyDeviceStateChange(int64_t state) override;
    ndk::ScopedAStatus getConcurrentCameraIds(
            std::vector<ConcurrentCameraIdCombination>* out) override;
    ndk::ScopedAStatus isConcurrentStreamCombinationSupported(
            const std::vector<CameraIdAndStreamCombination>& configs, bool* out) override;

    TorchProvider();

    bool setTorch(bool on);
    bool setFlashHardware(bool on);
    void onCameraOpened();
    void onCameraClosed();
    bool isCameraOpen();

  private:
    void notifier();
    void queueTorchStatusLocked(TorchModeStatus st);

    std::mutex mLock;
    std::shared_ptr<ICameraProviderCallback> mCallback;
    std::shared_ptr<TorchDevice> mDevice;
    bool mCameraOpen = false;
    std::condition_variable mQueued;
    std::deque<TorchModeStatus> mNews;
    std::thread mNotifier;
};

}  // namespace aidl::android::hardware::camera::provider::implementation
