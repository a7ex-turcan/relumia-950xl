/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * V4L2 / Media Controller pipeline + MSM8994 VFE 4.6 hardware Bayer-to-NV12 ISP
 * (with automatic CPU NEON fallback) + Microsoft 0AEACA05.dcc color science +
 * ROHM BU242xx OIS/AF control for the Lumia 950 XL rear 20 MP Sony IMX230 (#16).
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
    static constexpr int kPixW = 1280;        // VFE 4.6 hardware Bayer->NV12 output
    static constexpr int kPixH = 960;
    static constexpr int kNumBufs = 4;
    static constexpr int kNumScratchDmabufs = 2;
    static constexpr int kMaxDmabufSlots = 14;  // 0..1 = internal scratch, 2..13 = Camera3 buffers

    // ROHM BU242xx 12-bit focus DAC range (verified from live IMX230 factory NVM via W10M
    // cam_drv_calculate_af_details: rest=630, far_end/infinity=900, macro=1161, near_end=1457).
    static constexpr int kFocusMin = 630;
    static constexpr int kFocusInf = 900;
    static constexpr int kFocusMacro = 1161;
    static constexpr int kFocusMax = 1450;

    Imx230Camera();
    ~Imx230Camera();

    // Selects preferred VFE 4.6 HW PIX output size & OIS mode (Photo 4:3 vs Video 16:9 / 60fps).
    void setPreferredPixSize(int w, int h, bool videoMode, bool highSpeed60 = false);
    bool isHighSpeed60() const { return mHighSpeed60; }
    bool setHighSpeed60(bool enable);
    int pixWidth() const { return mPixW; }
    int pixHeight() const { return mPixH; }
    int pixYStride() const { return mPixYStride; }
    size_t pixUvOff() const { return mPixUvOff; }
    bool reconfigurePixDmabufLayout(size_t yStride, size_t uvOff);

    // Opens /dev/media0 + subdevs + BU242xx lens + VFE 4.6 PIX (NV12) or RDI0 (pRCC fallback)
    // and starts streaming 2x2 binned preview at 31.71 fps.
    bool start();
    void stop();
    bool isRunning() const { return mStreaming; }
    bool isHwIsp() const { return mUseHwIsp; }
    bool isDmabuf() const { return mUseDmabuf; }
    bool hasLens() const { return mLensFd >= 0; }
    bool isAfScanning() const {
        return mAfPhase == AfPhase::CoarseSweep || mAfPhase == AfPhase::FineSweep ||
               mAfPhase == AfPhase::SettleLock;
    }

    // Zero-copy V4L2_MEMORY_DMABUF API for 1280x960 NV12 preview directly into gralloc buffers.
    int queueDmabuf(int64_t bufferId, int dmabufFd);
    void ensureMinDmabufQueued();
    int dequeueDmabuf(int64_t* outTimestampNs, int timeoutMs = 2500);
    const uint8_t* scratchDmabufPtr(int slot) const;
    void syncScratchDmabuf(int slot, bool start) const;
    void invalidateDmabufId(int64_t bufferId);
    bool switchDmabufToMmap();
    bool need3AUpdate(uint8_t afTrigger) const;
    void noteSkipped3AFrame();

    // Acquires the latest frame (NV12 when isHwIsp(), RAW12P otherwise), draining stale buffers.
    int acquireFrame(const uint8_t** outData, size_t* outBytes, int64_t* outTimestampNs,
                     int timeoutMs = 2000);
    void releaseFrame(int bufIndex);

    // On-demand full-resolution 20 MP (5344x4016 pRCC) capture over VFE0 RDI0: temporarily
    // switches ISPIF to RDI0 at 1x1 native resolution, grabs one settled frame (or 3-bracket
    // -1.5/0/+1.5 EV HDR+ fusion when hdrMode=true, or 4-frame night stack at ISO>=800), and
    // restores hardware PIX NV12 preview.
    bool captureFullResFrame(std::vector<uint8_t>& outRaw, bool hdrMode = false);

    // Updates AE, 0AEACA05.dcc Planckian AWB + live VFE 4.6 HW WB/CCM, and zero-wave CDAF.
    void update3A(const uint8_t* frame, size_t bytes, int32_t aeCompSteps, bool aeLock,
                  bool awbLock, uint8_t aePrecap, const MeteringRegion& aeRegion, uint8_t afMode,
                  uint8_t afTrigger, float focusDistanceDiopters, const MeteringRegion& afRegion,
                  bool oisOn, int32_t minFps = 10, uint8_t aeMode = 1, int32_t manualIso = 0,
                  int64_t manualExpNs = 0, uint8_t awbMode = 1);

    // Renders either hardware VFE 4.6 NV12 (fast memcpy / bilinear resize) or RAW12P fallback
    // into an Android YCbCr_420_888 buffer.
    void renderToYCbCr(const uint8_t* frame, const android_ycbcr& dst, int dstW, int dstH,
                       const CropRect& activeCrop) const;

    // Multi-threaded 5x5 Hamilton-Adams Bayer demosaic + 0AEACA05.dcc CCT-interpolated CCM +
    // ISO-adaptive bilateral chroma denoise & cored unsharp mask + rotation + EXIF APP1 -> JPEG.
    size_t renderToJpeg(const uint8_t* raw, int srcW, int srcH, int dstW, int dstH, int quality,
                        int orientationDeg, const CropRect& activeCrop, uint8_t* dst,
                        size_t maxDstBytes) const;

    // Fast JPEG encode directly from hardware VFE 4.6 NV12 (used for <=1280x960 video snapshots).
    size_t renderNv12ToJpeg(const uint8_t* nv12, int srcW, int srcH, int dstW, int dstH,
                            int quality, int orientationDeg, const CropRect& activeCrop,
                            uint8_t* dst, size_t maxDstBytes) const;

    // Multi-threaded NEON unpack of 20 MP RAW12P -> 16-bit RAW_SENSOR (10-bit 0..1023 RGGB).
    void unpackRaw12ToRaw16(const uint8_t* raw, int width, int height, uint8_t* dst,
                            uint32_t dstStrideBytes) const;

    int64_t exposureNs() const;
    int32_t iso() const;
    float rGain() const { return mRGain; }
    float bGain() const { return mBGain; }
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
    bool switchIspifRoute(bool toPix);
    bool configureAndStartPixStream(int numBufs, bool tryDmabuf = true);
    bool configureAndStartRdiStream(int w, int h, int numBufs);
    void stopStreamOnly();
    bool queueScratchSlot(int slot);
    void applyExposureAndGain();
    void applyHwIspParams(bool force = false);
    void updateCcmForCct();
    int queryMaxExposure() const;
    void querySensorLineNs();
    void setLensFocus(int dac);
    void setLensOis(bool enable);
    void setHardwarePdafEnabled(bool enable);
    bool readHardwarePdaf(const MeteringRegion& afRegion, int& outTargetDac, int& outBestConf,
                          int& outPhaseQ2) const;
    uint64_t computeSharpnessRaw(const uint8_t* raw, int bpl, const MeteringRegion& afRegion) const;
    uint64_t computeSharpnessNv12(const uint8_t* nv12, const MeteringRegion& afRegion) const;
    void computeLumaGridNv12(const uint8_t* nv12, float outGrid[48]) const;
    void computeLumaGridRaw(const uint8_t* raw, int bpl, float outGrid[48]) const;
    void renderNv12ToYCbCr(const uint8_t* nv12, const android_ycbcr& dst, int dstW, int dstH,
                           const CropRect& activeCrop) const;
    void renderRawToYCbCr(const uint8_t* raw, const android_ycbcr& dst, int dstW, int dstH,
                          const CropRect& activeCrop) const;
    void initLuts();

    // Lightweight persistent 3-way parallel row executor (2 helper threads + caller).
    void parallelForRows(int totalRows, const std::function<void(int, int)>& fn) const;
    void helperLoop(int id);

    // Discovered V4L2 device paths
    std::string mDevPhy, mDevCsid, mDevIspif;
    std::string mDevVfeRdi, mDevVideoRdi;
    std::string mDevVfePix, mDevVideoPix;
    std::string mDevBinner, mDevScaler, mDevPixelArray, mDevLens;
    uint32_t mEntPhy = 0, mEntCsid = 0, mEntIspif = 0;
    uint32_t mEntVfeRdi = 0, mEntVfePix = 0;
    bool mHwIspAvailable = false;
    bool mUseHwIsp = false;
    bool mUseDmabuf = false;
    bool mRouteIsPix = false;

    int mVideoFd = -1;
    int mPixelArrayFd = -1;
    int mLensFd = -1;
    bool mStreaming = false;
    int mStreamW = kRawW;
    int mStreamH = kRawH;
    int mPaW = kFullW;
    int mPixW = kPixW;
    int mPixH = kPixH;
    int mPixYStride = kPixW;
    size_t mPixUvOff = static_cast<size_t>(kPixW) * kPixH;
    int mPixComposeW = kPixW;
    int mPixComposeH = kPixH;
    int mPixCropTop = 0;
    bool mVideoOisMode = false;
    bool mSensorCrop16x9 = false;
    bool mHighSpeed60 = false;
    int64_t mLineNs = 15058LL;
    MmapBuf mBufs[kNumBufs];

    // Zero-copy DMABUF ring state (slots 0..1 = dma_heap scratch, 2..9 = cached gralloc bufferIds)
    int mScratchFds[kNumScratchDmabufs] = {-1, -1};
    void* mScratchPtrs[kNumScratchDmabufs] = {nullptr, nullptr};
    size_t mDmabufLen = 0;
    int mDmabufQueued = 0;
    bool mSlotInVfe[kMaxDmabufSlots] = {false};
    int64_t mSlotBufId[kMaxDmabufSlots] = {0};
    int mSlotFd[kMaxDmabufSlots] = {-1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
    uint64_t mSlotLastUsed[kMaxDmabufSlots] = {0};
    uint64_t mSlotUseSeq = 0;

    // 3A state (4000K-4500K neutral indoor start from 0AEACA05.dcc)
    int mExposure = 1100;
    int mMaxExposure = 2074;
    int mGain = 128;
    int mDigitalGain = 256;  // V4L2_CID_DIGITAL_GAIN (256 = 1.0x .. 640 = 2.5x)
    int64_t mStillExposureNs = 0;
    int32_t mStillIso = 0;
    float mRGain = 1.62f;
    float mBGain = 1.72f;
    float mCct = 4300.0f;
    int mCcmQ8[9] = {540, -212, -72, -100, 463, -107, -8, -282, 546};
    int mLastHwWbR = -1, mLastHwWbB = -1;
    int mLastHwCcm[9] = {0};
    int mLastHwLsc = -1;
    int mFrameCount = 0;
    int64_t mFpsWindowStartNs = 0;
    int mFpsWindowFrames = 0;
    mutable int64_t mIspAccumNs = 0;
    mutable int mIspSamples = 0;

    // BU242xx AF / OIS & AE state (zero-wave scene-change-gated CDAF)
    enum class AfPhase { Idle, CoarseSweep, FineSweep, SettleLock, Locked };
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
    float mLockedLumaGrid[48] = {0};
    float mPrevLumaGrid[48] = {0};
    bool mHasLockedGrid = false;
    bool mSceneChanged = false;
    int mSceneStableFrames = 0;
    int mCafCooldown = 0;
    int mAeSkipFrames = 0;
    bool mUserAfTrigger = false;
    bool mUserAfLocked = false;
    bool mPdafEnabled = false;
    bool mPdafUsed = false;
    MeteringRegion mSweepAfRegion {};

    uint8_t mGammaLut[1024];
    uint16_t mLscLut[65];

    // Persistent 4-way worker pool (3 helpers + caller: saturates all 4 A57s on 20 MP capture)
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
