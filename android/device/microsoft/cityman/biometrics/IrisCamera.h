// SPDX-License-Identifier: Apache-2.0
// Lumia 950 XL (cityman): Siiri 850 nm NIR Iris camera + eye-safe PMI8994 IR LED controller.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace cityman::iris {

struct IrFrame {
    int width = 0;
    int height = 0;
    // 8-bit luminance unpacked from MIPI RAW10 (Y10P)
    std::vector<uint8_t> y8;
    float meanLuma = 0.0f;
    float stdDev = 0.0f;
};

class IrisCamera {
  public:
    IrisCamera();
    ~IrisCamera();

    // Discovers siiri-ir -> csiphy2 -> csid3 -> ispif3 -> vfe1_rdi0 -> /dev/videoN.
    bool probeHardware();

    // Opens V4L2 pipeline and starts streaming 1920x1088 Y10P frames.
    bool start();
    void stop();
    bool isStreaming() const { return mStreaming; }

    // Adjusts Siiri exposure (1..1110 lines) and analogue gain (56..448).
    void setExposureGain(int exposureLines, int analogueGain);

    // Captures one unpacked 8-bit frame (downsampled by 2x to 960x544 for fast CV + preview).
    bool grabFrame(IrFrame& out, int timeoutMs = 600);

    // Non-blocking drain of any already-queued stale frames so the next grabFrame()
    // is synchronized to a fresh frame boundary (critical before firing the 220 ms IR pulse).
    int drainFrames(int maxDrain = 4);

    // Eye-safe 850 nm IR illuminator (/sys/class/leds/ir:iris):
    // Kernel enforces <= 287.5 mA, 220 ms HW safety cutoff, <= 1800 ms ON, >= 2000 ms cooldown.
    bool setIrIlluminator(bool on, int level = 8);
    int getIrCooldownMs() const;
    bool waitIrCooldown(int maxWaitMs = 2500) const;
    std::string getIrFaultHex() const;

    // Front scanning indicator LED (/sys/class/leds/*:indicator).
    void setIndicatorLed(bool on);

    std::string statusSummary() const;

  private:
    bool discoverMediaPipeline();
    bool setupMediaLinksAndFormats();
    bool writeSysfs(const std::string& path, const std::string& val) const;
    std::string readSysfs(const std::string& path) const;

    std::string mMediaDev = "/dev/media0";
    std::string mVideoDev;
    std::string mSubdevSiiri;
    std::string mSubdevCsiphy2;
    std::string mSubdevCsid3;
    std::string mSubdevIspif3;
    std::string mSubdevVfe1Rdi0;
    uint32_t mEntCsiphy2 = 0;
    uint32_t mEntCsid3 = 0;
    uint32_t mEntIspif3 = 0;
    uint32_t mEntVfe1Rdi0 = 0;

    int mVideoFd = -1;
    int mSiiriFd = -1;
    bool mStreaming = false;
    bool mIrOn = false;
    bool mIndicatorOn = false;
    int mExposure = 550;
    int mGain = 224;

    struct MmapBuf {
        void* ptr = nullptr;
        size_t len = 0;
    };
    std::vector<MmapBuf> mBufs;
};

}  // namespace cityman::iris
