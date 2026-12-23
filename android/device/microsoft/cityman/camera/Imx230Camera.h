/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * V4L2 / Media Controller pipeline + multi-threaded NEON CPU Bayer ISP +
 * ROHM BU242xx OIS/AF control for the Lumia 950 XL rear 20 MP Sony IMX230
 * (2x2 hardware-binned 2672x2008 viewfinder + on-demand full 5344x4016 20 MP
 * RAW12P capture via MSM8994 CAMSS, #16).
 */
#pragma once

#include <system/graphics.h>

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace aidl::android::hardware::camera::provider::implementation {

struct CropRect {
    int32_t x = 0;
    int32_t y = 0;
    int32_t w = 5344;
    int32_t h = 4016;
};

struct MeteringRegion {
    int32_t x0 = 0;
    int32_t y0 = 0;
    int32_t x1 = 0;
    int32_t y1 = 0;
    int32_t weight = 0;
};

class Imx230Camera {
  public:
    static constexpr int kFullW = 5344;
    static constexpr int kFullH = 4016;
    static constexpr int kRawW = 2672;
    static constexpr int kRawH = 2008;
    static constexpr int kQuadW = kRawW / 2;  // 1336
    static constexpr int kQuadH = kRawH / 2;  // 1004
    static constexpr int kNumBufs = 4;

    // ROHM BU242xx focus DAC range (from W10M qccamrearsensor_primarySMIApp8994.sys)
    static constexpr int kFocusMin = 150;
    static constexpr int kFocusInf = 265;
    static constexpr int kFocusMacro = 670;
    static constexpr int kFocusMax = 850;

    Imx230Camera();
    ~Imx230Camera();

    // Opens /dev/media0 + subdevs + BU242xx lens (if present) + /dev/video0,
    // configures 2x2 hardware binning (5344x4016 -> 2672x2008 pRCC), and starts streaming.
    bool start();
    void stop();
    bool isRunning() const { return mStreaming; }
    bool hasLens() const { return mLensFd >= 0; }

    // Acquires the latest RAW12P frame (draining stale queued frames if available).
    // Returns buffer index >= 0 on success (must call releaseFrame), or -1 on timeout/error.
    int acquireFrame(const uint8_t** outData, size_t* outBytes, int64_t* outTimestampNs,
                     int timeoutMs = 2000);
    void releaseFrame(int bufIndex);

    // On-demand full-resolution 20 MP (5344x4016 pRCC) capture: temporarily switches
    // the pipeline to 1x1 native resolution (trading preview digital gain into OIS-stabilized
    // integration time in low light), grabs one clean frame, and restores 2x2 binned preview.
    bool captureFullResFrame(std::vector<uint8_t>& outRaw);

    // Updates fast-converging FPS-aware AE, Planckian-prior Gray-World AWB, and noise-thresholded
    // CDAF / manual focus on ROHM BU242xx.
    void update3A(const uint8_t* raw, size_t bytes, int32_t aeCompSteps, bool aeLock, bool awbLock,
                  uint8_t aePrecap, const MeteringRegion& aeRegion, uint8_t afMode,
                  uint8_t afTrigger, float focusDistanceDiopters, const MeteringRegion& afRegion,
                  bool oisOn, int32_t minFps = 10);

    // Fast multi-threaded L1-cached separable NEON 12-bit packed SRGGB -> YCbCr_420_888
    // with factory D65 CCM + sRGB S-curve + pairwise chroma anti-aliasing.
    void renderToYCbCr(const uint8_t* raw, const android_ycbcr& dst, int dstW, int dstH,
                       const CropRect& activeCrop) const;

    // Multi-threaded 5x5 Hamilton-Adams edge-directed Bayer demosaic + factory D65 CCM +
    // ISO-adaptive bilateral chroma denoise & cored unsharp mask + rotation + EXIF APP1 -> JPEG.
    size_t renderToJpeg(const uint8_t* raw, int srcW, int srcH, int dstW, int dstH, int quality,
                        int orientationDeg, const CropRect& activeCrop, uint8_t* dst,
                        size_t maxDstBytes) const;

    int64_t exposureNs() const;
    int32_t iso() const;
    uint8_t aeState() const { return mAeState; }
    uint8_t afState() const { return mAfState; }
    uint8_t lensState() const { return mLensMoving ? 1 : 0; }  // STATIONARY=0, MOVING=1
    float focusDistanceDiopters() const;
    bool oisEnabled() const { return mOisEnabled; }

  private:
    struct MmapBuf {
        void* ptr = nullptr;
        size_t len = 0;
    };

    bool discoverTopology();
    bool configureAndStartStream(int w, int h, int numBufs);
    void stopStreamOnly();
    void applyExposureAndGain();
    int queryMaxExposure() const;
    void setLensFocus(int dac);
    void setLensOis(bool enable);
    uint64_t computeSharpness(const uint8_t* raw, int bpl, const MeteringRegion& afRegion) const;
    void initLuts();

    // Lightweight persistent 3-way parallel row executor (2 helper threads + caller).
    void parallelForRows(int totalRows, const std::function<void(int, int)>& fn) const;
    void helperLoop(int id);

    // Discovered V4L2 device paths
    std::string mDevPhy, mDevCsid, mDevIspif, mDevVfe, mDevVideo;
    std::string mDevBinner, mDevScaler, mDevPixelArray, mDevLens;
    uint32_t mEntPhy = 0, mEntCsid = 0, mEntIspif = 0, mEntVfe = 0;

    int mVideoFd = -1;
    int mPixelArrayFd = -1;
    int mLensFd = -1;
    bool mStreaming = false;
    int mStreamW = kRawW;
    int mStreamH = kRawH;
    MmapBuf mBufs[kNumBufs];

    // 3A state (4500K neutral indoor/daylight start: R=1.58, B=1.48)
    int mExposure = 1100;
    int mMaxExposure = 2074;
    int mGain = 128;
    int mDigitalGain = 256;  // V4L2_CID_DIGITAL_GAIN (256 = 1.0x .. 640 = 2.5x)
    int64_t mStillExposureNs = 0;
    int32_t mStillIso = 0;
    float mRGain = 1.58f;
    float mBGain = 1.48f;
    int mFrameCount = 0;
    int64_t mFpsWindowStartNs = 0;
    int mFpsWindowFrames = 0;
    mutable int64_t mIspAccumNs = 0;
    mutable int mIspSamples = 0;

    // BU242xx AF / OIS & AE state
    enum class AfPhase { Idle, CoarseSweep, FineSweep, Locked };
    AfPhase mAfPhase = AfPhase::Idle;
    uint8_t mAeState = 1;  // ANDROID_CONTROL_AE_STATE_SEARCHING until converged
    uint8_t mAfState = 0;  // ANDROID_CONTROL_AF_STATE_INACTIVE
    bool mLensMoving = false;
    bool mOisEnabled = false;
    int mFocusDac = kFocusInf;
    int mSweepStep = 0;
    int mAfSettle = 0;
    int mBestDac = kFocusInf;
    int mFineCenterDac = kFocusInf;
    uint64_t mBestSharpness = 0;
    uint64_t mWorstSharpness = 0;
    uint64_t mFineScores[3] = {0, 0, 0};
    uint64_t mLockedSharpness = 0;
    int mCafCooldown = 0;

    uint8_t mGammaLut[1024];
    uint16_t mLscLut[65];

    // Persistent 3-way worker pool (2 helpers + caller: leaves A57 headroom & runs cooler)
    static constexpr int kNumHelpers = 2;
    mutable std::mutex mPoolLock;
    mutable std::condition_variable mPoolCv;
    mutable std::condition_variable mPoolDoneCv;
    mutable std::function<void(int, int)> mPoolTask;
    mutable int mPoolRows = 0;
    mutable uint64_t mPoolGen = 0;
    mutable int mPoolPending = 0;
    bool mPoolStop = false;
    std::thread mHelpers[kNumHelpers];
};

}  // namespace aidl::android::hardware::camera::provider::implementation
