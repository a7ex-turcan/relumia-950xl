// SPDX-License-Identifier: Apache-2.0
// Lumia 950 XL (cityman): Near-IR Iris feature extraction, anti-spoof differential check,
// cosine template matching, and private per-user template & lockout persistence.
#define LOG_TAG "CitymanIrisMatcher"

#include "IrisMatcher.h"

#include <fcntl.h>
#include <log/log.h>
#include <sys/stat.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <random>

namespace cityman::iris {

namespace {
constexpr uint32_t kStorageMagic = 0x43495253; // "CIRS"
constexpr uint32_t kStorageVersion = 1;
constexpr const char* kStorageDir = "/data/vendor/cityman_iris";

int64_t nowMonotonicMs() {
    using namespace std::chrono;
    return duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count();
}
}  // namespace

IrisMatcher::IrisMatcher(int32_t userId) : mUserId(userId) {
    load();
}

std::string IrisMatcher::storagePath() const {
    return std::string(kStorageDir) + "/user_" + std::to_string(mUserId) + ".bin";
}

QualityResult IrisMatcher::extractDescriptor(const IrFrame& irOn, const IrFrame& irOff,
                                             IrisDescriptor& out) {
    out = {};
    if (irOn.width < 64 || irOn.height < 64 || irOn.y8.size() < static_cast<size_t>(irOn.width * irOn.height)) {
        return QualityResult::LOW_CONTRAST;
    }

    // W10M OEM\MMO\Camera\tertiary\cropWidthLeft = 300 (at 1920 -> 150 at 960x544).
    // Nominal optically-aligned eye band (512x256 in 960x544 space).
    const int roiW = std::min(512, irOn.width - 16);
    const int roiH = std::min(256, irOn.height - 16);
    const int nomX = std::clamp(150 + (irOn.width - 150 - roiW) / 2, 4, irOn.width - roiW - 4);
    const int nomY = std::clamp((irOn.height - roiH) / 2, 4, irOn.height - roiH - 4);

    // 1. Fast IR-reflection centroid tracking (stride 4, ~0.3 ms) inside the eye band
    //    so natural +/-3 cm holding offsets stay aligned to the 8x4 HOG grid.
    const bool hasOff = (irOff.width == irOn.width && irOff.height == irOn.height &&
                         irOff.y8.size() == irOn.y8.size());
    int roiX = nomX;
    int roiY = nomY;
    if (hasOff) {
        const int srchX0 = std::max(4, nomX - 48);
        const int srchY0 = std::max(4, nomY - 32);
        const int srchX1 = std::min(irOn.width - 4, nomX + roiW + 48);
        const int srchY1 = std::min(irOn.height - 4, nomY + roiH + 32);
        double wSum = 0.0;
        double wx = 0.0;
        double wy = 0.0;
        for (int y = srchY0; y < srchY1; y += 4) {
            const uint8_t* pOn = irOn.y8.data() + y * irOn.width;
            const uint8_t* pOff = irOff.y8.data() + y * irOff.width;
            for (int x = srchX0; x < srchX1; x += 4) {
                if (pOn[x] >= 252) continue; // ignore specular highlights / glasses glare
                int d = static_cast<int>(pOn[x]) - static_cast<int>(pOff[x]);
                if (d > 10) {
                    double w = static_cast<double>(d);
                    wSum += w;
                    wx += w * x;
                    wy += w * y;
                }
            }
        }
        if (wSum > 500.0) {
            int cx = static_cast<int>(wx / wSum);
            int cy = static_cast<int>(wy / wSum);
            int dx = std::clamp(cx - (nomX + roiW / 2), -48, 48);
            int dy = std::clamp(cy - (nomY + roiH / 2), -32, 32);
            roiX = std::clamp(nomX + dx, 4, irOn.width - roiW - 4);
            roiY = std::clamp(nomY + dy, 4, irOn.height - roiH - 4);
        }
    }

    // 2. Compute ROI mean + active 850 nm IR-ON minus IR-OFF differential (anti-spoof).
    double onSum = 0.0;
    double diffSum = 0.0;
    double validPix = 0.0;
    for (int y = roiY; y < roiY + roiH; y++) {
        const uint8_t* pOn = irOn.y8.data() + y * irOn.width;
        const uint8_t* pOff = hasOff ? (irOff.y8.data() + y * irOff.width) : nullptr;
        for (int x = roiX; x < roiX + roiW; x++) {
            onSum += pOn[x];
            if (pOff && pOn[x] < 252) {
                diffSum += std::max(0, static_cast<int>(pOn[x]) - static_cast<int>(pOff[x]));
                validPix += 1.0;
            }
        }
    }
    const double nPix = static_cast<double>(roiW) * roiH;
    out.roiMean = static_cast<float>(onSum / nPix);
    out.irDelta = hasOff ? static_cast<float>(diffSum / std::max(1.0, validPix)) : out.roiMean;

    if (out.roiMean < 18.0f) return QualityResult::TOO_DARK;
    if (out.roiMean > 242.0f) return QualityResult::TOO_BRIGHT;
    if (hasOff && out.irDelta < 6.0f) return QualityResult::NO_IR_REFLECTION;

    // 2. Build 8x4 spatial grid of 8-orientation Sobel gradient histograms (8*4*8 = 256 dims)
    //    computed on the IR-differential image (suppresses ambient visible/thermal background!).
    constexpr int kGridX = 8;
    constexpr int kGridY = 4;
    constexpr int kBins = 8;
    const int cellW = roiW / kGridX;
    const int cellH = roiH / kGridY;

    std::array<float, kDescriptorDims> hist{};
    double gradEnergy = 0.0;

    auto sample = [&](int x, int y) -> float {
        float v = static_cast<float>(irOn.y8[y * irOn.width + x]);
        if (hasOff) {
            float off = static_cast<float>(irOff.y8[y * irOff.width + x]);
            v = std::max(0.0f, v - 0.95f * off);
        }
        return v;
    };

    for (int gy = 0; gy < kGridY; gy++) {
        for (int gx = 0; gx < kGridX; gx++) {
            const int x0 = roiX + gx * cellW;
            const int y0 = roiY + gy * cellH;
            const int base = (gy * kGridX + gx) * kBins;
            for (int y = y0 + 1; y < y0 + cellH - 1; y += 2) {
                for (int x = x0 + 1; x < x0 + cellW - 1; x += 2) {
                    float dx = (sample(x + 1, y - 1) + 2.0f * sample(x + 1, y) + sample(x + 1, y + 1)) -
                               (sample(x - 1, y - 1) + 2.0f * sample(x - 1, y) + sample(x - 1, y + 1));
                    float dy = (sample(x - 1, y + 1) + 2.0f * sample(x, y + 1) + sample(x + 1, y + 1)) -
                               (sample(x - 1, y - 1) + 2.0f * sample(x, y - 1) + sample(x + 1, y - 1));
                    float mag = std::sqrt(dx * dx + dy * dy);
                    gradEnergy += mag;
                    if (mag < 2.0f) continue;
                    float ang = std::atan2(dy, dx); // -pi..pi
                    if (ang < 0.0f) ang += 3.14159265f; // unsigned orientation 0..pi
                    int bin = static_cast<int>(ang * (kBins / 3.14159265f)) % kBins;
                    hist[base + bin] += mag;
                }
            }
        }
    }

    out.sharpness = static_cast<float>(gradEnergy / (nPix * 0.25));
    if (out.sharpness < 6.0f) return QualityResult::LOW_CONTRAST;

    // L2-normalize each 8-bin cell then globally L2-normalize (illumination invariant).
    double globalNormSq = 0.0;
    for (int c = 0; c < kGridX * kGridY; c++) {
        double cellSq = 1e-6;
        for (int b = 0; b < kBins; b++) {
            float v = hist[c * kBins + b];
            cellSq += static_cast<double>(v) * v;
        }
        float inv = static_cast<float>(1.0 / std::sqrt(cellSq));
        for (int b = 0; b < kBins; b++) {
            float v = hist[c * kBins + b] * inv;
            out.vec[c * kBins + b] = v;
            globalNormSq += static_cast<double>(v) * v;
        }
    }
    float gInv = static_cast<float>(1.0 / std::sqrt(globalNormSq + 1e-6));
    for (float& v : out.vec) v *= gInv;
    return QualityResult::OK;
}

float IrisMatcher::similarity(const std::array<float, kDescriptorDims>& a,
                              const std::array<float, kDescriptorDims>& b) {
    double dot = 0.0;
    for (size_t i = 0; i < kDescriptorDims; i++) {
        dot += static_cast<double>(a[i]) * b[i];
    }
    return static_cast<float>(dot);
}

bool IrisMatcher::load() {
    mEnrollments.clear();
    int fd = open(storagePath().c_str(), O_RDONLY);
    if (fd < 0) return false;

    uint32_t hdr[5] = {};
    if (read(fd, hdr, sizeof(hdr)) != sizeof(hdr) ||
        hdr[0] != kStorageMagic || hdr[1] != kStorageVersion) {
        close(fd);
        return false;
    }
    mFailedAttempts = static_cast<int32_t>(hdr[2]);
    uint32_t nEnroll = hdr[3];
    if (nEnroll > 16) nEnroll = 16;

    if (read(fd, &mAuthenticatorId, sizeof(mAuthenticatorId)) != sizeof(mAuthenticatorId)) {
        close(fd);
        return false;
    }

    for (uint32_t i = 0; i < nEnroll; i++) {
        int32_t id = 0;
        uint32_t nTpl = 0;
        if (read(fd, &id, sizeof(id)) != sizeof(id) ||
            read(fd, &nTpl, sizeof(nTpl)) != sizeof(nTpl) || nTpl > 16) {
            break;
        }
        IrisEnrollment e;
        e.id = id;
        e.templates.resize(nTpl);
        for (uint32_t t = 0; t < nTpl; t++) {
            size_t bytes = sizeof(float) * kDescriptorDims;
            if (read(fd, e.templates[t].data(), bytes) != static_cast<ssize_t>(bytes)) {
                e.templates.resize(t);
                break;
            }
        }
        if (!e.templates.empty()) mEnrollments.push_back(std::move(e));
    }
    close(fd);
    return true;
}

bool IrisMatcher::save() const {
    mkdir(kStorageDir, 0700);
    std::string tmp = storagePath() + ".tmp";
    int fd = open(tmp.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0) {
        ALOGE("Cannot write %s", tmp.c_str());
        return false;
    }

    uint32_t hdr[5] = {
        kStorageMagic,
        kStorageVersion,
        static_cast<uint32_t>(mFailedAttempts),
        static_cast<uint32_t>(mEnrollments.size()),
        0,
    };
    bool ok = (write(fd, hdr, sizeof(hdr)) == sizeof(hdr)) &&
              (write(fd, &mAuthenticatorId, sizeof(mAuthenticatorId)) == sizeof(mAuthenticatorId));
    for (const auto& e : mEnrollments) {
        if (!ok) break;
        uint32_t nTpl = static_cast<uint32_t>(e.templates.size());
        ok = (write(fd, &e.id, sizeof(e.id)) == sizeof(e.id)) &&
             (write(fd, &nTpl, sizeof(nTpl)) == sizeof(nTpl));
        for (const auto& tpl : e.templates) {
            size_t bytes = sizeof(float) * kDescriptorDims;
            if (write(fd, tpl.data(), bytes) != static_cast<ssize_t>(bytes)) {
                ok = false;
                break;
            }
        }
    }
    fsync(fd);
    close(fd);
    if (!ok) {
        unlink(tmp.c_str());
        return false;
    }
    return rename(tmp.c_str(), storagePath().c_str()) == 0;
}

std::vector<int32_t> IrisMatcher::enrollmentIds() const {
    std::vector<int32_t> ids;
    ids.reserve(mEnrollments.size());
    for (const auto& e : mEnrollments) ids.push_back(e.id);
    return ids;
}

int32_t IrisMatcher::addEnrollment(const std::vector<std::array<float, kDescriptorDims>>& templates) {
    int32_t nextId = 1;
    for (const auto& e : mEnrollments) {
        if (e.id >= nextId) nextId = e.id + 1;
    }
    mEnrollments.push_back({nextId, templates});
    regenerateAuthenticatorId();
    save();
    return nextId;
}

std::vector<int32_t> IrisMatcher::removeEnrollments(const std::vector<int32_t>& ids) {
    std::vector<int32_t> removed;
    for (int32_t id : ids) {
        auto it = std::find_if(mEnrollments.begin(), mEnrollments.end(),
                               [id](const IrisEnrollment& e) { return e.id == id; });
        if (it != mEnrollments.end()) {
            removed.push_back(id);
            mEnrollments.erase(it);
        }
    }
    if (!removed.empty()) save();
    return removed;
}

int32_t IrisMatcher::match(const IrisDescriptor& probe, float threshold, float* bestScoreOut) const {
    int32_t bestId = -1;
    float bestScore = -1.0f;
    for (const auto& e : mEnrollments) {
        for (const auto& tpl : e.templates) {
            float s = similarity(probe.vec, tpl);
            if (s > bestScore) {
                bestScore = s;
                bestId = e.id;
            }
        }
    }
    if (bestScoreOut) *bestScoreOut = bestScore;
    return (bestScore >= threshold) ? bestId : -1;
}

int64_t IrisMatcher::lockoutRemainingMs() const {
    int64_t now = nowMonotonicMs();
    return (mLockoutUntilMs > now) ? (mLockoutUntilMs - now) : 0;
}

void IrisMatcher::recordFailure() {
    mFailedAttempts++;
    if (mFailedAttempts >= 5 && mFailedAttempts % 5 == 0) {
        mLockoutUntilMs = nowMonotonicMs() + 30000;
    }
    save();
}

void IrisMatcher::resetLockout() {
    mFailedAttempts = 0;
    mLockoutUntilMs = 0;
    save();
}

int64_t IrisMatcher::regenerateAuthenticatorId() {
    std::random_device rd;
    std::mt19937_64 gen(rd());
    int64_t id = static_cast<int64_t>(gen() & 0x7fffffffffffffffULL);
    if (id == 0) id = 1;
    mAuthenticatorId = id;
    return mAuthenticatorId;
}

}  // namespace cityman::iris
