/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * A camera provider with one camera that is only a torch (#17), until the cameras work (#16):
 * the rear flash IC (Microsoft's "Hill", kernel patch 0300) as /sys/class/leds/white:torch.
 * Android's flashlight (Quick Settings, CameraManager.setTorchMode) needs a camera device with
 * android.flash.info.available; this one has it, a back-facing lens and a minimal, consistent
 * set of static metadata, and refuses open(): there is no image yet.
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
using ::aidl::android::hardware::camera::common::VendorTagSection;
using ::aidl::android::hardware::camera::device::BnCameraDevice;
using ::aidl::android::hardware::camera::device::CameraMetadata;
using ::aidl::android::hardware::camera::device::ICameraDevice;
using ::aidl::android::hardware::camera::device::ICameraDeviceCallback;
using ::aidl::android::hardware::camera::device::ICameraDeviceSession;
using ::aidl::android::hardware::camera::device::ICameraInjectionSession;
using ::aidl::android::hardware::camera::device::StreamConfiguration;

class TorchProvider;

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
    TorchProvider* mProvider;  // the process's one provider, which outlives its device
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

    // Writes the LED, then queues the news for the framework (torchModeStatusChange); false if
    // the LED failed
    bool setTorch(bool on);

  private:
    // cameraserver may hold its provider's lock while it calls setTorchMode (it turns the torch
    // off as it sets the device up), and its torchModeStatusChange takes that lock: the callback
    // goes from this thread, in order, never from inside the binder call
    void notifier();

    std::mutex mLock;
    std::shared_ptr<ICameraProviderCallback> mCallback;
    std::shared_ptr<TorchDevice> mDevice;
    std::condition_variable mQueued;
    std::deque<bool> mNews;  // torch states not told yet
    std::thread mNotifier;
};

}  // namespace aidl::android::hardware::camera::provider::implementation
