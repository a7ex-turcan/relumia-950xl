// SPDX-License-Identifier: Apache-2.0
// Lumia 950 XL (cityman): AIDL IFace V5 Iris Biometric HAL backed by live Siiri 850 nm NIR camera.
#define LOG_TAG "CitymanIrisFaceHal"

#include "FaceHal.h"

#include <android-base/properties.h>
#include <android/hardware_buffer.h>
#include <log/log.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <random>
#include <sstream>

namespace aidl::android::hardware::biometrics::face {

namespace {
constexpr int32_t kSensorId = 1;
constexpr int32_t kMaxEnrollments = 3;
constexpr int32_t kPreviewW = 480;
constexpr int32_t kPreviewH = 272;

void onBinderDied(void* cookie) {
    auto* session = static_cast<IrisSession*>(cookie);
    if (session) {
        ALOGW("Biometric client binder died; closing active Iris session");
        session->close();
    }
}

AcquiredInfo qualityToAcquired(cityman::iris::QualityResult q) {
    switch (q) {
        case cityman::iris::QualityResult::TOO_DARK:
            return AcquiredInfo::INSUFFICIENT;
        case cityman::iris::QualityResult::TOO_BRIGHT:
            return AcquiredInfo::TOO_BRIGHT;
        case cityman::iris::QualityResult::NO_IR_REFLECTION:
            return AcquiredInfo::TOO_FAR;
        case cityman::iris::QualityResult::LOW_CONTRAST:
            return AcquiredInfo::NOT_DETECTED;
        default:
            return AcquiredInfo::GOOD;
    }
}

float getMatchThreshold() {
    std::string prop = ::android::base::GetProperty("persist.vendor.cityman.iris_threshold", "0.86");
    float v = std::strtof(prop.c_str(), nullptr);
    return std::clamp(v, 0.50f, 0.99f);
}

// Proportional 1-burst AE toward the Siiri 850 nm sweet spot (~105 luma) while keeping
// exposure/gain within proven Siiri sensor limits [80..1050] / [64..420].
void adaptExposure(float roiMean, int& exposure, int& gain) {
    if (roiMean < 55.0f) {
        float scale = std::clamp(105.0f / std::max(roiMean, 12.0f), 1.25f, 2.0f);
        exposure = std::clamp(static_cast<int>(exposure * scale), 80, 1050);
        gain = std::clamp(gain + 48, 64, 420);
    } else if (roiMean > 185.0f) {
        float scale = std::clamp(105.0f / roiMean, 0.45f, 0.80f);
        exposure = std::clamp(static_cast<int>(exposure * scale), 80, 1050);
        gain = std::clamp(gain - 48, 64, 420);
    }
}
}  // namespace

IrisSession::IrisSession(int32_t sensorId, int32_t userId, std::shared_ptr<ISessionCallback> cb)
    : mSensorId(sensorId), mUserId(userId), mCb(std::move(cb)), mMatcher(userId) {
    mCamera.probeHardware();
}

IrisSession::~IrisSession() {
    cancelActiveWorker();
    if (mDeathRecipient) {
        AIBinder_DeathRecipient_delete(mDeathRecipient);
        mDeathRecipient = nullptr;
    }
}

void IrisSession::linkClientDeath() {
    if (!mCb) return;
    mDeathRecipient = AIBinder_DeathRecipient_new(onBinderDied);
    AIBinder_linkToDeath(mCb->asBinder().get(), mDeathRecipient, this);
}

void IrisSession::cancelActiveWorker() {
    std::thread toJoin;
    {
        std::lock_guard<std::mutex> lk(mWorkerLock);
        if (mActiveCancel) mActiveCancel->store(true);
        if (mWorker.joinable()) toJoin = std::move(mWorker);
    }
    if (toJoin.joinable()) toJoin.join();
    mCamera.stop();
}

bool IrisSession::checkLockoutAndNotify() {
    if (mMatcher.isPermanentlyLocked()) {
        if (mCb) {
            mCb->onLockoutPermanent();
            mCb->onError(Error::HW_UNAVAILABLE, 0);
        }
        return true;
    }
    int64_t rem = mMatcher.lockoutRemainingMs();
    if (rem > 0) {
        if (mCb) {
            mCb->onLockoutTimed(rem);
            mCb->onError(Error::UNABLE_TO_PROCESS, 0);
        }
        return true;
    }
    return false;
}

void IrisSession::renderPreviewFrame(ANativeWindow* win, const cityman::iris::IrFrame& frame) {
    if (!win || frame.width < kPreviewW || frame.height < kPreviewH || frame.y8.empty()) return;

    ANativeWindow_Buffer buf{};
    if (ANativeWindow_lock(win, &buf, nullptr) != 0 || !buf.bits) return;

    const int dstW = std::min<int>(buf.width, kPreviewW);
    const int dstH = std::min<int>(buf.height, kPreviewH);
    auto* dst32 = static_cast<uint32_t*>(buf.bits);

    for (int y = 0; y < dstH; y++) {
        const int sy = (y * frame.height) / dstH;
        const uint8_t* srcRow = frame.y8.data() + static_cast<size_t>(sy) * frame.width;
        uint32_t* dstRow = dst32 + static_cast<size_t>(y) * buf.stride;
        for (int x = 0; x < dstW; x++) {
            // Horizontal mirror for natural front-facing viewfinder
            const int sx = frame.width - 1 - ((x * frame.width) / dstW);
            uint8_t g = srcRow[sx];
            dstRow[x] = 0xff000000u | (static_cast<uint32_t>(g) << 16) |
                        (static_cast<uint32_t>(g) << 8) | static_cast<uint32_t>(g);
        }
    }
    ANativeWindow_unlockAndPost(win);
}

void IrisSession::runEnrollLoop(std::shared_ptr<std::atomic<bool>> cancelFlag,
                                ANativeWindow* previewWin) {
    struct PreviewGuard {
        ANativeWindow* w;
        ~PreviewGuard() {
            if (w) ANativeWindow_release(w);
        }
    } previewGuard{previewWin};

    if (previewWin) {
        ANativeWindow_setBuffersGeometry(previewWin, kPreviewW, kPreviewH,
                                         AHARDWAREBUFFER_FORMAT_R8G8B8X8_UNORM);
    }

    auto sendFrame = [&](AcquiredInfo info, EnrollmentStage stage) {
        if (!mCb) return;
        EnrollmentFrame ef{};
        ef.stage = stage;
        ef.data.acquiredInfo = info;
        ef.data.isCancellable = true;
        mCb->onEnrollmentFrame(ef);
    };

    sendFrame(AcquiredInfo::START, EnrollmentStage::UNKNOWN);

    int exposure = 700;
    int gain = 280;
    mCamera.setExposureGain(exposure, gain);

    if (!mCamera.start()) {
        ALOGE("Failed to start Siiri Iris camera for enrollment");
        if (mCb) mCb->onError(Error::HW_UNAVAILABLE, 0);
        return;
    }

    mCamera.setIndicatorLed(true);

    std::vector<std::array<float, cityman::iris::kDescriptorDims>> captured;

    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(20);
    bool firstFrameSent = false;

    while (!cancelFlag->load() &&
           std::chrono::steady_clock::now() < deadline &&
           static_cast<int>(captured.size()) < cityman::iris::kTemplatesPerEnrollment) {
        // 1. Respect eye-safety kernel cooldown between 850 nm IR bursts.
        int cd = mCamera.getIrCooldownMs();
        if (cd > 0) {
            int waitMs = std::min(cd + 30, 2200);
            for (int slept = 0; slept < waitMs && !cancelFlag->load(); slept += 50) {
                cityman::iris::IrFrame prev;
                if (mCamera.grabFrame(prev, 50) && previewWin) {
                    renderPreviewFrame(previewWin, prev);
                }
            }
            if (cancelFlag->load()) break;
        }

        // 2. Capture ambient IR-OFF reference frame.
        mCamera.setIrIlluminator(false, 0);
        cityman::iris::IrFrame offFrame;
        mCamera.grabFrame(offFrame, 250);
        if (!mCamera.grabFrame(offFrame, 350)) continue;
        if (!firstFrameSent) {
            firstFrameSent = true;
            sendFrame(AcquiredInfo::FIRST_FRAME_RECEIVED, EnrollmentStage::FIRST_FRAME_RECEIVED);
        }
        if (previewWin) renderPreviewFrame(previewWin, offFrame);
        if (cancelFlag->load()) break;

        // Bright-ambient guard: if room/window NIR is already saturating before IR fires,
        // step exposure down first so we don't blow out the 850 nm burst and waste a cooldown.
        if (offFrame.meanLuma > 155.0f && exposure > 120) {
            exposure = std::max(80, exposure / 2);
            gain = std::max(64, gain - 64);
            mCamera.setExposureGain(exposure, gain);
            mCamera.grabFrame(offFrame, 250);
            mCamera.grabFrame(offFrame, 250);
            if (previewWin) renderPreviewFrame(previewWin, offFrame);
        }

        // 3. Synchronize to a fresh frame boundary and fire a minimal eye-safe 850 nm IR burst
        // (1 transition + 2 lit frames = ~95 ms, strictly below the 220 ms HW safety timer).
        // Turn IR OFF immediately after capture so feature extraction runs with IR already off.
        mCamera.drainFrames(4);
        if (!mCamera.setIrIlluminator(true, 8)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            continue;
        }

        cityman::iris::IrFrame transF, litA, litB;
        mCamera.grabFrame(transF, 220);
        bool okA = !cancelFlag->load() && mCamera.grabFrame(litA, 220);
        bool okB = !cancelFlag->load() && mCamera.grabFrame(litB, 220);
        mCamera.setIrIlluminator(false, 0);

        // Pick the better-illuminated frame (higher mean luma = settled IR exposure).
        cityman::iris::IrFrame* bestOn = nullptr;
        if (okA && okB) {
            bestOn = (litB.meanLuma >= litA.meanLuma) ? &litB : &litA;
        } else if (okA) {
            bestOn = &litA;
        } else if (okB) {
            bestOn = &litB;
        }

        bool gotGood = false;
        if (bestOn && !cancelFlag->load()) {
            if (previewWin) renderPreviewFrame(previewWin, *bestOn);

            cityman::iris::IrisDescriptor desc;
            auto qr = cityman::iris::IrisMatcher::extractDescriptor(*bestOn, offFrame, desc);
            {
                std::lock_guard<std::mutex> lk(mStateLock);
                mLastIrDelta = desc.irDelta;
            }
            if (qr == cityman::iris::QualityResult::TOO_DARK ||
                qr == cityman::iris::QualityResult::TOO_BRIGHT) {
                adaptExposure(desc.roiMean, exposure, gain);
                mCamera.setExposureGain(exposure, gain);
                sendFrame(qualityToAcquired(qr), EnrollmentStage::WAITING_FOR_CENTERING);
            } else if (qr != cityman::iris::QualityResult::OK) {
                adaptExposure(desc.roiMean, exposure, gain);
                mCamera.setExposureGain(exposure, gain);
                sendFrame(qualityToAcquired(qr), EnrollmentStage::WAITING_FOR_CENTERING);
            } else {
                adaptExposure(desc.roiMean, exposure, gain);
                mCamera.setExposureGain(exposure, gain);
                captured.push_back(desc.vec);
                gotGood = true;
                int remaining =
                        cityman::iris::kTemplatesPerEnrollment - static_cast<int>(captured.size());
                ALOGI("Iris enroll capture %zu/%d (irDelta=%.1f sharp=%.1f roiMean=%.1f)",
                      captured.size(), cityman::iris::kTemplatesPerEnrollment, desc.irDelta,
                      desc.sharpness, desc.roiMean);
                if (remaining > 0) {
                    sendFrame(AcquiredInfo::GOOD, EnrollmentStage::HOLD_STILL_IN_CENTER);
                    if (mCb) mCb->onEnrollmentProgress(0, remaining);
                }
            }
        }
        if (!gotGood && !cancelFlag->load()) {
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
    }

    mCamera.stop();

    if (cancelFlag->load()) {
        if (mCb) mCb->onError(Error::CANCELED, 0);
        return;
    }

    if (static_cast<int>(captured.size()) >= cityman::iris::kTemplatesPerEnrollment) {
        int32_t newId = 0;
        {
            std::lock_guard<std::mutex> lk(mStateLock);
            newId = mMatcher.addEnrollment(captured);
        }
        sendFrame(AcquiredInfo::GOOD, EnrollmentStage::ENROLLMENT_FINISHED);
        if (mCb) mCb->onEnrollmentProgress(newId, 0);
        ALOGI("Iris enrollment complete: id=%d user=%d", newId, mUserId);
    } else {
        if (mCb) mCb->onError(Error::TIMEOUT, 0);
    }
}

void IrisSession::runAuthenticateLoop(std::shared_ptr<std::atomic<bool>> cancelFlag,
                                      int64_t operationId, bool detectOnly) {
    auto sendAuthFrame = [&](AcquiredInfo info) {
        if (!mCb) return;
        AuthenticationFrame af{};
        af.data.acquiredInfo = info;
        af.data.isCancellable = true;
        mCb->onAuthenticationFrame(af);
    };

    sendAuthFrame(AcquiredInfo::START);

    if (!detectOnly) {
        std::lock_guard<std::mutex> lk(mStateLock);
        if (checkLockoutAndNotify()) return;
        if (mMatcher.enrollmentIds().empty()) {
            if (mCb) mCb->onError(Error::UNABLE_TO_PROCESS, 0);
            return;
        }
    }

    int exposure = 700;
    int gain = 280;
    mCamera.setExposureGain(exposure, gain);

    if (!mCamera.start()) {
        ALOGE("Failed to start Siiri Iris camera for authentication");
        if (mCb) mCb->onError(Error::HW_UNAVAILABLE, 0);
        return;
    }

    mCamera.setIndicatorLed(true);

    const float threshold = getMatchThreshold();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    bool firstFrameSent = false;
    bool matched = false;
    int32_t matchedId = -1;
    int validAttempts = 0;

    while (!cancelFlag->load() && std::chrono::steady_clock::now() < deadline && !matched) {
        int cd = mCamera.getIrCooldownMs();
        if (cd > 0) {
            int waitMs = std::min(cd + 30, 2200);
            for (int slept = 0; slept < waitMs && !cancelFlag->load(); slept += 50) {
                std::this_thread::sleep_for(std::chrono::milliseconds(50));
            }
            if (cancelFlag->load()) break;
        }

        // Ambient IR-OFF reference frame
        mCamera.setIrIlluminator(false, 0);
        cityman::iris::IrFrame offFrame;
        mCamera.grabFrame(offFrame, 250);
        if (!mCamera.grabFrame(offFrame, 350)) continue;
        if (!firstFrameSent) {
            firstFrameSent = true;
            sendAuthFrame(AcquiredInfo::FIRST_FRAME_RECEIVED);
        }
        if (cancelFlag->load()) break;

        // Pre-burst bright ambient guard so sunlit / bright office scenes converge immediately.
        if (offFrame.meanLuma > 155.0f && exposure > 120) {
            exposure = std::max(80, exposure / 2);
            gain = std::max(64, gain - 64);
            mCamera.setExposureGain(exposure, gain);
            mCamera.grabFrame(offFrame, 250);
            mCamera.grabFrame(offFrame, 250);
        }

        // Synchronize to a fresh frame boundary and fire a minimal eye-safe 850 nm IR burst
        // (~95 ms total, strictly below the 220 ms PMI8994 HW safety timer).
        // Turn IR OFF immediately after capture before running feature extraction & matching.
        mCamera.drainFrames(4);
        if (!mCamera.setIrIlluminator(true, 8)) {
            std::this_thread::sleep_for(std::chrono::milliseconds(150));
            continue;
        }

        cityman::iris::IrFrame transF, litA, litB;
        mCamera.grabFrame(transF, 220);
        bool okA = !cancelFlag->load() && mCamera.grabFrame(litA, 220);
        bool okB = !cancelFlag->load() && mCamera.grabFrame(litB, 220);
        mCamera.setIrIlluminator(false, 0);

        // Evaluate the two captured frames offline (best-lit first).
        cityman::iris::IrFrame* frames[2] = {nullptr, nullptr};
        int nFrames = 0;
        if (okA && okB) {
            if (litB.meanLuma >= litA.meanLuma) {
                frames[0] = &litB;
                frames[1] = &litA;
            } else {
                frames[0] = &litA;
                frames[1] = &litB;
            }
            nFrames = 2;
        } else if (okA) {
            frames[0] = &litA;
            nFrames = 1;
        } else if (okB) {
            frames[0] = &litB;
            nFrames = 1;
        }

        for (int f = 0; f < nFrames && !cancelFlag->load() && !matched; f++) {
            cityman::iris::IrisDescriptor desc;
            auto qr = cityman::iris::IrisMatcher::extractDescriptor(*frames[f], offFrame, desc);
            {
                std::lock_guard<std::mutex> lk(mStateLock);
                mLastIrDelta = desc.irDelta;
            }
            if (f == 0) {
                adaptExposure(desc.roiMean, exposure, gain);
                mCamera.setExposureGain(exposure, gain);
            }
            if (qr != cityman::iris::QualityResult::OK) {
                sendAuthFrame(qualityToAcquired(qr));
                continue;
            }

            if (detectOnly) {
                matched = true;
                break;
            }

            float score = 0.0f;
            int32_t id = -1;
            {
                std::lock_guard<std::mutex> lk(mStateLock);
                id = mMatcher.match(desc, threshold, &score);
                mLastMatchScore = score;
            }
            validAttempts++;
            if (id > 0) {
                matched = true;
                matchedId = id;
                break;
            }
            if (validAttempts >= 4) break;
        }

        if (!detectOnly && validAttempts >= 4) break;
    }

    mCamera.stop();

    if (cancelFlag->load()) {
        if (mCb) mCb->onError(Error::CANCELED, 0);
        return;
    }

    if (detectOnly) {
        if (matched) {
            if (mCb) mCb->onInteractionDetected();
        } else {
            if (mCb) mCb->onError(Error::TIMEOUT, 0);
        }
        return;
    }

    if (matched) {
        {
            std::lock_guard<std::mutex> lk(mStateLock);
            mMatcher.resetLockout();
        }
        keymaster::HardwareAuthToken hat{};
        hat.challenge = operationId;
        hat.userId = mUserId;
        hat.authenticatorId = 0; // Class 2 WEAK per AIDL spec
        hat.authenticatorType = keymaster::HardwareAuthenticatorType::NONE;
        hat.timestamp.milliSeconds =
                std::chrono::duration_cast<std::chrono::milliseconds>(
                        std::chrono::steady_clock::now().time_since_epoch())
                        .count();
        if (mCb) {
            AuthenticateSuccess res{};
            res.enrollmentId = matchedId;
            res.hat = std::move(hat);
            mCb->onAuthenticationSucceededWithResult(res);
        }
        ALOGI("Iris authentication succeeded (id=%d user=%d)", matchedId, mUserId);
    } else if (validAttempts > 0) {
        bool lockedTimed = false;
        bool lockedPerm = false;
        int64_t rem = 0;
        {
            std::lock_guard<std::mutex> lk(mStateLock);
            mMatcher.recordFailure();
            lockedPerm = mMatcher.isPermanentlyLocked();
            rem = mMatcher.lockoutRemainingMs();
            lockedTimed = (rem > 0);
        }
        if (mCb) {
            mCb->onAuthenticationFailed();
            if (lockedPerm) {
                mCb->onLockoutPermanent();
                mCb->onError(Error::HW_UNAVAILABLE, 0);
            } else if (lockedTimed) {
                mCb->onLockoutTimed(rem);
                mCb->onError(Error::UNABLE_TO_PROCESS, 0);
            }
        }
    } else {
        if (mCb) mCb->onError(Error::TIMEOUT, 0);
    }
}

ndk::ScopedAStatus IrisSession::generateChallenge() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    int64_t challenge = static_cast<int64_t>(gen() & 0x7fffffffffffffffULL);
    if (challenge == 0) challenge = 1;
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        mActiveChallenges.push_back(challenge);
        if (mActiveChallenges.size() > 8) mActiveChallenges.erase(mActiveChallenges.begin());
    }
    if (mCb) mCb->onChallengeGenerated(challenge);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::revokeChallenge(int64_t challenge) {
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        mActiveChallenges.erase(
                std::remove(mActiveChallenges.begin(), mActiveChallenges.end(), challenge),
                mActiveChallenges.end());
    }
    if (mCb) mCb->onChallengeRevoked(challenge);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::getEnrollmentConfig(
        EnrollmentType /*enrollmentType*/,
        std::vector<EnrollmentStageConfig>* _aidl_return) {
    _aidl_return->clear();
    EnrollmentStageConfig c1{};
    c1.stage = EnrollmentStage::FIRST_FRAME_RECEIVED;
    EnrollmentStageConfig c2{};
    c2.stage = EnrollmentStage::WAITING_FOR_CENTERING;
    EnrollmentStageConfig c3{};
    c3.stage = EnrollmentStage::HOLD_STILL_IN_CENTER;
    EnrollmentStageConfig c4{};
    c4.stage = EnrollmentStage::ENROLLMENT_FINISHED;
    *_aidl_return = {c1, c2, c3, c4};
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::enroll(
        const keymaster::HardwareAuthToken& /*hat*/,
        EnrollmentType /*enrollmentType*/,
        const std::vector<Feature>& /*features*/,
        const std::optional<NativeHandle>& /*previewSurface*/,
        std::shared_ptr<common::ICancellationSignal>* _aidl_return) {
    cancelActiveWorker();
    auto flag = std::make_shared<std::atomic<bool>>(false);
    *_aidl_return = ndk::SharedRefBase::make<IrisCancellationSignal>(flag);
    std::lock_guard<std::mutex> lk(mWorkerLock);
    mActiveCancel = flag;
    mWorker = std::thread(&IrisSession::runEnrollLoop, this, flag, nullptr);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::enrollWithContext(
        const keymaster::HardwareAuthToken& hat, EnrollmentType enrollmentType,
        const std::vector<Feature>& features,
        const std::optional<NativeHandle>& previewSurface,
        const common::OperationContext& /*context*/,
        std::shared_ptr<common::ICancellationSignal>* _aidl_return) {
    return enroll(hat, enrollmentType, features, previewSurface, _aidl_return);
}

ndk::ScopedAStatus IrisSession::enrollWithOptions(
        const FaceEnrollOptions& options,
        std::shared_ptr<common::ICancellationSignal>* _aidl_return) {
    cancelActiveWorker();
    ANativeWindow* previewWin = nullptr;
    if (options.surfacePreview.has_value() && options.surfacePreview->get() != nullptr) {
        previewWin = options.surfacePreview->get();
        ANativeWindow_acquire(previewWin);
    }
    auto flag = std::make_shared<std::atomic<bool>>(false);
    *_aidl_return = ndk::SharedRefBase::make<IrisCancellationSignal>(flag);
    std::lock_guard<std::mutex> lk(mWorkerLock);
    mActiveCancel = flag;
    mWorker = std::thread(&IrisSession::runEnrollLoop, this, flag, previewWin);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::authenticate(
        int64_t operationId,
        std::shared_ptr<common::ICancellationSignal>* _aidl_return) {
    cancelActiveWorker();
    auto flag = std::make_shared<std::atomic<bool>>(false);
    *_aidl_return = ndk::SharedRefBase::make<IrisCancellationSignal>(flag);
    std::lock_guard<std::mutex> lk(mWorkerLock);
    mActiveCancel = flag;
    mWorker = std::thread(&IrisSession::runAuthenticateLoop, this, flag, operationId, false);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::authenticateWithContext(
        int64_t operationId, const common::OperationContext& /*context*/,
        std::shared_ptr<common::ICancellationSignal>* _aidl_return) {
    return authenticate(operationId, _aidl_return);
}

ndk::ScopedAStatus IrisSession::detectInteraction(
        std::shared_ptr<common::ICancellationSignal>* _aidl_return) {
    cancelActiveWorker();
    auto flag = std::make_shared<std::atomic<bool>>(false);
    *_aidl_return = ndk::SharedRefBase::make<IrisCancellationSignal>(flag);
    std::lock_guard<std::mutex> lk(mWorkerLock);
    mActiveCancel = flag;
    mWorker = std::thread(&IrisSession::runAuthenticateLoop, this, flag, 0, true);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::detectInteractionWithContext(
        const common::OperationContext& /*context*/,
        std::shared_ptr<common::ICancellationSignal>* _aidl_return) {
    return detectInteraction(_aidl_return);
}

ndk::ScopedAStatus IrisSession::enumerateEnrollments() {
    std::vector<int32_t> ids;
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        ids = mMatcher.enrollmentIds();
    }
    if (mCb) mCb->onEnrollmentsEnumerated(ids);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::removeEnrollments(const std::vector<int32_t>& enrollmentIds) {
    std::vector<int32_t> removed;
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        removed = mMatcher.removeEnrollments(enrollmentIds);
    }
    if (mCb) mCb->onEnrollmentsRemoved(removed);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::getFeatures() {
    std::vector<Feature> feats;
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        feats = mEnabledFeatures;
    }
    if (mCb) mCb->onFeaturesRetrieved(feats);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::setFeature(const keymaster::HardwareAuthToken& /*hat*/,
                                           Feature feature, bool enabled) {
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        auto it = std::find(mEnabledFeatures.begin(), mEnabledFeatures.end(), feature);
        if (enabled && it == mEnabledFeatures.end()) {
            mEnabledFeatures.push_back(feature);
        } else if (!enabled && it != mEnabledFeatures.end()) {
            mEnabledFeatures.erase(it);
        }
    }
    if (mCb) mCb->onFeatureSet(feature);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::getAuthenticatorId() {
    // Class 2 WEAK returns 0 per AIDL IFace specification
    if (mCb) mCb->onAuthenticatorIdRetrieved(0);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::invalidateAuthenticatorId() {
    int64_t newId = 0;
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        newId = mMatcher.regenerateAuthenticatorId();
        mMatcher.save();
    }
    if (mCb) mCb->onAuthenticatorIdInvalidated(newId);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::resetLockout(const keymaster::HardwareAuthToken& /*hat*/) {
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        mMatcher.resetLockout();
    }
    if (mCb) mCb->onLockoutCleared();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::onContextChanged(const common::OperationContext& /*context*/) {
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisSession::close() {
    cancelActiveWorker();
    bool wasClosed = false;
    {
        std::lock_guard<std::mutex> lk(mStateLock);
        wasClosed = mClosed;
        mClosed = true;
    }
    if (!wasClosed && mCb) {
        mCb->onSessionClosed();
    }
    return ndk::ScopedAStatus::ok();
}

std::string IrisSession::dumpSummary() {
    std::lock_guard<std::mutex> lk(mStateLock);
    std::ostringstream os;
    os << "Session(sensor=" << mSensorId << ", user=" << mUserId
       << ", enrolled=" << mMatcher.enrollmentIds().size()
       << ", failed=" << mMatcher.failedAttempts()
       << ", lastIrDelta=" << mLastIrDelta
       << ", lastScore=" << mLastMatchScore
       << ", " << mCamera.statusSummary() << ")";
    return os.str();
}

IrisFaceHal::IrisFaceHal() {
    mProbeCamera.probeHardware();
}

ndk::ScopedAStatus IrisFaceHal::getSensorProps(std::vector<SensorProps>* _aidl_return) {
    common::ComponentInfo hw{};
    hw.componentId = "irisCamera";
    hw.hardwareVersion = "microsoft/siiri-0861/pmi8994-850nm";
    hw.firmwareVersion = "1.0";
    hw.serialNumber = "cityman-iris";

    common::ComponentInfo sw{};
    sw.componentId = "matchingAlgorithm";
    sw.softwareVersion = "cityman-nir-hog-v1";

    common::CommonProps cp{};
    cp.sensorId = kSensorId;
    cp.sensorStrength = common::SensorStrength::WEAK;
    cp.maxEnrollmentsPerUser = kMaxEnrollments;
    cp.componentInfo = {std::move(hw), std::move(sw)};

    SensorProps props{};
    props.commonProps = std::move(cp);
    props.sensorType = FaceSensorType::IR;
    props.halControlsPreview = true;
    props.previewDisplayId = 0;
    props.enrollPreviewWidth = kPreviewW;
    props.enrollPreviewHeight = kPreviewH;
    props.enrollTranslationX = 0.0f;
    props.enrollTranslationY = 0.0f;
    props.enrollPreviewScale = 1.0f;
    props.supportsDetectInteraction = true;

    *_aidl_return = {std::move(props)};
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus IrisFaceHal::createSession(int32_t sensorId, int32_t userId,
                                              const std::shared_ptr<ISessionCallback>& cb,
                                              std::shared_ptr<ISession>* _aidl_return) {
    std::lock_guard<std::mutex> lk(mLock);
    if (mSession) {
        mSession->close();
    }
    mSession = ndk::SharedRefBase::make<IrisSession>(sensorId, userId, cb);
    mSession->linkClientDeath();
    *_aidl_return = mSession;
    ALOGI("Created Iris IFace session: sensorId=%d userId=%d", sensorId, userId);
    return ndk::ScopedAStatus::ok();
}

binder_status_t IrisFaceHal::dump(int fd, const char** args, uint32_t numArgs) {
    if (fd < 0) return STATUS_BAD_VALUE;
    std::lock_guard<std::mutex> lk(mLock);
    mProbeCamera.probeHardware();
    dprintf(fd, "Cityman 850nm NIR Iris IFace HAL (Siiri 0x0861 + PMI8994 FLHT)\n");
    dprintf(fd, "  hardware: %s\n", mProbeCamera.statusSummary().c_str());
    if (mSession) {
        dprintf(fd, "  active:   %s\n", mSession->dumpSummary().c_str());
    } else {
        dprintf(fd, "  active:   none\n");
    }
    bool runSelfTest = (numArgs > 0 && args && args[0] && std::strcmp(args[0], "selftest") == 0);
    if (runSelfTest) {
        dprintf(fd, "  selftest: starting live Siiri NIR + eye-safe 850nm IR differential check...\n");
        // Respect any residual eye-safety cooldown from a previous pulse before starting.
        mProbeCamera.waitIrCooldown(2500);
        // Program exposure/gain BEFORE STREAMON so Siiri applies them cleanly pre-stream.
        mProbeCamera.setExposureGain(750, 300);
        if (!mProbeCamera.start()) {
            dprintf(fd, "  selftest: FAILED to start Siiri camera pipeline\n");
        } else {
            mProbeCamera.setIndicatorLed(true);
            cityman::iris::IrFrame offF, onF;
            mProbeCamera.grabFrame(offF, 600);
            bool okOff = mProbeCamera.grabFrame(offF, 600);
            // Synchronize to frame boundary before turning on the 850 nm IR LED so both
            // transition + illuminated frames complete in ~66-100 ms (< 220 ms HW safety timer).
            mProbeCamera.drainFrames(4);
            bool okIr = mProbeCamera.setIrIlluminator(true, 8);
            bool okOn = false;
            if (okIr) {
                cityman::iris::IrFrame transF;
                mProbeCamera.grabFrame(transF, 400);
                okOn = mProbeCamera.grabFrame(onF, 400);
                // If exposure started right before IR settled, grab one more illuminated frame
                // (~100 ms total IR ON, still < 220 ms HW safety cutoff).
                if (okOn && (onF.meanLuma - offF.meanLuma) < 15.0f) {
                    cityman::iris::IrFrame secondF;
                    if (mProbeCamera.grabFrame(secondF, 400) &&
                        secondF.meanLuma > onF.meanLuma) {
                        onF = std::move(secondF);
                    }
                }
                mProbeCamera.setIrIlluminator(false, 0);
            }
            mProbeCamera.stop();
            cityman::iris::IrisDescriptor desc;
            auto qr = (okOff && okOn)
                          ? cityman::iris::IrisMatcher::extractDescriptor(onF, offF, desc)
                          : cityman::iris::QualityResult::LOW_CONTRAST;
            dprintf(fd,
                    "  selftest: okOff=%d(mean=%.1f) okIr=%d okOn=%d(mean=%.1f) "
                    "irDelta=%.1f sharp=%.1f qr=%d fault=%s cooldown_ms=%d\n",
                    okOff ? 1 : 0, offF.meanLuma, okIr ? 1 : 0, okOn ? 1 : 0, onF.meanLuma,
                    desc.irDelta, desc.sharpness, static_cast<int>(qr),
                    mProbeCamera.getIrFaultHex().c_str(), mProbeCamera.getIrCooldownMs());
        }
    }
    fsync(fd);
    return STATUS_OK;
}

}  // namespace aidl::android::hardware::biometrics::face
