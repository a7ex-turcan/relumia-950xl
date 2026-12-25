// SPDX-License-Identifier: Apache-2.0
// Lumia 950 XL (cityman): AIDL IFace V5 Iris Biometric HAL backed by live Siiri 850 nm NIR camera.
#pragma once

#include "IrisCamera.h"
#include "IrisMatcher.h"

#include <aidl/android/hardware/biometrics/common/BnCancellationSignal.h>
#include <aidl/android/hardware/biometrics/face/BnFace.h>
#include <aidl/android/hardware/biometrics/face/BnSession.h>
#include <aidl/android/hardware/biometrics/face/ISessionCallback.h>
#include <android/native_window.h>

#include <atomic>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace aidl::android::hardware::biometrics::face {

namespace common = aidl::android::hardware::biometrics::common;
namespace keymaster = aidl::android::hardware::keymaster;
using aidl::android::hardware::common::NativeHandle;

class IrisCancellationSignal : public common::BnCancellationSignal {
  public:
    explicit IrisCancellationSignal(std::shared_ptr<std::atomic<bool>> flag)
        : mCancelled(std::move(flag)) {}

    ndk::ScopedAStatus cancel() override {
        mCancelled->store(true);
        return ndk::ScopedAStatus::ok();
    }

  private:
    std::shared_ptr<std::atomic<bool>> mCancelled;
};

class IrisSession : public BnSession {
  public:
    IrisSession(int32_t sensorId, int32_t userId, std::shared_ptr<ISessionCallback> cb);
    ~IrisSession() override;

    ndk::ScopedAStatus generateChallenge() override;
    ndk::ScopedAStatus revokeChallenge(int64_t challenge) override;
    ndk::ScopedAStatus getEnrollmentConfig(
            EnrollmentType enrollmentType,
            std::vector<EnrollmentStageConfig>* _aidl_return) override;
    ndk::ScopedAStatus enroll(const keymaster::HardwareAuthToken& hat,
                              EnrollmentType enrollmentType,
                              const std::vector<Feature>& features,
                              const std::optional<NativeHandle>& previewSurface,
                              std::shared_ptr<common::ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus authenticate(
            int64_t operationId,
            std::shared_ptr<common::ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus detectInteraction(
            std::shared_ptr<common::ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus enumerateEnrollments() override;
    ndk::ScopedAStatus removeEnrollments(const std::vector<int32_t>& enrollmentIds) override;
    ndk::ScopedAStatus getFeatures() override;
    ndk::ScopedAStatus setFeature(const keymaster::HardwareAuthToken& hat, Feature feature,
                                  bool enabled) override;
    ndk::ScopedAStatus getAuthenticatorId() override;
    ndk::ScopedAStatus invalidateAuthenticatorId() override;
    ndk::ScopedAStatus resetLockout(const keymaster::HardwareAuthToken& hat) override;
    ndk::ScopedAStatus close() override;

    ndk::ScopedAStatus authenticateWithContext(
            int64_t operationId, const common::OperationContext& context,
            std::shared_ptr<common::ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus enrollWithContext(
            const keymaster::HardwareAuthToken& hat, EnrollmentType enrollmentType,
            const std::vector<Feature>& features,
            const std::optional<NativeHandle>& previewSurface,
            const common::OperationContext& context,
            std::shared_ptr<common::ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus detectInteractionWithContext(
            const common::OperationContext& context,
            std::shared_ptr<common::ICancellationSignal>* _aidl_return) override;
    ndk::ScopedAStatus onContextChanged(const common::OperationContext& context) override;
    ndk::ScopedAStatus enrollWithOptions(
            const FaceEnrollOptions& options,
            std::shared_ptr<common::ICancellationSignal>* _aidl_return) override;

    void linkClientDeath();
    std::string dumpSummary();

  private:
    void cancelActiveWorker();
    bool checkLockoutAndNotify();
    void renderPreviewFrame(ANativeWindow* win, const cityman::iris::IrFrame& frame);
    void runEnrollLoop(std::shared_ptr<std::atomic<bool>> cancelFlag, ANativeWindow* previewWin);
    void runAuthenticateLoop(std::shared_ptr<std::atomic<bool>> cancelFlag, int64_t operationId,
                             bool detectOnly);

    int32_t mSensorId;
    int32_t mUserId;
    std::shared_ptr<ISessionCallback> mCb;
    cityman::iris::IrisCamera mCamera;
    cityman::iris::IrisMatcher mMatcher;

    std::mutex mStateLock;
    std::vector<int64_t> mActiveChallenges;
    std::vector<Feature> mEnabledFeatures = {Feature::REQUIRE_ATTENTION};
    bool mClosed = false;
    float mLastIrDelta = 0.0f;
    float mLastMatchScore = 0.0f;

    std::mutex mWorkerLock;
    std::shared_ptr<std::atomic<bool>> mActiveCancel;
    std::thread mWorker;
    AIBinder_DeathRecipient* mDeathRecipient = nullptr;
};

class IrisFaceHal : public BnFace {
  public:
    IrisFaceHal();
    ~IrisFaceHal() override = default;

    ndk::ScopedAStatus getSensorProps(std::vector<SensorProps>* _aidl_return) override;
    ndk::ScopedAStatus createSession(int32_t sensorId, int32_t userId,
                                     const std::shared_ptr<ISessionCallback>& cb,
                                     std::shared_ptr<ISession>* _aidl_return) override;
    binder_status_t dump(int fd, const char** args, uint32_t numArgs) override;

  private:
    std::mutex mLock;
    std::shared_ptr<IrisSession> mSession;
    cityman::iris::IrisCamera mProbeCamera;
};

}  // namespace aidl::android::hardware::biometrics::face
