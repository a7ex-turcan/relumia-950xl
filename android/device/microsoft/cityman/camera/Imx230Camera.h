/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * V4L2 / Media Controller pipeline + fast CPU Bayer ISP for the Lumia 950 XL
 * rear 20 MP Sony IMX230 (2x2 hardware-binned 2672x2008 SRGGB12P @ 600 MHz
 * MIPI CSI-2 DDR via MSM8994 CAMSS, #16).
 */
#pragma once

#include <system/graphics.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace aidl::android::hardware::camera::provider::implementation {

class Imx230Camera {
  public:
    static constexpr int kRawW = 2672;
    static constexpr int kRawH = 2008;
    static constexpr int kQuadW = kRawW / 2;  // 1336
    static constexpr int kQuadH = kRawH / 2;  // 1004
    static constexpr int kNumBufs = 4;

    Imx230Camera();
    ~Imx230Camera();

    // Opens /dev/media0 + subdevs + /dev/video0, links pipeline, sets 2672x2008 pRCC,
    // and starts V4L2 streaming.
    bool start();
    void stop();
    bool isRunning() const { return mStreaming; }

    // Acquires the latest RAW12P frame (draining stale queued frames if available).
    // Returns buffer index >= 0 on success (must call releaseFrame), or -1 on timeout/error.
    int acquireFrame(const uint8_t** outData, size_t* outBytes, int64_t* outTimestampNs,
                     int timeoutMs = 2000);
    void releaseFrame(int bufIndex);

    // Updates smooth AE (exposure + analogue gain) and Gray-World AWB from the raw frame.
    void update3A(const uint8_t* raw, size_t bytes);

    // Fast 12-bit packed SRGGB -> YCbCr_420_888 (aspect-preserving center crop + scale).
    void renderToYCbCr(const uint8_t* raw, const android_ycbcr& dst, int dstW, int dstH) const;

    // Demosaics SRGGB12P and encodes baseline JPEG into dst (returns encoded bytes or 0).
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

    uint8_t mGammaLut[1024];
};

}  // namespace aidl::android::hardware::camera::provider::implementation
