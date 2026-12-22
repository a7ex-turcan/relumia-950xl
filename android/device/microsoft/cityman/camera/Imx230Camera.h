/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * V4L2 / Media Controller pipeline + multi-threaded CPU Bayer ISP for the
 * Lumia 950 XL rear 20 MP Sony IMX230 (true 2x2 hardware-binned 2672x2008
 * SRGGB12P @ 336 MHz MIPI CSI-2 DDR via MSM8994 CAMSS, #16).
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

class Imx230Camera {
  public:
    static constexpr int kFullW = 5344;
    static constexpr int kFullH = 4016;
    static constexpr int kRawW = 2672;
    static constexpr int kRawH = 2008;
    static constexpr int kQuadW = kRawW / 2;  // 1336
    static constexpr int kQuadH = kRawH / 2;  // 1004
    static constexpr int kNumBufs = 4;

    Imx230Camera();
    ~Imx230Camera();

    // Opens /dev/media0 + subdevs + /dev/video0, links pipeline, configures 2x2
    // hardware binning (5344x4016 -> 2672x2008 pRCC), and starts V4L2 streaming.
    bool start();
    void stop();
    bool isRunning() const { return mStreaming; }

    // Acquires the latest RAW12P frame (draining stale queued frames if available).
    // Returns buffer index >= 0 on success (must call releaseFrame), or -1 on timeout/error.
    int acquireFrame(const uint8_t** outData, size_t* outBytes, int64_t* outTimestampNs,
                     int timeoutMs = 2000);
    void releaseFrame(int bufIndex);

    // Updates smooth AE (exposure + analogue gain) and Gray-World AWB from the raw frame.
    // aeCompSteps is in 1/3 EV increments [-6..+6]; aeLock / awbLock freeze updates.
    void update3A(const uint8_t* raw, size_t bytes, int32_t aeCompSteps = 0,
                  bool aeLock = false, bool awbLock = false);

    // Fast multi-threaded 12-bit packed SRGGB -> YCbCr_420_888 with 3x3 CCM + sRGB gamma.
    void renderToYCbCr(const uint8_t* raw, const android_ycbcr& dst, int dstW, int dstH) const;

    // Multi-threaded 2x2 bilinear Bayer demosaic + 3x3 CCM -> baseline JPEG into dst.
    size_t renderToJpeg(const uint8_t* raw, int dstW, int dstH, int quality, int orientationDeg,
                        uint8_t* dst, size_t maxDstBytes) const;

    int64_t exposureNs() const;
    int32_t iso() const;

  private:
    struct MmapBuf {
        void* ptr = nullptr;
        size_t len = 0;
    };

    bool setupMediaPipeline();
    void applyExposureAndGain();
    void initGammaLut();

    // Lightweight persistent 4-way parallel row executor (3 helper threads + caller).
    void parallelForRows(int totalRows, const std::function<void(int, int)>& fn) const;
    void helperLoop(int id);

    int mVideoFd = -1;
    int mPixelArrayFd = -1;
    bool mStreaming = false;
    MmapBuf mBufs[kNumBufs];

    // 3A state
    int mExposure = 1500;       // lines [10..4000]
    int mGain = 128;            // IMX230 analogue gain code [0..448], gain = 512 / (512 - code)
    float mRGain = 1.45f;
    float mBGain = 1.55f;
    int mFrameCount = 0;
    int64_t mFpsWindowStartNs = 0;
    int mFpsWindowFrames = 0;

    uint8_t mGammaLut[1024];

    // Persistent worker pool for parallel ISP row slices
    static constexpr int kNumHelpers = 3;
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
