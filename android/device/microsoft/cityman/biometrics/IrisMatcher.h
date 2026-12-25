// SPDX-License-Identifier: Apache-2.0
// Lumia 950 XL (cityman): Near-IR Iris feature extraction, anti-spoof differential check,
// cosine template matching, and private per-user template & lockout persistence.
#pragma once

#include "IrisCamera.h"

#include <array>
#include <cstdint>
#include <string>
#include <vector>

namespace cityman::iris {

constexpr size_t kDescriptorDims = 256;
constexpr int kTemplatesPerEnrollment = 4;

struct IrisDescriptor {
    std::array<float, kDescriptorDims> vec{};
    float irDelta = 0.0f;
    float sharpness = 0.0f;
    float roiMean = 0.0f;
};

struct IrisEnrollment {
    int32_t id = 0;
    std::vector<std::array<float, kDescriptorDims>> templates;
};

enum class QualityResult {
    OK,
    TOO_DARK,
    TOO_BRIGHT,
    NO_IR_REFLECTION,
    LOW_CONTRAST,
};

class IrisMatcher {
  public:
    explicit IrisMatcher(int32_t userId);

    // Extracts a normalized 256-dim NIR eye/iris HOG + radial texture descriptor
    // from an IR-illuminated frame paired with an ambient IR-OFF reference frame.
    static QualityResult extractDescriptor(const IrFrame& irOn, const IrFrame& irOff,
                                           IrisDescriptor& out);

    static float similarity(const std::array<float, kDescriptorDims>& a,
                            const std::array<float, kDescriptorDims>& b);

    // Enrollment storage (/data/vendor/cityman_iris/user_<uid>.bin, mode 0600).
    bool load();
    bool save() const;

    std::vector<int32_t> enrollmentIds() const;
    int32_t addEnrollment(const std::vector<std::array<float, kDescriptorDims>>& templates);
    std::vector<int32_t> removeEnrollments(const std::vector<int32_t>& ids);
    int32_t match(const IrisDescriptor& probe, float threshold, float* bestScoreOut = nullptr) const;

    // Lockout tracking (5 fails -> 30 s timed lockout, 20 fails -> permanent lockout).
    int32_t failedAttempts() const { return mFailedAttempts; }
    int64_t lockoutRemainingMs() const;
    bool isPermanentlyLocked() const { return mFailedAttempts >= 20; }
    void recordFailure();
    void resetLockout();

    int64_t authenticatorId() const { return mAuthenticatorId; }
    int64_t regenerateAuthenticatorId();

  private:
    std::string storagePath() const;
    int32_t mUserId = 0;
    int32_t mFailedAttempts = 0;
    int64_t mLockoutUntilMs = 0;
    int64_t mAuthenticatorId = 1;
    std::vector<IrisEnrollment> mEnrollments;
};

}  // namespace cityman::iris
