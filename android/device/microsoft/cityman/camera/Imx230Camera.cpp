/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "cityman-camera"

#include "Imx230Camera.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <jpeglib.h>
#include <linux/dma-buf.h>
#include <linux/media.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <system/camera_metadata.h>
#include <time.h>
#include <unistd.h>

#if defined(__aarch64__)
#include <arm_neon.h>
#endif

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace aidl::android::hardware::camera::provider::implementation {

namespace {

struct DmaHeapAllocationData {
    uint64_t len;
    uint32_t fd;
    uint32_t fd_flags;
    uint64_t heap_flags;
};
constexpr unsigned long kDmaHeapIoctlAlloc = _IOWR('H', 0x0, DmaHeapAllocationData);

int allocSystemDmabuf(size_t len) {
    int heapFd = open("/dev/dma_heap/system", O_RDONLY | O_CLOEXEC);
    if (heapFd < 0) return -1;
    DmaHeapAllocationData req {};
    req.len = len;
    req.fd_flags = O_RDWR | O_CLOEXEC;
    req.heap_flags = 0;
    int rc = ioctl(heapFd, kDmaHeapIoctlAlloc, &req);
    close(heapFd);
    return (rc == 0) ? static_cast<int>(req.fd) : -1;
}

constexpr uint32_t kMediaBusFmtSrggb12 = 0x3012;
constexpr uint32_t kMediaBusFmtYuyv8_1_5X8 = 0x2004;
constexpr uint32_t kCtrlExposure = 0x00980911;
constexpr uint32_t kCtrlVBlank = 0x009e0901;
constexpr uint32_t kCtrlHBlank = 0x009e0902;
constexpr uint32_t kCtrlAnalogueGain = 0x009e0903;
constexpr uint32_t kCtrlLinkFreq = 0x009f0901;
constexpr uint32_t kCtrlPixelRate = 0x009f0902;
constexpr uint32_t kCtrlTestPattern = 0x009f0903;
constexpr uint32_t kCtrlDigitalGain = 0x009f0905;
constexpr uint32_t kCtrlFocusAbsolute = 0x009a090a;
constexpr uint32_t kCtrlImageStab = 0x009a0916;
constexpr int kBlackLevel = 64;  // 10-bit IMX230 black level (verified on RDI0 pRCC; 256 in VFE PIX 12-bit)

constexpr const char* kVfe46WbPath = "/sys/module/qcom_camss/parameters/vfe46_wb";
constexpr const char* kVfe46CcmPath = "/sys/module/qcom_camss/parameters/vfe46_ccm";
constexpr const char* kVfe46GammaPath = "/sys/module/qcom_camss/parameters/vfe46_gamma";
constexpr const char* kVfe46LscPath = "/sys/module/qcom_camss/parameters/vfe46_lsc";
constexpr const char* kVfe46PdafPath = "/sys/module/qcom_camss/parameters/vfe46_pdaf";
constexpr const char* kImx230PdafPath = "/sys/module/ccs/parameters/imx230_pdaf";
std::string findBu242OisModePath() {
    DIR* d = opendir("/sys/bus/i2c/devices");
    if (!d) return "/sys/bus/i2c/devices/9-003e/ois_mode";
    std::string found;
    while (struct dirent* de = readdir(d)) {
        std::string name(de->d_name);
        if (name.size() >= 5 && name.compare(name.size() - 5, 5, "-003e") == 0) {
            std::string p = "/sys/bus/i2c/devices/" + name + "/ois_mode";
            if (access(p.c_str(), W_OK) == 0) {
                found = p;
                break;
            }
        }
    }
    closedir(d);
    return found.empty() ? std::string("/sys/bus/i2c/devices/9-003e/ois_mode") : found;
}

// Binary snapshot exposed by camss-vfe-4-6.c (0811) on /sys/module/qcom_camss/parameters/vfe46_pdaf.
struct __attribute__((packed)) Vfe46PdafSnapshot {
    uint32_t magic;      // 0x50444146 ("PDAF")
    uint32_t seq;
    uint64_t ktimeNs;
    uint32_t irqCnt;
    uint32_t ovfCnt;
    uint8_t data[1280];
};
constexpr uint32_t kVfe46PdafMagic = 0x50444146U;
// Live-calibrated on Lumia 950 XL IMX230 + BU242xx (DAC 800..1200 optical peak sweep):
// phase_q2 = ((int8_t)b1 << 2) | (b2 >> 6), K_dcc = 1.06 DAC per Q2 LSB (4.24 DAC/unit).
constexpr float kPdafDacPerQ2 = 1.06f;

// Exact Microsoft 0AEACA05.dcc (Lumia 950 XL IMX230) 28-point Planckian AWB locus:
// {cct_K, sensor R/G, sensor B/G}. WB gains for a neutral grey surface are (1/(R/G), 1/(B/G)).
struct PlanckPoint {
    float cct;
    float rg;
    float bg;
};

constexpr PlanckPoint kPlanckLocus[] = {
        {1887.0f, 1.33203f, 0.25000f},  {2000.0f, 1.19141f, 0.26953f},
        {2167.0f, 1.08594f, 0.29297f},  {2333.0f, 0.99609f, 0.31641f},
        {2500.0f, 0.91797f, 0.34375f},  {2667.0f, 0.86328f, 0.36719f},
        {2833.0f, 0.80469f, 0.40234f},  {3000.0f, 0.76562f, 0.42969f},
        {3167.0f, 0.74219f, 0.44531f},  {3333.0f, 0.71484f, 0.46875f},
        {3500.0f, 0.69141f, 0.49219f},  {3750.0f, 0.66797f, 0.51562f},
        {4000.0f, 0.64453f, 0.54297f},  {4250.0f, 0.62891f, 0.56250f},
        {4500.0f, 0.60938f, 0.58984f},  {5000.0f, 0.58203f, 0.62891f},
        {5500.0f, 0.55859f, 0.66797f},  {6000.0f, 0.53516f, 0.71094f},
        {6500.0f, 0.51562f, 0.75000f},  {7000.0f, 0.49219f, 0.80078f},
        {7500.0f, 0.47266f, 0.84766f},  {8000.0f, 0.46094f, 0.87891f},
        {9000.0f, 0.44922f, 0.91016f},  {10000.0f, 0.44141f, 0.92969f},
        {11500.0f, 0.43359f, 0.95312f}, {13500.0f, 0.42969f, 0.96484f},
        {17500.0f, 0.42578f, 0.97656f}, {25000.0f, 0.42188f, 0.98828f},
};

// Exact Microsoft 0AEACA05.dcc ISP_HW_QC 3x3 CCMs (Q8, row sum = 256) indexed by CCT.
struct CcmNode {
    float cct;
    int m[9];
};

constexpr CcmNode kCcmNodes[] = {
        // Warm indoor (~3000K, 0AEACA05.dcc CC[0])
        {3000.0f, {515, -183, -76, -119, 471, -96, -30, -305, 591}},
        // Office LED / fluorescent (~4000K, 0AEACA05.dcc CC[1])
        {4000.0f, {540, -212, -72, -100, 463, -107, -8, -282, 546}},
        // Daylight (~5000K, 0AEACA05.dcc CC[4])
        {5000.0f, {550, -286, -8, -100, 442, -86, 1, -287, 542}},
        // D65 (~6500K, 0AEACA05.dcc CC[5])
        {6500.0f, {541, -276, -9, -107, 437, -74, -7, -304, 567}},
};
constexpr int kCcmNodeCount = static_cast<int>(sizeof(kCcmNodes) / sizeof(kCcmNodes[0]));

// Smooth 8-step coarse sweep strictly inside factory NVM optical travel (rest=630, inf=900,
// 10 cm macro=1161, near_end=1457) covering infinity through close-up macro without hitting stops.
// W10M 0AEACA05.dcc AF settling time is ~55 ms + ~1 frame V4L2 latency -> 2 settle frames (3 total
// = ~95 ms/step @ 31.71 fps), keeping tap-to-focus snappy and locked.
constexpr int kCoarseSweep[] = {870, 920, 980, 1050, 1130, 1220, 1320, 1430};
constexpr int kCoarseCount = sizeof(kCoarseSweep) / sizeof(kCoarseSweep[0]);
constexpr int kFineStepDac = 18;
constexpr int kAfSettleFrames = 2;

int xioctl(int fd, unsigned long req, void* arg) {
    int r;
    do {
        r = ioctl(fd, req, arg);
    } while (r == -1 && errno == EINTR);
    return r;
}

int64_t bootTimeNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

std::string findDevNode(unsigned int maj, unsigned int min) {
    DIR* d = opendir("/dev");
    if (!d) return {};
    std::string found;
    while (struct dirent* de = readdir(d)) {
        char p[256];
        struct stat st {};
        snprintf(p, sizeof(p), "/dev/%s", de->d_name);
        if (stat(p, &st) == 0 && S_ISCHR(st.st_mode) && major(st.st_rdev) == maj &&
            minor(st.st_rdev) == min) {
            found = p;
            break;
        }
    }
    closedir(d);
    return found;
}

bool setSubdevFmt(const std::string& path, uint32_t pad, uint32_t w, uint32_t h, uint32_t code,
                  uint32_t* outW = nullptr, uint32_t* outH = nullptr) {
    int fd = open(path.c_str(), O_RDWR);
    if (fd < 0) {
        PLOG(ERROR) << "open " << path;
        return false;
    }
    struct v4l2_subdev_format fmt {};
    fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;
    fmt.pad = pad;
    fmt.format.width = w;
    fmt.format.height = h;
    fmt.format.code = code;
    fmt.format.field = V4L2_FIELD_NONE;
    bool ok = (xioctl(fd, VIDIOC_SUBDEV_S_FMT, &fmt) == 0);
    if (!ok) {
        PLOG(ERROR) << "VIDIOC_SUBDEV_S_FMT " << path << " pad " << pad;
    } else {
        if (outW) *outW = fmt.format.width;
        if (outH) *outH = fmt.format.height;
    }
    close(fd);
    return ok;
}

bool setSubdevSelection(const std::string& path, uint32_t pad, uint32_t target, uint32_t w,
                        uint32_t h, uint32_t* outW = nullptr, uint32_t* outH = nullptr,
                        uint32_t left = 0, uint32_t top = 0) {
    int fd = open(path.c_str(), O_RDWR);
    if (fd < 0) {
        PLOG(ERROR) << "open " << path;
        return false;
    }
    struct v4l2_subdev_selection sel {};
    sel.which = V4L2_SUBDEV_FORMAT_ACTIVE;
    sel.pad = pad;
    sel.target = target;
    sel.r.left = left;
    sel.r.top = top;
    sel.r.width = w;
    sel.r.height = h;
    bool ok = (xioctl(fd, VIDIOC_SUBDEV_S_SELECTION, &sel) == 0);
    if (!ok) {
        PLOG(WARNING) << "VIDIOC_SUBDEV_S_SELECTION " << path << " pad " << pad << " target "
                      << target;
    } else {
        if (outW) *outW = sel.r.width;
        if (outH) *outH = sel.r.height;
    }
    close(fd);
    return ok;
}

bool setCtrlFd(int fd, uint32_t id, int32_t val) {
    struct v4l2_control c {};
    c.id = id;
    c.value = val;
    return xioctl(fd, VIDIOC_S_CTRL, &c) == 0;
}

bool getExtCtrlFd(int fd, uint32_t id, int64_t* outVal) {
    struct v4l2_ext_control ec {};
    struct v4l2_ext_controls ecs {};
    ec.id = id;
    ecs.count = 1;
    ecs.controls = &ec;
    if (xioctl(fd, VIDIOC_G_EXT_CTRLS, &ecs) != 0) return false;
    *outVal = ec.value64;
    return true;
}

bool setCtrlPath(const std::string& path, uint32_t id, int32_t val) {
    int fd = open(path.c_str(), O_RDWR);
    if (fd < 0) return false;
    bool ok = setCtrlFd(fd, id, val);
    close(fd);
    return ok;
}

bool setupLink(int mfd, uint32_t srcE, uint32_t srcP, uint32_t dstE, uint32_t dstP, bool en) {
    struct media_link_desc l {};
    l.source.entity = srcE;
    l.source.index = srcP;
    l.source.flags = MEDIA_PAD_FL_SOURCE;
    l.sink.entity = dstE;
    l.sink.index = dstP;
    l.sink.flags = MEDIA_PAD_FL_SINK;
    l.flags = en ? MEDIA_LNK_FL_ENABLED : 0;
    if (xioctl(mfd, MEDIA_IOC_SETUP_LINK, &l) < 0) {
        PLOG(ERROR) << "MEDIA_IOC_SETUP_LINK " << srcE << ":" << srcP << "->" << dstE << ":"
                    << dstP;
        return false;
    }
    return true;
}

// Projects candidate (rGain, bGain) softly onto Microsoft's 28-point Planckian locus (2500K..8000K)
// and returns the matched CCT in Kelvin.
void projectToPlanckLocus(float& rGain, float& bGain, float& outCct) {
    const float rg = 1.0f / std::clamp(rGain, 0.85f, 2.80f);
    const float bg = 1.0f / std::clamp(bGain, 0.85f, 3.20f);

    // Search indices 4 (2500K) .. 21 (8000K)
    constexpr int kMinIdx = 4;
    constexpr int kMaxIdx = 21;
    float bestDist2 = 1e9f;
    float bestRg = kPlanckLocus[12].rg;
    float bestBg = kPlanckLocus[12].bg;
    float bestCct = kPlanckLocus[12].cct;

    for (int i = kMinIdx; i < kMaxIdx; i++) {
        const float x0 = kPlanckLocus[i].rg, y0 = kPlanckLocus[i].bg;
        const float x1 = kPlanckLocus[i + 1].rg, y1 = kPlanckLocus[i + 1].bg;
        const float dx = x1 - x0, dy = y1 - y0;
        const float len2 = dx * dx + dy * dy;
        float t = (len2 > 1e-8f) ? ((rg - x0) * dx + (bg - y0) * dy) / len2 : 0.0f;
        t = std::clamp(t, 0.0f, 1.0f);
        const float px = x0 + t * dx;
        const float py = y0 + t * dy;
        const float d2 = (rg - px) * (rg - px) + (bg - py) * (bg - py);
        if (d2 < bestDist2) {
            bestDist2 = d2;
            bestRg = px;
            bestBg = py;
            bestCct = kPlanckLocus[i].cct + t * (kPlanckLocus[i + 1].cct - kPlanckLocus[i].cct);
        }
    }

    // Softly constrain chromaticity toward the Planckian locus (allows ±15% green/magenta
    // fluorescent tint correction while preventing strongly colored objects from skewing AWB).
    const float locusR = 1.0f / bestRg;
    const float locusB = 1.0f / bestBg;
    rGain = std::clamp(0.75f * locusR + 0.25f * rGain, 1.05f, 2.35f);
    bGain = std::clamp(0.75f * locusB + 0.25f * bGain, 1.00f, 2.85f);
    outCct = bestCct;
}

// Fast NEON RAW12P single-row unpack (16 pixels = 24 bytes per iteration via vld3_u8).
inline void unpackRaw12Row(const uint8_t* packed, int width, uint16_t* dst) {
    const uint8_t* p = packed;
    int x = 0;
#if defined(__aarch64__)
    const uint16x8_t vMask0F = vdupq_n_u16(0x0F);
    for (; x + 16 <= width; x += 16, p += 24) {
        uint8x8x3_t v = vld3_u8(p);
        uint16x8x2_t out;
        out.val[0] = vorrq_u16(vshll_n_u8(v.val[0], 4), vandq_u16(vmovl_u8(v.val[2]), vMask0F));
        out.val[1] = vorrq_u16(vshll_n_u8(v.val[1], 4), vmovl_u8(vshr_n_u8(v.val[2], 4)));
        vst2q_u16(dst + x, out);
    }
#endif
    for (; x + 1 < width; x += 2, p += 3) {
        dst[x] = static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 4) | (p[2] & 0x0F));
        dst[x + 1] = static_cast<uint16_t>((static_cast<uint16_t>(p[1]) << 4) | (p[2] >> 4));
    }
    if (x < width) {
        dst[x] = static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 4) | (p[2] & 0x0F));
    }
}

// Fast NEON RAW12P single-row pack (inverse of unpackRaw12Row: 16 pixels -> 24 bytes via vst3_u8).
inline void packRaw12Row(const uint16_t* src, int width, uint8_t* packed) {
    uint8_t* p = packed;
    int x = 0;
#if defined(__aarch64__)
    const uint16x8_t vMask0F = vdupq_n_u16(0x0F);
    for (; x + 16 <= width; x += 16, p += 24) {
        uint16x8x2_t in = vld2q_u16(src + x);
        uint8x8x3_t out;
        out.val[0] = vmovn_u16(vshrq_n_u16(in.val[0], 4));
        out.val[1] = vmovn_u16(vshrq_n_u16(in.val[1], 4));
        uint8x8_t lo0 = vmovn_u16(vandq_u16(in.val[0], vMask0F));
        uint8x8_t lo1 = vmovn_u16(vandq_u16(in.val[1], vMask0F));
        out.val[2] = vorr_u8(lo0, vshl_n_u8(lo1, 4));
        vst3_u8(p, out);
    }
#endif
    for (; x + 1 < width; x += 2, p += 3) {
        const uint16_t a = src[x];
        const uint16_t b = src[x + 1];
        p[0] = static_cast<uint8_t>(a >> 4);
        p[1] = static_cast<uint8_t>(b >> 4);
        p[2] = static_cast<uint8_t>((a & 0x0F) | ((b & 0x0F) << 4));
    }
    if (x < width) {
        const uint16_t a = src[x];
        p[0] = static_cast<uint8_t>(a >> 4);
        p[1] = 0;
        p[2] = static_cast<uint8_t>(a & 0x0F);
    }
}

// Estimates 12-bit Bayer green-channel high-frequency noise sigma on a 256x256 center window
// (smooth neighbor pairs only so real scene edges do not bias the noise floor estimate).
float measureRaw12NoiseSigma(const uint8_t* raw, int width, int height) {
    const int bpl = (width * 3) / 2;
    const int y0 = ((height / 2) - 128) & ~1;
    const int x0 = ((width / 2) - 128) & ~1;
    std::vector<uint16_t> row(width);
    double sumSq = 0.0;
    uint64_t cnt = 0;
    for (int y = y0; y < y0 + 256 && y < height; y += 2) {
        unpackRaw12Row(raw + static_cast<size_t>(y) * bpl, width, row.data());
        for (int x = x0 + 1; x + 2 < x0 + 256 && x + 2 < width; x += 2) {
            const int d = static_cast<int>(row[x]) - static_cast<int>(row[x + 2]);
            if (std::abs(d) < 160) {
                sumSq += static_cast<double>(d) * static_cast<double>(d);
                cnt++;
            }
        }
    }
    if (cnt < 64) return 0.0f;
    return static_cast<float>(std::sqrt(sumSq / (2.0 * static_cast<double>(cnt))));
}

// Fast NEON 2x2 Bayer quad-row unpack: unpacks 8 RGGB quads (32 raw pixels = 48 bytes) per
// iteration directly into L1-resident planar uint16_t R, G=(Gr+Gb)/2, B arrays.
inline void unpackQuadRow(const uint8_t* row0, int bpl, int quadCount, uint16_t* rDst,
                          uint16_t* gDst, uint16_t* bDst) {
    const uint8_t* p0 = row0;
    const uint8_t* p1 = row0 + bpl;
    int q = 0;
#if defined(__aarch64__)
    const uint16x8_t vMask0F = vdupq_n_u16(0x0F);
    for (; q + 8 <= quadCount; q += 8, p0 += 24, p1 += 24) {
        uint8x8x3_t v0 = vld3_u8(p0);
        uint8x8x3_t v1 = vld3_u8(p1);
        uint16x8_t r = vorrq_u16(vshll_n_u8(v0.val[0], 4), vandq_u16(vmovl_u8(v0.val[2]), vMask0F));
        uint16x8_t gr = vorrq_u16(vshll_n_u8(v0.val[1], 4), vmovl_u8(vshr_n_u8(v0.val[2], 4)));
        uint16x8_t gb = vorrq_u16(vshll_n_u8(v1.val[0], 4), vandq_u16(vmovl_u8(v1.val[2]), vMask0F));
        uint16x8_t b = vorrq_u16(vshll_n_u8(v1.val[1], 4), vmovl_u8(vshr_n_u8(v1.val[2], 4)));
        uint16x8_t g = vhaddq_u16(gr, gb);
        vst1q_u16(rDst + q, r);
        vst1q_u16(gDst + q, g);
        vst1q_u16(bDst + q, b);
    }
#endif
    for (; q < quadCount; q++, p0 += 3, p1 += 3) {
        rDst[q] = static_cast<uint16_t>((static_cast<uint16_t>(p0[0]) << 4) | (p0[2] & 0x0F));
        uint16_t gr = static_cast<uint16_t>((static_cast<uint16_t>(p0[1]) << 4) | (p0[2] >> 4));
        uint16_t gb = static_cast<uint16_t>((static_cast<uint16_t>(p1[0]) << 4) | (p1[2] & 0x0F));
        bDst[q] = static_cast<uint16_t>((static_cast<uint16_t>(p1[1]) << 4) | (p1[2] >> 4));
        gDst[q] = static_cast<uint16_t>((gr + gb) >> 1);
    }
}

inline void readQuad(const uint8_t* raw, int bpl, int qx, int qy, int& r, int& g, int& b) {
    const uint8_t* row0 = raw + (qy * 2) * bpl + qx * 3;
    const uint8_t* row1 = row0 + bpl;
    r = (static_cast<int>(row0[0]) << 4) | (row0[2] & 0x0F);
    int gr = (static_cast<int>(row0[1]) << 4) | (row0[2] >> 4);
    int gb = (static_cast<int>(row1[0]) << 4) | (row1[2] & 0x0F);
    b = (static_cast<int>(row1[1]) << 4) | (row1[2] >> 4);
    g = (gr + gb) >> 1;
}

inline int clamp10(int v) {
    return v < 0 ? 0 : (v > 1023 ? 1023 : v);
}

inline uint8_t clampU8(int v) {
    return static_cast<uint8_t>(v < 0 ? 0 : (v > 255 ? 255 : v));
}

inline int clamp959(int v) {
    return v < 0 ? 0 : (v > 959 ? 959 : v);
}

inline void processRgb(int r, int g, int b, int rGainQ8, int bGainQ8, int lscQ8, const int ccm[9],
                       const uint8_t* gammaLut, uint8_t& outR, uint8_t& outG, uint8_t& outB) {
    int rl = r > kBlackLevel ? (((r - kBlackLevel) * lscQ8) >> 8) : 0;
    int gl = g > kBlackLevel ? (((g - kBlackLevel) * lscQ8) >> 8) : 0;
    int bl = b > kBlackLevel ? (((b - kBlackLevel) * lscQ8) >> 8) : 0;
    const int maxRaw = std::max(rl, std::max(gl, bl));

    // Keep white-balanced channels UNCLAMPED before highlight compression so R/B WB gains
    // (~1.6x..2.0x) never hard-clip ahead of G and create magenta fringes around white surfaces.
    int rw = (rl * rGainQ8) >> 8;
    int gw = gl;
    int bw = (bl * bGainQ8) >> 8;
    const int maxWb = std::max(rw, std::max(gw, bw));

    // Hue-preserving filmic highlight shoulder across 640..1900 -> 640..959:
    // scales all 3 channels uniformly by the same ratio so whites retain texture & zero color shift.
    if (maxWb > 640) {
        const int over = maxWb - 640;
        const int target = 640 + (319 * over) / (over + 319);
        rw = (rw * target) / maxWb;
        gw = (gw * target) / maxWb;
        bw = (bw * target) / maxWb;
    }

    // Only when raw sensor channels themselves clip (840..959), smoothly blend toward neutral
    // achromatic white so clipped lamps/windows stay pure white instead of tinting.
    if (maxRaw > 840) {
        const int alpha = std::min(128, ((maxRaw - 840) * 128) / 119);
        const int hi = std::max(rw, std::max(gw, bw));
        rw += ((hi - rw) * alpha) >> 7;
        gw += ((hi - gw) * alpha) >> 7;
        bw += ((hi - bw) * alpha) >> 7;
    }

    rw = clamp959(rw);
    gw = clamp959(gw);
    bw = clamp959(bw);

    const int cr = (ccm[0] * rw + ccm[1] * gw + ccm[2] * bw) >> 8;
    const int cg = (ccm[3] * rw + ccm[4] * gw + ccm[5] * bw) >> 8;
    const int cb = (ccm[6] * rw + ccm[7] * gw + ccm[8] * bw) >> 8;

    outR = gammaLut[clamp10(cr)];
    outG = gammaLut[clamp10(cg)];
    outB = gammaLut[clamp10(cb)];
}

// Clamps isolated single-pixel hot/dead/PDAF outliers against their 4 same-color Bayer neighbors.
inline int cleanBayerPel(const uint16_t* rM2, const uint16_t* r0, const uint16_t* rP2, int x) {
    const int c = r0[x];
    const int a = r0[x - 2], b = r0[x + 2], u = rM2[x], d = rP2[x];
    const int lo = std::min(std::min(a, b), std::min(u, d)) - 28;
    const int hi = std::max(std::max(a, b), std::max(u, d)) + 28;
    return c < lo ? lo : (c > hi ? hi : c);
}

// Fast NEON 3x3 bilateral chroma noise reduction + cored luma unsharp mask.
// Precomputes per-row Y/U/V once (eliminating 9x redundant conversions) and replaces 43M integer
// divisions on 20 MP stills with a 17-entry Q12 reciprocal LUT + ARM64 NEON 8-wide inner loop.
inline void rgbRowToYuvCoCg(const uint8_t* rgb, int16_t* yOut, int16_t* uOut, int16_t* vOut,
                            int width) {
    int x = 0;
#if defined(__aarch64__)
    for (; x + 16 <= width; x += 16) {
        uint8x16x3_t p = vld3q_u8(rgb + x * 3);
        int16x8_t rLo = vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(p.val[0])));
        int16x8_t gLo = vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(p.val[1])));
        int16x8_t bLo = vreinterpretq_s16_u16(vmovl_u8(vget_low_u8(p.val[2])));
        int16x8_t yLo = vshrq_n_s16(vaddq_s16(vaddq_s16(rLo, bLo), vshlq_n_s16(gLo, 1)), 2);
        vst1q_s16(yOut + x, yLo);
        vst1q_s16(uOut + x, vsubq_s16(rLo, gLo));
        vst1q_s16(vOut + x, vsubq_s16(bLo, gLo));

        int16x8_t rHi = vreinterpretq_s16_u16(vmovl_high_u8(p.val[0]));
        int16x8_t gHi = vreinterpretq_s16_u16(vmovl_high_u8(p.val[1]));
        int16x8_t bHi = vreinterpretq_s16_u16(vmovl_high_u8(p.val[2]));
        int16x8_t yHi = vshrq_n_s16(vaddq_s16(vaddq_s16(rHi, bHi), vshlq_n_s16(gHi, 1)), 2);
        vst1q_s16(yOut + x + 8, yHi);
        vst1q_s16(uOut + x + 8, vsubq_s16(rHi, gHi));
        vst1q_s16(vOut + x + 8, vsubq_s16(bHi, gHi));
    }
#endif
    for (; x < width; x++) {
        const int r = rgb[x * 3 + 0];
        const int g = rgb[x * 3 + 1];
        const int b = rgb[x * 3 + 2];
        yOut[x] = static_cast<int16_t>((r + (g << 1) + b) >> 2);
        uOut[x] = static_cast<int16_t>(r - g);
        vOut[x] = static_cast<int16_t>(b - g);
    }
}

inline void enhanceYuvRowFast(const int16_t* yUp, const int16_t* uUp, const int16_t* vUp,
                              const int16_t* yMid, const int16_t* uMid, const int16_t* vMid,
                              const int16_t* yDn, const int16_t* uDn, const int16_t* vDn,
                              const uint8_t* rawMid, uint8_t* dstRow, int width, int chromaLumaThr,
                              int lumaCore, int sharpGain) {
    if (width < 3) {
        memcpy(dstRow, rawMid, static_cast<size_t>(width) * 3);
        return;
    }
    dstRow[0] = rawMid[0];
    dstRow[1] = rawMid[1];
    dstRow[2] = rawMid[2];

    // Q12 reciprocals for wChroma in [0..16] (wChroma >= 4 because center pixel always matches).
    static constexpr int16_t kRecipQ12[17] = {
            0,   4096, 2048, 1365, 1024, 819, 683, 585, 512,
            455, 410,  372,  341,  315,  293, 273, 256,
    };

    int x = 1;
#if defined(__aarch64__)
    const int16x8_t vThr = vdupq_n_s16(static_cast<int16_t>(chromaLumaThr));
    const int16x8_t vCore = vdupq_n_s16(static_cast<int16_t>(lumaCore));
    const int16x8_t vGain = vdupq_n_s16(static_cast<int16_t>(sharpGain));
    const int16x8_t vZero = vdupq_n_s16(0);
    const int16x8_t vOne = vdupq_n_s16(1);
    const int16x8_t vTwo = vdupq_n_s16(2);
    const int16x8_t vFour = vdupq_n_s16(4);
    const int16x8_t vEight = vdupq_n_s16(8);
    const int16x8_t v255 = vdupq_n_s16(255);
    // Q15 reciprocals round(32768 / w) for w in [4..16] (indexed by wSum - 4).
    static constexpr uint8_t kRecipQ15Lo[16] = {
            0x00, 0x9A, 0x55, 0x49, 0x00, 0x39, 0xCD, 0xA3,
            0xAB, 0xD9, 0x25, 0x89, 0x00, 0x00, 0x00, 0x00,
    };
    static constexpr uint8_t kRecipQ15Hi[16] = {
            0x20, 0x19, 0x15, 0x12, 0x10, 0x0E, 0x0C, 0x0B,
            0x0A, 0x09, 0x09, 0x08, 0x08, 0x08, 0x08, 0x08,
    };
    const uint8x16_t vRecLo = vld1q_u8(kRecipQ15Lo);
    const uint8x16_t vRecHi = vld1q_u8(kRecipQ15Hi);
    const uint8x8_t vZeroU8 = vdup_n_u8(0);

    auto accumNbr = [&](int16x8_t yn, int16x8_t un, int16x8_t vn, int16x8_t y0, int16x8_t wVec,
                        int shiftW, int16x8_t& sumU, int16x8_t& sumV, int16x8_t& wSum) {
        uint16x8_t mask = vcleq_s16(vabdq_s16(yn, y0), vThr);
        int16x8_t m = vreinterpretq_s16_u16(mask);
        int16x8_t uW = (shiftW == 1) ? vshlq_n_s16(un, 1) : un;
        int16x8_t vW = (shiftW == 1) ? vshlq_n_s16(vn, 1) : vn;
        sumU = vaddq_s16(sumU, vandq_s16(uW, m));
        sumV = vaddq_s16(sumV, vandq_s16(vW, m));
        wSum = vaddq_s16(wSum, vandq_s16(wVec, m));
    };

    for (; x + 8 <= width - 1; x += 8) {
        int16x8_t y0 = vld1q_s16(yMid + x);
        int16x8_t u0 = vld1q_s16(uMid + x);
        int16x8_t v0 = vld1q_s16(vMid + x);

        int16x8_t yUL = vld1q_s16(yUp + x - 1);
        int16x8_t yUM = vld1q_s16(yUp + x);
        int16x8_t yUR = vld1q_s16(yUp + x + 1);
        int16x8_t yML = vld1q_s16(yMid + x - 1);
        int16x8_t yMR = vld1q_s16(yMid + x + 1);
        int16x8_t yDL = vld1q_s16(yDn + x - 1);
        int16x8_t yDM = vld1q_s16(yDn + x);
        int16x8_t yDR = vld1q_s16(yDn + x + 1);

        // 3x3 Gaussian blur of Y: (UL+UR+DL+DR) + 2*(UM+ML+MR+DM) + 4*y0
        int16x8_t cSum = vaddq_s16(vaddq_s16(yUL, yUR), vaddq_s16(yDL, yDR));
        int16x8_t eSum = vaddq_s16(vaddq_s16(yUM, yDM), vaddq_s16(yML, yMR));
        int16x8_t sumY = vaddq_s16(vaddq_s16(cSum, vshlq_n_s16(eSum, 1)), vshlq_n_s16(y0, 2));
        int16x8_t yBlur = vshrq_n_s16(vaddq_s16(sumY, vEight), 4);

        // Bilateral chroma accumulation (center weight = 4 always included)
        int16x8_t sumU = vshlq_n_s16(u0, 2);
        int16x8_t sumV = vshlq_n_s16(v0, 2);
        int16x8_t wSum = vFour;
        accumNbr(yUL, vld1q_s16(uUp + x - 1), vld1q_s16(vUp + x - 1), y0, vOne, 0, sumU, sumV, wSum);
        accumNbr(yUM, vld1q_s16(uUp + x), vld1q_s16(vUp + x), y0, vTwo, 1, sumU, sumV, wSum);
        accumNbr(yUR, vld1q_s16(uUp + x + 1), vld1q_s16(vUp + x + 1), y0, vOne, 0, sumU, sumV, wSum);
        accumNbr(yML, vld1q_s16(uMid + x - 1), vld1q_s16(vMid + x - 1), y0, vTwo, 1, sumU, sumV, wSum);
        accumNbr(yMR, vld1q_s16(uMid + x + 1), vld1q_s16(vMid + x + 1), y0, vTwo, 1, sumU, sumV, wSum);
        accumNbr(yDL, vld1q_s16(uDn + x - 1), vld1q_s16(vDn + x - 1), y0, vOne, 0, sumU, sumV, wSum);
        accumNbr(yDM, vld1q_s16(uDn + x), vld1q_s16(vDn + x), y0, vTwo, 1, sumU, sumV, wSum);
        accumNbr(yDR, vld1q_s16(uDn + x + 1), vld1q_s16(vDn + x + 1), y0, vOne, 0, sumU, sumV, wSum);

        uint8x8_t idx = vmovn_u16(vreinterpretq_u16_s16(vsubq_s16(wSum, vFour)));
        uint8x8_t rLo = vqtbl1_u8(vRecLo, idx);
        uint8x8_t rHi = vqtbl1_u8(vRecHi, idx);
        int16x8_t recQ15 = vreinterpretq_s16_u8(
                vzip1q_u8(vcombine_u8(rLo, vZeroU8), vcombine_u8(rHi, vZeroU8)));
        int16x8_t uOut = vqrdmulhq_s16(sumU, recQ15);
        int16x8_t vOut = vqrdmulhq_s16(sumV, recQ15);

        // Cored unsharp mask on Y
        int16x8_t diff = vsubq_s16(y0, yBlur);
        int16x8_t adiff = vabsq_s16(diff);
        uint16x8_t isCore = vcleq_s16(adiff, vCore);
        int16x8_t yDenoised = vsubq_s16(y0, vshrq_n_s16(diff, 1));
        int16x8_t boost = vshrq_n_s16(vmulq_s16(vsubq_s16(adiff, vCore), vGain), 4);
        uint16x8_t isPos = vcgtq_s16(diff, vZero);
        int16x8_t signedBoost = vbslq_s16(isPos, boost, vnegq_s16(boost));
        int16x8_t ySharp = vaddq_s16(y0, signedBoost);
        int16x8_t yFinal = vbslq_s16(isCore, yDenoised, ySharp);

        int16x8_t gFinal = vsubq_s16(yFinal, vshrq_n_s16(vaddq_s16(uOut, vOut), 2));
        int16x8_t rFinal = vaddq_s16(gFinal, uOut);
        int16x8_t bFinal = vaddq_s16(gFinal, vOut);

        uint8x8x3_t outRgb;
        outRgb.val[0] = vqmovun_s16(vminq_s16(vmaxq_s16(rFinal, vZero), v255));
        outRgb.val[1] = vqmovun_s16(vminq_s16(vmaxq_s16(gFinal, vZero), v255));
        outRgb.val[2] = vqmovun_s16(vminq_s16(vmaxq_s16(bFinal, vZero), v255));
        vst3_u8(dstRow + x * 3, outRgb);
    }
#endif
    for (; x < width - 1; x++) {
        const int y0 = yMid[x];
        const int sumY = yUp[x - 1] + 2 * yUp[x] + yUp[x + 1] + 2 * yMid[x - 1] + 4 * y0 +
                         2 * yMid[x + 1] + yDn[x - 1] + 2 * yDn[x] + yDn[x + 1];
        int sumU = 4 * uMid[x], sumV = 4 * vMid[x], wChroma = 4;
        auto addS = [&](int yn, int un, int vn, int w) {
            if (std::abs(yn - y0) <= chromaLumaThr) {
                sumU += un * w;
                sumV += vn * w;
                wChroma += w;
            }
        };
        addS(yUp[x - 1], uUp[x - 1], vUp[x - 1], 1);
        addS(yUp[x], uUp[x], vUp[x], 2);
        addS(yUp[x + 1], uUp[x + 1], vUp[x + 1], 1);
        addS(yMid[x - 1], uMid[x - 1], vMid[x - 1], 2);
        addS(yMid[x + 1], uMid[x + 1], vMid[x + 1], 2);
        addS(yDn[x - 1], uDn[x - 1], vDn[x - 1], 1);
        addS(yDn[x], uDn[x], vDn[x], 2);
        addS(yDn[x + 1], uDn[x + 1], vDn[x + 1], 1);

        const int yBlur = (sumY + 8) >> 4;
        const int rec = kRecipQ12[wChroma];
        const int uOut = (sumU * rec + 2048) >> 12;
        const int vOut = (sumV * rec + 2048) >> 12;
        const int diff = y0 - yBlur;
        const int adiff = std::abs(diff);
        int yOut = (adiff <= lumaCore)
                           ? (y0 - (diff >> 1))
                           : (y0 + (((adiff - lumaCore) * sharpGain) >> 4) * (diff > 0 ? 1 : -1));
        const int gOut = yOut - ((uOut + vOut) >> 2);
        uint8_t* dPx = dstRow + x * 3;
        dPx[0] = clampU8(gOut + uOut);
        dPx[1] = clampU8(gOut);
        dPx[2] = clampU8(gOut + vOut);
    }

    const int last = (width - 1) * 3;
    dstRow[last + 0] = rawMid[last + 0];
    dstRow[last + 1] = rawMid[last + 1];
    dstRow[last + 2] = rawMid[last + 2];
}

// Little-endian EXIF APP1 payload builder (no external libexif dependency).
void putU16LE(std::vector<uint8_t>& v, uint16_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
}
void putU32LE(std::vector<uint8_t>& v, uint32_t x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 16) & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 24) & 0xFF));
}

struct ExifEntry {
    uint16_t tag;
    uint16_t type;  // 2=ASCII, 3=SHORT, 4=LONG, 5=RATIONAL, 7=UNDEF
    uint32_t count;
    uint32_t inlineVal;
    std::vector<uint8_t> extra;
};

void writeIfd(std::vector<uint8_t>& tiff, const std::vector<ExifEntry>& entries,
              uint32_t nextIfdOffset) {
    const uint32_t ifdStart = static_cast<uint32_t>(tiff.size());
    const uint32_t dataBase = ifdStart + 2 + static_cast<uint32_t>(entries.size()) * 12 + 4;
    std::vector<uint8_t> data;
    putU16LE(tiff, static_cast<uint16_t>(entries.size()));
    for (const auto& e : entries) {
        putU16LE(tiff, e.tag);
        putU16LE(tiff, e.type);
        putU32LE(tiff, e.count);
        if (!e.extra.empty()) {
            uint32_t off = dataBase + static_cast<uint32_t>(data.size());
            putU32LE(tiff, off);
            data.insert(data.end(), e.extra.begin(), e.extra.end());
            if (data.size() & 1) data.push_back(0);
        } else {
            putU32LE(tiff, e.inlineVal);
        }
    }
    putU32LE(tiff, nextIfdOffset);
    tiff.insert(tiff.end(), data.begin(), data.end());
}

ExifEntry makeAscii(uint16_t tag, const char* s) {
    ExifEntry e {};
    e.tag = tag;
    e.type = 2;
    size_t len = strlen(s) + 1;
    e.count = static_cast<uint32_t>(len);
    if (len <= 4) {
        uint32_t v = 0;
        memcpy(&v, s, len);
        e.inlineVal = v;
    } else {
        e.extra.assign(reinterpret_cast<const uint8_t*>(s),
                       reinterpret_cast<const uint8_t*>(s) + len);
    }
    return e;
}

ExifEntry makeShort(uint16_t tag, uint16_t val) {
    return {tag, 3, 1, val, {}};
}

ExifEntry makeLong(uint16_t tag, uint32_t val) {
    return {tag, 4, 1, val, {}};
}

ExifEntry makeRational(uint16_t tag, uint32_t num, uint32_t den) {
    ExifEntry e {tag, 5, 1, 0, {}};
    putU32LE(e.extra, num);
    putU32LE(e.extra, den);
    return e;
}

std::vector<uint8_t> buildExifApp1(int encW, int encH, int64_t expNs, int32_t iso) {
    char dt[20] = "2026:12:23 00:00:00";
    time_t now = time(nullptr);
    struct tm tmLocal {};
    if (localtime_r(&now, &tmLocal)) {
        strftime(dt, sizeof(dt), "%Y:%m:%d %H:%M:%S", &tmLocal);
    }

    const uint32_t expUs =
            static_cast<uint32_t>(std::clamp<int64_t>(expNs / 1000LL, 100, 1000000));

    std::vector<ExifEntry> ifd0 = {
            makeAscii(0x010F, "Microsoft"),
            makeAscii(0x0110, "Lumia 950 XL"),
            makeShort(0x0112, 1),  // Top-left (pixels already rotated)
            makeRational(0x011A, 72, 1),
            makeRational(0x011B, 72, 1),
            makeShort(0x0128, 2),  // Inches
            makeAscii(0x0131, "relumia-950xl"),
            makeAscii(0x0132, dt),
            makeLong(0x8769, 0),  // ExifIFDPointer (patched below)
    };

    ExifEntry exifVer {0x9000, 7, 4, 0, {}};
    memcpy(&exifVer.inlineVal, "0231", 4);

    std::vector<ExifEntry> exifIfd = {
            makeRational(0x829A, expUs, 1000000),
            makeRational(0x829D, 19, 10),  // f/1.9
            makeShort(0x8827, static_cast<uint16_t>(std::clamp(iso, 50, 6400))),
            exifVer,
            makeAscii(0x9003, dt),
            makeAscii(0x9004, dt),
            makeRational(0x920A, 45, 10),  // 4.5 mm
            makeShort(0xA001, 1),          // sRGB
            makeLong(0xA002, static_cast<uint32_t>(encW)),
            makeLong(0xA003, static_cast<uint32_t>(encH)),
            makeShort(0xA405, 26),  // 26 mm 35mm-equiv
    };

    std::vector<uint8_t> tiff;
    tiff.reserve(512);
    tiff.push_back('I');
    tiff.push_back('I');
    putU16LE(tiff, 42);
    putU32LE(tiff, 8);

    const size_t ptrValPos = 8 + 2 + (ifd0.size() - 1) * 12 + 8;
    writeIfd(tiff, ifd0, 0);
    const uint32_t exifOffset = static_cast<uint32_t>(tiff.size());
    tiff[ptrValPos + 0] = static_cast<uint8_t>(exifOffset & 0xFF);
    tiff[ptrValPos + 1] = static_cast<uint8_t>((exifOffset >> 8) & 0xFF);
    tiff[ptrValPos + 2] = static_cast<uint8_t>((exifOffset >> 16) & 0xFF);
    tiff[ptrValPos + 3] = static_cast<uint8_t>((exifOffset >> 24) & 0xFF);
    writeIfd(tiff, exifIfd, 0);

    std::vector<uint8_t> app1 = {'E', 'x', 'i', 'f', 0, 0};
    app1.insert(app1.end(), tiff.begin(), tiff.end());
    return app1;
}

struct JpegMemDest {
    struct jpeg_destination_mgr pub;
    uint8_t* buf;
    size_t maxBytes;
    bool overflow;
};

void jpegInitDest(j_compress_ptr cinfo) {
    auto* dest = reinterpret_cast<JpegMemDest*>(cinfo->dest);
    dest->pub.next_output_byte = dest->buf;
    dest->pub.free_in_buffer = dest->maxBytes;
    dest->overflow = false;
}

boolean jpegEmptyBuf(j_compress_ptr cinfo) {
    auto* dest = reinterpret_cast<JpegMemDest*>(cinfo->dest);
    dest->overflow = true;
    dest->pub.next_output_byte = dest->buf;
    dest->pub.free_in_buffer = dest->maxBytes;
    return TRUE;
}

void jpegTermDest(j_compress_ptr) {}

size_t compressRgbToJpeg(const uint8_t* srcRgb, int encW, int encH, int quality, int64_t capExpNs,
                         int32_t capIso, uint8_t* dst, size_t maxDstBytes) {
    struct jpeg_compress_struct cinfo {};
    struct jpeg_error_mgr jerr {};
    cinfo.err = jpeg_std_error(&jerr);
    jpeg_create_compress(&cinfo);

    JpegMemDest memDest {};
    memDest.buf = dst;
    memDest.maxBytes = maxDstBytes;
    memDest.pub.init_destination = jpegInitDest;
    memDest.pub.empty_output_buffer = jpegEmptyBuf;
    memDest.pub.term_destination = jpegTermDest;
    cinfo.dest = &memDest.pub;

    cinfo.image_width = static_cast<JDIMENSION>(encW);
    cinfo.image_height = static_cast<JDIMENSION>(encH);
    cinfo.input_components = 3;
    cinfo.in_color_space = JCS_RGB;
    jpeg_set_defaults(&cinfo);
    cinfo.dct_method = JDCT_IFAST;
    jpeg_set_quality(&cinfo, std::clamp(quality, 50, 98), TRUE);
    jpeg_start_compress(&cinfo, TRUE);

    std::vector<uint8_t> exif = buildExifApp1(encW, encH, capExpNs, capIso);
    jpeg_write_marker(&cinfo, JPEG_APP0 + 1, exif.data(), static_cast<unsigned int>(exif.size()));

    JSAMPROW rows[16];
    while (cinfo.next_scanline < cinfo.image_height) {
        JDIMENSION batch = std::min<JDIMENSION>(16, cinfo.image_height - cinfo.next_scanline);
        for (JDIMENSION i = 0; i < batch; i++) {
            rows[i] = const_cast<JSAMPROW>(
                    srcRgb + static_cast<size_t>(cinfo.next_scanline + i) * encW * 3);
        }
        jpeg_write_scanlines(&cinfo, rows, batch);
    }
    jpeg_finish_compress(&cinfo);
    jpeg_destroy_compress(&cinfo);

    if (memDest.overflow) {
        LOG(ERROR) << "JPEG output overflowed buffer (" << maxDstBytes << " B)";
        return 0;
    }
    return maxDstBytes - memDest.pub.free_in_buffer;
}

}  // namespace

Imx230Camera::Imx230Camera() {
    initLuts();
    updateCcmForCct();
    for (int i = 0; i < kNumHelpers; i++) {
        mHelpers[i] = std::thread(&Imx230Camera::helperLoop, this, i);
    }
}

Imx230Camera::~Imx230Camera() {
    stop();
    {
        std::lock_guard<std::mutex> l(mPoolLock);
        mPoolStop = true;
    }
    mPoolCv.notify_all();
    for (int i = 0; i < kNumHelpers; i++) {
        if (mHelpers[i].joinable()) mHelpers[i].join();
    }
}

void Imx230Camera::helperLoop(int id) {
    uint64_t seenGen = 0;
    for (;;) {
        std::function<void(int, int)> task;
        int totalRows = 0;
        {
            std::unique_lock<std::mutex> l(mPoolLock);
            mPoolCv.wait(l, [&] { return mPoolStop || mPoolGen != seenGen; });
            if (mPoolStop) return;
            seenGen = mPoolGen;
            task = mPoolTask;
            totalRows = mPoolRows;
        }
        const int totalSlices = kNumHelpers + 1;
        const int slice = id + 1;
        const int y0 = ((totalRows * slice) / totalSlices) & ~1;
        const int y1 = (slice + 1 == totalSlices)
                               ? totalRows
                               : (((totalRows * (slice + 1)) / totalSlices) & ~1);
        if (y0 < y1 && task) {
            task(y0, y1);
        }
        {
            std::lock_guard<std::mutex> l(mPoolLock);
            if (--mPoolPending == 0) {
                mPoolDoneCv.notify_one();
            }
        }
    }
}

void Imx230Camera::parallelForRows(int totalRows, const std::function<void(int, int)>& fn) const {
    if (totalRows < 64) {
        fn(0, totalRows);
        return;
    }
    const int totalSlices = kNumHelpers + 1;
    const int y1 = (totalRows / totalSlices) & ~1;
    {
        std::lock_guard<std::mutex> l(mPoolLock);
        mPoolTask = fn;
        mPoolRows = totalRows;
        mPoolPending = kNumHelpers;
        mPoolGen++;
    }
    mPoolCv.notify_all();
    fn(0, y1);
    std::unique_lock<std::mutex> l(mPoolLock);
    mPoolDoneCv.wait(l, [&] { return mPoolPending == 0; });
    mPoolTask = nullptr;
}

void Imx230Camera::initLuts() {
    for (int i = 0; i < 1024; i++) {
        float x = static_cast<float>(i) / 959.0f;
        if (x > 1.0f) x = 1.0f;
        float y = (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
        float sc = y * y * (3.0f - 2.0f * y);
        y = 0.88f * y + 0.12f * sc;
        mGammaLut[i] = clampU8(static_cast<int>(y * 255.0f + 0.5f));
    }
    for (int i = 0; i <= 64; i++) {
        float r2 = static_cast<float>(i) / 64.0f;
        mLscLut[i] = static_cast<uint16_t>((1.0f + 0.30f * r2) * 256.0f + 0.5f);
    }
}

void Imx230Camera::updateCcmForCct() {
    if (mCct <= kCcmNodes[0].cct) {
        memcpy(mCcmQ8, kCcmNodes[0].m, sizeof(mCcmQ8));
        return;
    }
    if (mCct >= kCcmNodes[kCcmNodeCount - 1].cct) {
        memcpy(mCcmQ8, kCcmNodes[kCcmNodeCount - 1].m, sizeof(mCcmQ8));
        return;
    }
    for (int i = 0; i < kCcmNodeCount - 1; i++) {
        if (mCct >= kCcmNodes[i].cct && mCct <= kCcmNodes[i + 1].cct) {
            const float t = (mCct - kCcmNodes[i].cct) / (kCcmNodes[i + 1].cct - kCcmNodes[i].cct);
            for (int k = 0; k < 9; k++) {
                float v = (1.0f - t) * kCcmNodes[i].m[k] + t * kCcmNodes[i + 1].m[k];
                mCcmQ8[k] = static_cast<int>(std::lround(v));
            }
            // Enforce exact row sum = 256 on each row so neutral greys never drift.
            for (int row = 0; row < 3; row++) {
                int sum = mCcmQ8[row * 3] + mCcmQ8[row * 3 + 1] + mCcmQ8[row * 3 + 2];
                mCcmQ8[row * 3 + row] += (256 - sum);
            }
            return;
        }
    }
}

void Imx230Camera::applyHwIspParams(bool force) {
    if (!mUseHwIsp) return;

    const int wbR = std::clamp(static_cast<int>(std::lround(mRGain * 128.0f)), 32, 512);
    const int wbB = std::clamp(static_cast<int>(std::lround(mBGain * 128.0f)), 32, 512);
    if (force || std::abs(wbR - mLastHwWbR) >= 1 || std::abs(wbB - mLastHwWbB) >= 1) {
        char buf[48];
        snprintf(buf, sizeof(buf), "%d,128,%d\n", wbR, wbB);
        if (::android::base::WriteStringToFile(buf, kVfe46WbPath)) {
            mLastHwWbR = wbR;
            mLastHwWbB = wbB;
        }
    }

    bool ccmDirty = force;
    for (int i = 0; i < 9 && !ccmDirty; i++) {
        if (std::abs(mCcmQ8[i] - mLastHwCcm[i]) >= 2) ccmDirty = true;
    }
    if (ccmDirty) {
        char buf[128];
        snprintf(buf, sizeof(buf), "%d,%d,%d,%d,%d,%d,%d,%d,%d\n", mCcmQ8[0], mCcmQ8[1], mCcmQ8[2],
                 mCcmQ8[3], mCcmQ8[4], mCcmQ8[5], mCcmQ8[6], mCcmQ8[7], mCcmQ8[8]);
        if (::android::base::WriteStringToFile(buf, kVfe46CcmPath)) {
            memcpy(mLastHwCcm, mCcmQ8, sizeof(mLastHwCcm));
        }
    }

    if (force) {
        ::android::base::WriteStringToFile("2,256\n", kVfe46GammaPath);
    }

    const int lscMode = (mCct >= 5200.0f) ? 1 : (mCct < 3400.0f ? 3 : 2);
    if (force || lscMode != mLastHwLsc) {
        char buf[16];
        snprintf(buf, sizeof(buf), "%d\n", lscMode);
        if (::android::base::WriteStringToFile(buf, kVfe46LscPath)) {
            mLastHwLsc = lscMode;
        }
    }
}

bool Imx230Camera::discoverTopology() {
    int mfd = open("/dev/media0", O_RDWR);
    if (mfd < 0) {
        PLOG(ERROR) << "open /dev/media0";
        return false;
    }

    mEntPhy = mEntCsid = mEntIspif = mEntVfeRdi = mEntVfePix = 0;
    mDevPhy.clear();
    mDevCsid.clear();
    mDevIspif.clear();
    mDevVfeRdi.clear();
    mDevVideoRdi.clear();
    mDevVfePix.clear();
    mDevVideoPix.clear();
    mDevBinner.clear();
    mDevScaler.clear();
    mDevPixelArray.clear();
    mDevLens.clear();

    struct media_entity_desc ent {};
    ent.id = MEDIA_ENT_ID_FLAG_NEXT;
    while (xioctl(mfd, MEDIA_IOC_ENUM_ENTITIES, &ent) == 0) {
        std::string name(ent.name);
        std::string dn = (ent.dev.major || ent.dev.minor)
                                 ? findDevNode(ent.dev.major, ent.dev.minor)
                                 : std::string();
        if (name == "msm_csiphy0") {
            mEntPhy = ent.id;
            mDevPhy = dn;
        } else if (name == "msm_csid0") {
            mEntCsid = ent.id;
            mDevCsid = dn;
        } else if (name == "msm_ispif0") {
            mEntIspif = ent.id;
            mDevIspif = dn;
        } else if (name == "msm_vfe0_rdi0") {
            mEntVfeRdi = ent.id;
            mDevVfeRdi = dn;
        } else if (name == "msm_vfe0_video0") {
            mDevVideoRdi = dn;
        } else if (name == "msm_vfe0_pix") {
            mEntVfePix = ent.id;
            mDevVfePix = dn;
        } else if (name == "msm_vfe0_video3") {
            mDevVideoPix = dn;
        } else if (name.find("binner") != std::string::npos) {
            mDevBinner = dn;
        } else if (name.find("scaler") != std::string::npos) {
            mDevScaler = dn;
        } else if (name.find("pixel_array") != std::string::npos) {
            mDevPixelArray = dn;
        } else if (name.find("bu242xx") != std::string::npos) {
            mDevLens = dn;
        }
        ent.id |= MEDIA_ENT_ID_FLAG_NEXT;
    }

    if (!mEntPhy || !mEntCsid || !mEntIspif || !mEntVfeRdi || mDevVideoRdi.empty() ||
        mDevScaler.empty() || mDevPixelArray.empty()) {
        LOG(ERROR) << "incomplete CAMSS/IMX230 topology on /dev/media0";
        close(mfd);
        return false;
    }

    mHwIspAvailable = (mEntVfePix != 0 && !mDevVfePix.empty() && !mDevVideoPix.empty());
    bool ok = setupLink(mfd, mEntPhy, 1, mEntCsid, 0, true) &&
              setupLink(mfd, mEntCsid, 1, mEntIspif, 0, true);
    close(mfd);
    LOG(INFO) << "CAMSS topology: RDI0=" << mDevVideoRdi
              << " HW_PIX=" << (mHwIspAvailable ? mDevVideoPix : std::string("unavailable"));
    return ok;
}

bool Imx230Camera::switchIspifRoute(bool toPix) {
    int mfd = open("/dev/media0", O_RDWR);
    if (mfd < 0) {
        PLOG(ERROR) << "open /dev/media0";
        return false;
    }
    bool ok = false;
    if (toPix) {
        if (!mHwIspAvailable) {
            close(mfd);
            return false;
        }
        setupLink(mfd, mEntIspif, 1, mEntVfeRdi, 0, false);
        ok = setupLink(mfd, mEntIspif, 1, mEntVfePix, 0, true);
    } else {
        if (mHwIspAvailable) {
            setupLink(mfd, mEntIspif, 1, mEntVfePix, 0, false);
        }
        ok = setupLink(mfd, mEntIspif, 1, mEntVfeRdi, 0, true);
    }
    close(mfd);
    if (ok) mRouteIsPix = toPix;
    return ok;
}

int Imx230Camera::queryMaxExposure() const {
    if (mPixelArrayFd < 0) return 2074;
    struct v4l2_queryctrl qc {};
    qc.id = kCtrlExposure;
    if (xioctl(mPixelArrayFd, VIDIOC_QUERYCTRL, &qc) == 0 && qc.maximum > 100) {
        return qc.maximum;
    }
    return (mStreamH > kRawH) ? 4082 : 2074;
}

void Imx230Camera::querySensorLineNs() {
    mLineNs = (mStreamW > kRawW) ? 30603LL : 15058LL;
    if (mPixelArrayFd < 0) return;
    int64_t pixRate = 0, hBlank = 0;
    if (getExtCtrlFd(mPixelArrayFd, kCtrlPixelRate, &pixRate) &&
        getExtCtrlFd(mPixelArrayFd, kCtrlHBlank, &hBlank) && pixRate > 10000000LL) {
        // ccs reports HBLANK = LINE_LENGTH_PCK - pa_src.width (not full 5344 width).
        int64_t linePixels = static_cast<int64_t>(mPaW) + hBlank;
        int64_t ns = (linePixels * 1000000000LL) / pixRate;
        if (ns >= 5000LL && ns <= 100000LL) {
            mLineNs = ns;
        }
    }
}

bool Imx230Camera::configureAndStartPixStream(int numBufs, bool tryDmabuf) {
    if (!mHwIspAvailable || !switchIspifRoute(true)) return false;

    if (!setCtrlPath(mDevScaler, kCtrlLinkFreq, 8) && !setCtrlPath(mDevScaler, kCtrlLinkFreq, 3) &&
        !setCtrlPath(mDevScaler, kCtrlLinkFreq, 1)) {
        setCtrlPath(mDevScaler, kCtrlLinkFreq, 0);
    }

    // Native 16:9 sensor WOI crop (matches W10M 0AEACA05.dcc 0xFF03 5344x3008 -> 2672x1504
    // and 0xFF0D 5136x2896 -> 4x4 binned 1284x724 @ 60 fps) eliminates wasted VFE rows in video.
    uint32_t paLeft = 0, paTop = 0, paW = kFullW, paH = kFullH;
    uint32_t binW = kRawW, binH = kRawH;
    if (mHighSpeed60 && mSensorCrop16x9) {
        paLeft = 104;
        paTop = 560;
        paW = 5136;
        paH = 2896;
        binW = 1284;
        binH = 724;
    } else if (mSensorCrop16x9) {
        paLeft = 0;
        paTop = 504;
        paW = 5344;
        paH = 3008;
        binW = 2672;
        binH = 1504;
    }

    uint32_t gotBinW = binW, gotBinH = binH;
    setSubdevSelection(mDevPixelArray, 0, V4L2_SEL_TGT_CROP, paW, paH, nullptr, nullptr, paLeft,
                       paTop);
    setSubdevFmt(mDevPixelArray, 0, paW, paH, kMediaBusFmtSrggb12);
    if (!mDevBinner.empty()) {
        setSubdevFmt(mDevBinner, 0, paW, paH, kMediaBusFmtSrggb12);
        setSubdevSelection(mDevBinner, 0, V4L2_SEL_TGT_COMPOSE, binW, binH, &gotBinW, &gotBinH);
        setSubdevFmt(mDevBinner, 1, gotBinW, gotBinH, kMediaBusFmtSrggb12);
    }
    // If 4x4 binning (0xFF0D) was not accepted by ccs binner, fall back to W10M 0xFF0E
    // (3584x2016 -> 2x2 1792x1008, VBLANK=99, FLL=1107 -> exact 60.0 fps in RAW12 @ 600 MHz!).
    if (mHighSpeed60 && (gotBinW != binW || gotBinH != binH)) {
        LOG(INFO) << "4x4 binner returned " << gotBinW << "x" << gotBinH
                  << "; falling back to W10M 0xFF0E 2x2 1792x1008 (60.0 fps RAW12)";
        paLeft = 880;
        paTop = 1000;
        paW = 3584;
        paH = 2016;
        binW = 1792;
        binH = 1008;
        setSubdevSelection(mDevPixelArray, 0, V4L2_SEL_TGT_CROP, paW, paH, nullptr, nullptr,
                           paLeft, paTop);
        setSubdevFmt(mDevPixelArray, 0, paW, paH, kMediaBusFmtSrggb12);
        setSubdevFmt(mDevBinner, 0, paW, paH, kMediaBusFmtSrggb12);
        setSubdevSelection(mDevBinner, 0, V4L2_SEL_TGT_COMPOSE, binW, binH, &gotBinW, &gotBinH);
        setSubdevFmt(mDevBinner, 1, gotBinW, gotBinH, kMediaBusFmtSrggb12);
    }
    binW = gotBinW;
    binH = gotBinH;

    if (!setSubdevFmt(mDevScaler, 0, binW, binH, kMediaBusFmtSrggb12) ||
        !setSubdevSelection(mDevScaler, 0, V4L2_SEL_TGT_CROP, binW, binH) ||
        !setSubdevFmt(mDevScaler, 1, binW, binH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevPhy, 0, binW, binH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevCsid, 0, binW, binH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevIspif, 0, binW, binH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevVfePix, 0, binW, binH, kMediaBusFmtSrggb12) ||
        !setSubdevSelection(mDevVfePix, 0, V4L2_SEL_TGT_COMPOSE, mPixComposeW, mPixComposeH) ||
        !setSubdevSelection(mDevVfePix, 1, V4L2_SEL_TGT_CROP, mPixW, mPixH, nullptr, nullptr, 0,
                            mPixCropTop) ||
        !setSubdevFmt(mDevVfePix, 1, mPixW, mPixH, kMediaBusFmtYuyv8_1_5X8)) {
        return false;
    }

    if (mPixelArrayFd < 0) {
        mPixelArrayFd = open(mDevPixelArray.c_str(), O_RDWR);
        if (mPixelArrayFd < 0) {
            PLOG(ERROR) << "open " << mDevPixelArray;
            return false;
        }
    }
    mPaW = static_cast<int>(paW);
    mStreamW = static_cast<int>(binW);
    mStreamH = static_cast<int>(binH);
    mUseHwIsp = true;
    querySensorLineNs();
    setCtrlFd(mPixelArrayFd, kCtrlTestPattern, 0);
    // Program VBLANK for target rate (LLP=6024, RAW12 @ 600 MHz -> 15.060 us/line):
    //   0xFF0D 4x4 1284x724 -> 60.0 fps (FLL=1107, vblank=383)
    //   0xFF0E 2x2 1792x1008 -> 60.0 fps (FLL=1107, vblank=99)
    //   0xFF03 2x2 2672x1504 -> 32.8 fps (FLL=2024, vblank=520, keeps 30 ms low-light exposure)
    //   2x2 4:3 Photo 2672x2008 -> 31.71 fps (FLL=2094, vblank=86)
    int targetVblank = 86;
    if (mHighSpeed60 && binH <= 800) {
        targetVblank = 383;
    } else if (mHighSpeed60 && binH <= 1020) {
        targetVblank = 99;
    } else if (mSensorCrop16x9 && binH <= 1600) {
        targetVblank = mHighSpeed60 ? 86 : 520;
    }
    setCtrlFd(mPixelArrayFd, kCtrlVBlank, targetVblank);
    mMaxExposure = queryMaxExposure();
    mExposure = std::min(mExposure, mMaxExposure);
    applyExposureAndGain();
    updateCcmForCct();
    applyHwIspParams(/*force=*/true);
    setHardwarePdafEnabled(true);

    mVideoFd = open(mDevVideoPix.c_str(), O_RDWR | O_NONBLOCK);
    if (mVideoFd < 0) {
        PLOG(ERROR) << "open " << mDevVideoPix;
        mUseHwIsp = false;
        return false;
    }

    const size_t minUvOff = static_cast<size_t>(mPixYStride) * mPixH;
    if (mPixYStride < mPixW || (mPixYStride % 8) != 0) mPixYStride = mPixW;
    if (!tryDmabuf) {
        mPixYStride = mPixW;
        mPixUvOff = static_cast<size_t>(mPixW) * mPixH;
    } else if (mPixUvOff < minUvOff) {
        mPixUvOff = minUvOff;
    }
    const size_t nv12Bytes = mPixUvOff + static_cast<size_t>(mPixYStride) * (mPixH / 2);

    struct v4l2_format fmt {};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = mPixW;
    fmt.fmt.pix_mp.height = mPixH;
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_NV12;
    fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
    fmt.fmt.pix_mp.num_planes = 1;
    fmt.fmt.pix_mp.plane_fmt[0].bytesperline = static_cast<uint32_t>(mPixYStride);
    fmt.fmt.pix_mp.plane_fmt[0].sizeimage = static_cast<uint32_t>(nv12Bytes);
    if (xioctl(mVideoFd, VIDIOC_S_FMT, &fmt) < 0) {
        PLOG(ERROR) << "VIDIOC_S_FMT NV12 on " << mDevVideoPix;
        stopStreamOnly();
        mUseHwIsp = false;
        return false;
    }
    mPixYStride = static_cast<int>(fmt.fmt.pix_mp.plane_fmt[0].bytesperline);
    const size_t uvBytes = static_cast<size_t>(mPixYStride) * (mPixH / 2);
    const size_t gotSize = fmt.fmt.pix_mp.plane_fmt[0].sizeimage;
    mPixUvOff = (gotSize > static_cast<size_t>(mPixYStride) * mPixH + uvBytes)
                        ? (gotSize - uvBytes)
                        : (static_cast<size_t>(mPixYStride) * mPixH);

    // Attempt true zero-copy V4L2_MEMORY_DMABUF for HW PIX NV12 streams (both 1280x960 Photo
    // preview and 1920x1080 Full HD Video with padded Y slice height via camss-video patch 0810)
    // so VFE 4.6 writes directly into gralloc/encoder buffers with 0.00 ms CPU copy.
    if (tryDmabuf && (mPixW % 16 == 0)) {
        bool dmabufOk = true;
        for (int i = 0; i < kNumScratchDmabufs; i++) {
            mScratchFds[i] = allocSystemDmabuf(gotSize);
            if (mScratchFds[i] < 0) {
                dmabufOk = false;
                break;
            }
            mScratchPtrs[i] =
                    mmap(nullptr, gotSize, PROT_READ, MAP_SHARED, mScratchFds[i], 0);
            if (mScratchPtrs[i] == MAP_FAILED) {
                mScratchPtrs[i] = nullptr;
            }
        }
        if (dmabufOk) {
            struct v4l2_requestbuffers dreq {};
            dreq.count = kMaxDmabufSlots;
            dreq.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            dreq.memory = V4L2_MEMORY_DMABUF;
            if (xioctl(mVideoFd, VIDIOC_REQBUFS, &dreq) < 0 || dreq.count < 4) {
                PLOG(WARNING) << "VIDIOC_REQBUFS DMABUF failed; falling back to MMAP";
                dmabufOk = false;
            }
        }
        if (dmabufOk) {
            mDmabufLen = gotSize;
            mDmabufQueued = 0;
            mSlotUseSeq = 0;
            for (int i = 0; i < kMaxDmabufSlots; i++) {
                mSlotInVfe[i] = false;
                mSlotBufId[i] = -1;
                mSlotFd[i] = -1;
                mSlotLastUsed[i] = 0;
            }
            for (int i = 0; i < kNumScratchDmabufs; i++) {
                if (!queueScratchSlot(i)) {
                    dmabufOk = false;
                    break;
                }
            }
        }
        if (dmabufOk) {
            enum v4l2_buf_type dtype = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            if (xioctl(mVideoFd, VIDIOC_STREAMON, &dtype) < 0) {
                PLOG(WARNING) << "VIDIOC_STREAMON PIX DMABUF failed; falling back to MMAP";
                dmabufOk = false;
            }
        }
        if (dmabufOk) {
            applyExposureAndGain();
            mStreaming = true;
            mUseDmabuf = true;
            LOG(INFO) << "IMX230 VFE 4.6 HW PIX zero-copy DMABUF streaming started (" << mStreamW
                      << "x" << mStreamH << " -> " << mPixW << "x" << mPixH
                      << " NV12, stride=" << mPixYStride << ", uvOff=" << mPixUvOff
                      << ", size=" << mDmabufLen << ", line=" << mLineNs
                      << " ns, maxExp=" << mMaxExposure << ")";
            return true;
        }
        // Clean up failed DMABUF attempt and fall through cleanly to compact MMAP.
        for (int i = 0; i < kNumScratchDmabufs; i++) {
            if (mScratchPtrs[i]) {
                munmap(mScratchPtrs[i], gotSize);
                mScratchPtrs[i] = nullptr;
            }
            if (mScratchFds[i] >= 0) {
                close(mScratchFds[i]);
                mScratchFds[i] = -1;
            }
        }
        mUseDmabuf = false;
        mDmabufQueued = 0;
        mPixYStride = mPixW;
        mPixUvOff = static_cast<size_t>(mPixW) * mPixH;
        fmt.fmt.pix_mp.plane_fmt[0].bytesperline = static_cast<uint32_t>(mPixW);
        fmt.fmt.pix_mp.plane_fmt[0].sizeimage = static_cast<uint32_t>(mPixUvOff + (mPixUvOff / 2));
        close(mVideoFd);
        mVideoFd = open(mDevVideoPix.c_str(), O_RDWR | O_NONBLOCK);
        if (mVideoFd < 0 || xioctl(mVideoFd, VIDIOC_S_FMT, &fmt) < 0) {
            stopStreamOnly();
            mUseHwIsp = false;
            return false;
        }
    }

    struct v4l2_requestbuffers req {};
    req.count = static_cast<uint32_t>(std::clamp(numBufs, 2, kNumBufs));
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(mVideoFd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        PLOG(ERROR) << "VIDIOC_REQBUFS PIX";
        stopStreamOnly();
        mUseHwIsp = false;
        return false;
    }

    for (unsigned i = 0; i < req.count && i < kNumBufs; i++) {
        struct v4l2_buffer b {};
        struct v4l2_plane pl {};
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        b.memory = V4L2_MEMORY_MMAP;
        b.index = i;
        b.m.planes = &pl;
        b.length = 1;
        if (xioctl(mVideoFd, VIDIOC_QUERYBUF, &b) < 0) {
            PLOG(ERROR) << "VIDIOC_QUERYBUF PIX";
            stopStreamOnly();
            mUseHwIsp = false;
            return false;
        }
        mBufs[i].len = pl.length;
        mBufs[i].ptr =
                mmap(nullptr, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, mVideoFd, pl.m.mem_offset);
        if (mBufs[i].ptr == MAP_FAILED) {
            mBufs[i].ptr = nullptr;
            PLOG(ERROR) << "mmap PIX";
            stopStreamOnly();
            mUseHwIsp = false;
            return false;
        }
        if (xioctl(mVideoFd, VIDIOC_QBUF, &b) < 0) {
            PLOG(ERROR) << "VIDIOC_QBUF PIX";
            stopStreamOnly();
            mUseHwIsp = false;
            return false;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(mVideoFd, VIDIOC_STREAMON, &type) < 0) {
        PLOG(ERROR) << "VIDIOC_STREAMON PIX";
        stopStreamOnly();
        mUseHwIsp = false;
        return false;
    }

    // Re-apply exposure/gain after STREAMON so ccs is guaranteed to apply our values.
    applyExposureAndGain();
    mStreaming = true;
    LOG(INFO) << "IMX230 VFE 4.6 HW PIX streaming started (" << mStreamW << "x" << mStreamH << " -> "
              << mPixComposeW << "x" << mPixComposeH << " crop +" << mPixCropTop << " -> " << mPixW
              << "x" << mPixH << " NV12, line=" << mLineNs << " ns, maxExp=" << mMaxExposure << ")";
    return true;
}

bool Imx230Camera::configureAndStartRdiStream(int w, int h, int numBufs) {
    if (!switchIspifRoute(false)) return false;

    if (!setCtrlPath(mDevScaler, kCtrlLinkFreq, 8) && !setCtrlPath(mDevScaler, kCtrlLinkFreq, 3) &&
        !setCtrlPath(mDevScaler, kCtrlLinkFreq, 1)) {
        setCtrlPath(mDevScaler, kCtrlLinkFreq, 0);
    }

    setSubdevSelection(mDevPixelArray, 0, V4L2_SEL_TGT_CROP, kFullW, kFullH);
    setSubdevFmt(mDevPixelArray, 0, kFullW, kFullH, kMediaBusFmtSrggb12);
    if (!mDevBinner.empty()) {
        setSubdevFmt(mDevBinner, 0, kFullW, kFullH, kMediaBusFmtSrggb12);
        setSubdevSelection(mDevBinner, 0, V4L2_SEL_TGT_COMPOSE, w, h);
        setSubdevFmt(mDevBinner, 1, w, h, kMediaBusFmtSrggb12);
    }

    if (!setSubdevFmt(mDevScaler, 0, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevSelection(mDevScaler, 0, V4L2_SEL_TGT_CROP, w, h) ||
        !setSubdevFmt(mDevScaler, 1, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevPhy, 0, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevCsid, 0, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevIspif, 0, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevVfeRdi, 0, w, h, kMediaBusFmtSrggb12)) {
        return false;
    }

    if (mPixelArrayFd < 0) {
        mPixelArrayFd = open(mDevPixelArray.c_str(), O_RDWR);
        if (mPixelArrayFd < 0) {
            PLOG(ERROR) << "open " << mDevPixelArray;
            return false;
        }
    }
    mPaW = kFullW;
    mStreamW = w;
    mStreamH = h;
    mUseHwIsp = false;
    querySensorLineNs();
    mMaxExposure = queryMaxExposure();
    mExposure = std::min(mExposure, mMaxExposure);
    setCtrlFd(mPixelArrayFd, kCtrlTestPattern, 0);
    applyExposureAndGain();

    mVideoFd = open(mDevVideoRdi.c_str(), O_RDWR | O_NONBLOCK);
    if (mVideoFd < 0) {
        PLOG(ERROR) << "open " << mDevVideoRdi;
        return false;
    }

    struct v4l2_format fmt {};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = w;
    fmt.fmt.pix_mp.height = h;
    fmt.fmt.pix_mp.pixelformat = v4l2_fourcc('p', 'R', 'C', 'C');
    fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
    fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(mVideoFd, VIDIOC_S_FMT, &fmt) < 0) {
        PLOG(ERROR) << "VIDIOC_S_FMT pRCC";
        stopStreamOnly();
        return false;
    }

    struct v4l2_requestbuffers req {};
    req.count = static_cast<uint32_t>(std::clamp(numBufs, 2, kNumBufs));
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(mVideoFd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        PLOG(ERROR) << "VIDIOC_REQBUFS RDI0";
        stopStreamOnly();
        return false;
    }

    for (unsigned i = 0; i < req.count && i < kNumBufs; i++) {
        struct v4l2_buffer b {};
        struct v4l2_plane pl {};
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        b.memory = V4L2_MEMORY_MMAP;
        b.index = i;
        b.m.planes = &pl;
        b.length = 1;
        if (xioctl(mVideoFd, VIDIOC_QUERYBUF, &b) < 0) {
            PLOG(ERROR) << "VIDIOC_QUERYBUF RDI0";
            stopStreamOnly();
            return false;
        }
        mBufs[i].len = pl.length;
        mBufs[i].ptr =
                mmap(nullptr, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, mVideoFd, pl.m.mem_offset);
        if (mBufs[i].ptr == MAP_FAILED) {
            mBufs[i].ptr = nullptr;
            PLOG(ERROR) << "mmap RDI0";
            stopStreamOnly();
            return false;
        }
        if (xioctl(mVideoFd, VIDIOC_QBUF, &b) < 0) {
            PLOG(ERROR) << "VIDIOC_QBUF RDI0";
            stopStreamOnly();
            return false;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(mVideoFd, VIDIOC_STREAMON, &type) < 0) {
        PLOG(ERROR) << "VIDIOC_STREAMON RDI0";
        stopStreamOnly();
        return false;
    }

    // Re-apply exposure & gain after STREAMON so 20 MP captures always honor exact AE values.
    applyExposureAndGain();
    mStreaming = true;
    LOG(INFO) << "IMX230 RDI0 streaming started (" << w << "x" << h << " pRCC, line=" << mLineNs
              << " ns, maxExp=" << mMaxExposure << ")";
    return true;
}

void Imx230Camera::stopStreamOnly() {
    if (mVideoFd >= 0) {
        if (mStreaming) {
            enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            xioctl(mVideoFd, VIDIOC_STREAMOFF, &type);
            mStreaming = false;
        }
        for (int i = 0; i < kNumBufs; i++) {
            if (mBufs[i].ptr) {
                munmap(mBufs[i].ptr, mBufs[i].len);
                mBufs[i].ptr = nullptr;
                mBufs[i].len = 0;
            }
        }
        close(mVideoFd);
        mVideoFd = -1;
    }
    for (int i = 0; i < kNumScratchDmabufs; i++) {
        if (mScratchPtrs[i]) {
            munmap(mScratchPtrs[i], mDmabufLen);
            mScratchPtrs[i] = nullptr;
        }
        if (mScratchFds[i] >= 0) {
            close(mScratchFds[i]);
            mScratchFds[i] = -1;
        }
    }
    mUseDmabuf = false;
    mDmabufQueued = 0;
    for (int i = 0; i < kMaxDmabufSlots; i++) {
        mSlotInVfe[i] = false;
        mSlotBufId[i] = -1;
        mSlotFd[i] = -1;
        mSlotLastUsed[i] = 0;
    }
}

bool Imx230Camera::queueScratchSlot(int slot) {
    if (mVideoFd < 0 || slot < 0 || slot >= kNumScratchDmabufs || mScratchFds[slot] < 0) {
        return false;
    }
    if (mSlotInVfe[slot]) return true;
    struct v4l2_buffer b {};
    struct v4l2_plane pl {};
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    b.memory = V4L2_MEMORY_DMABUF;
    b.index = static_cast<uint32_t>(slot);
    b.m.planes = &pl;
    b.length = 1;
    pl.m.fd = mScratchFds[slot];
    pl.length = static_cast<uint32_t>(mDmabufLen);
    if (xioctl(mVideoFd, VIDIOC_QBUF, &b) < 0) {
        PLOG(WARNING) << "VIDIOC_QBUF scratch DMABUF slot " << slot;
        return false;
    }
    mSlotInVfe[slot] = true;
    mDmabufQueued++;
    return true;
}

int Imx230Camera::queueDmabuf(int64_t bufferId, int dmabufFd) {
    if (!mStreaming || !mUseDmabuf || mVideoFd < 0 || dmabufFd < 0) return -1;

    int slot = -1;
    for (int i = kNumScratchDmabufs; i < kMaxDmabufSlots; i++) {
        if (!mSlotInVfe[i] && mSlotBufId[i] == bufferId && mSlotFd[i] == dmabufFd) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        uint64_t oldest = UINT64_MAX;
        for (int i = kNumScratchDmabufs; i < kMaxDmabufSlots; i++) {
            if (!mSlotInVfe[i] && mSlotLastUsed[i] < oldest) {
                oldest = mSlotLastUsed[i];
                slot = i;
            }
        }
    }
    if (slot < 0) return -1;

    struct v4l2_buffer b {};
    struct v4l2_plane pl {};
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    b.memory = V4L2_MEMORY_DMABUF;
    b.index = static_cast<uint32_t>(slot);
    b.m.planes = &pl;
    b.length = 1;
    pl.m.fd = dmabufFd;
    pl.length = static_cast<uint32_t>(mDmabufLen);
    if (xioctl(mVideoFd, VIDIOC_QBUF, &b) < 0) {
        PLOG(WARNING) << "VIDIOC_QBUF gralloc DMABUF slot " << slot << " fd=" << dmabufFd;
        return -1;
    }
    mSlotInVfe[slot] = true;
    mSlotBufId[slot] = bufferId;
    mSlotFd[slot] = dmabufFd;
    mSlotLastUsed[slot] = ++mSlotUseSeq;
    mDmabufQueued++;
    return slot;
}

void Imx230Camera::ensureMinDmabufQueued() {
    if (!mStreaming || !mUseDmabuf) return;
    for (int i = 0; i < kNumScratchDmabufs && mDmabufQueued < 2; i++) {
        if (!mSlotInVfe[i]) queueScratchSlot(i);
    }
}

int Imx230Camera::dequeueDmabuf(int64_t* outTimestampNs, int timeoutMs) {
    if (!mStreaming || !mUseDmabuf || mVideoFd < 0) return -1;
    struct pollfd pfd {};
    pfd.fd = mVideoFd;
    pfd.events = POLLIN;
    int pr = poll(&pfd, 1, timeoutMs);
    if (pr <= 0) return -1;

    struct v4l2_buffer b {};
    struct v4l2_plane pl {};
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    b.memory = V4L2_MEMORY_DMABUF;
    b.m.planes = &pl;
    b.length = 1;
    if (xioctl(mVideoFd, VIDIOC_DQBUF, &b) < 0) {
        return -1;
    }
    const int idx = static_cast<int>(b.index);
    if (idx >= 0 && idx < kMaxDmabufSlots) {
        mSlotInVfe[idx] = false;
    }
    if (mDmabufQueued > 0) mDmabufQueued--;

    const int64_t now = bootTimeNs();
    if (outTimestampNs) *outTimestampNs = now;

    if (idx >= kNumScratchDmabufs && ++mFpsWindowFrames >= 90) {
        double dt = static_cast<double>(now - mFpsWindowStartNs) * 1e-9;
        if (dt > 0.0) {
            LOG(INFO) << "IMX230 HW-PIX-DMABUF rate: " << (mFpsWindowFrames / dt)
                      << " fps, copy/isp=0.00 ms (exp=" << mExposure << "/" << mMaxExposure
                      << ", iso=" << iso() << ", cct=" << static_cast<int>(mCct)
                      << "K, wb=" << mRGain << "/" << mBGain << ", af=" << mFocusDac << ")";
        }
        mFpsWindowStartNs = now;
        mFpsWindowFrames = 0;
    } else if (idx < kNumScratchDmabufs && ++mFpsWindowFrames >= 90) {
        double dt = static_cast<double>(now - mFpsWindowStartNs) * 1e-9;
        if (dt > 0.0) {
            double ispMs = mIspSamples > 0 ? (static_cast<double>(mIspAccumNs) / mIspSamples) * 1e-6
                                           : 0.0;
            LOG(INFO) << "IMX230 HW-PIX-SCRATCH rate: " << (mFpsWindowFrames / dt)
                      << " fps, copy/isp=" << ispMs << " ms (exp=" << mExposure << "/"
                      << mMaxExposure << ", iso=" << iso() << ", cct=" << static_cast<int>(mCct)
                      << "K, wb=" << mRGain << "/" << mBGain << ", af=" << mFocusDac << ")";
        }
        mFpsWindowStartNs = now;
        mFpsWindowFrames = 0;
        mIspAccumNs = 0;
        mIspSamples = 0;
    }
    return idx;
}

const uint8_t* Imx230Camera::scratchDmabufPtr(int slot) const {
    if (slot < 0 || slot >= kNumScratchDmabufs) return nullptr;
    return static_cast<const uint8_t*>(mScratchPtrs[slot]);
}

void Imx230Camera::syncScratchDmabuf(int slot, bool start) const {
    if (slot < 0 || slot >= kNumScratchDmabufs || mScratchFds[slot] < 0) return;
    struct dma_buf_sync sync {};
    sync.flags = (start ? DMA_BUF_SYNC_START : DMA_BUF_SYNC_END) | DMA_BUF_SYNC_READ;
    xioctl(mScratchFds[slot], DMA_BUF_IOCTL_SYNC, &sync);
}

void Imx230Camera::invalidateDmabufId(int64_t bufferId) {
    for (int i = kNumScratchDmabufs; i < kMaxDmabufSlots; i++) {
        if (mSlotBufId[i] == bufferId) {
            mSlotBufId[i] = -1;
            mSlotFd[i] = -1;
        }
    }
}

bool Imx230Camera::switchDmabufToMmap() {
    if (!mUseDmabuf) return mStreaming;
    LOG(INFO) << "switching VFE 4.6 PIX from DMABUF to MMAP (zoom/resize fallback)";
    stopStreamOnly();
    return configureAndStartPixStream(kNumBufs, /*tryDmabuf=*/false);
}

bool Imx230Camera::need3AUpdate(uint8_t afTrigger) const {
    if (afTrigger != ANDROID_CONTROL_AF_TRIGGER_IDLE) return true;
    if (mAfPhase != AfPhase::Locked) return true;
    if (!mHasLockedGrid || mSceneChanged) return true;
    if (mAeState != ANDROID_CONTROL_AE_STATE_CONVERGED) return true;
    return ((mFrameCount + 1) & 3) == 0;
}

void Imx230Camera::noteSkipped3AFrame() {
    mFrameCount++;
    if (mCafCooldown > 0) mCafCooldown--;
    if (mAeSkipFrames > 0) mAeSkipFrames--;
}

void Imx230Camera::setPreferredPixSize(int w, int h, bool videoMode, bool highSpeed60) {
    mVideoOisMode = videoMode;
    mHighSpeed60 = highSpeed60;
    if (w >= 1920 && h >= 1080 && w * 9 == h * 16) {
        mSensorCrop16x9 = true;
        mPixComposeW = 1920;
        mPixComposeH = 1080;
        mPixW = 1920;
        mPixH = 1080;
        mPixCropTop = 0;
    } else if (w >= 1280 && h >= 720 && w * 9 == h * 16) {
        mSensorCrop16x9 = true;
        mPixComposeW = 1280;
        mPixComposeH = 720;
        mPixW = 1280;
        mPixH = 720;
        mPixCropTop = 0;
    } else {
        mSensorCrop16x9 = false;
        mHighSpeed60 = false;
        mPixComposeW = kPixW;
        mPixComposeH = kPixH;
        mPixW = kPixW;
        mPixH = kPixH;
        mPixCropTop = 0;
    }
    mPixYStride = mPixW;
    // Android Gralloc aligns NV12 Y slice height to 16 rows (e.g. 1920x1080 -> uvOff = 1920*1088).
    const size_t alignedH = static_cast<size_t>((mPixH + 15) & ~15);
    mPixUvOff = static_cast<size_t>(mPixYStride) * alignedH;
}

bool Imx230Camera::setHighSpeed60(bool enable) {
    if (!mSensorCrop16x9) return false;
    if (mHighSpeed60 == enable) return true;
    if (!mHwIspAvailable || !mUseHwIsp) {
        mHighSpeed60 = enable;
        return true;
    }
    LOG(INFO) << "dynamic 16:9 FPS switch: highSpeed60=" << (enable ? 1 : 0) << " (" << mPixW
              << "x" << mPixH << ")";
    const bool wasDmabuf = mUseDmabuf;
    stopStreamOnly();
    mHighSpeed60 = enable;
    return configureAndStartPixStream(kNumBufs, /*tryDmabuf=*/wasDmabuf);
}

bool Imx230Camera::reconfigurePixDmabufLayout(size_t yStride, size_t uvOff) {
    if (!mHwIspAvailable || !mUseHwIsp) return false;
    if (yStride < static_cast<size_t>(mPixW) || (yStride % 8) != 0 ||
        uvOff < yStride * static_cast<size_t>(mPixH)) {
        return false;
    }
    LOG(INFO) << "reconfiguring VFE 4.6 PIX DMABUF layout: stride=" << yStride
              << " uvOff=" << uvOff << " for " << mPixW << "x" << mPixH;
    stopStreamOnly();
    mPixYStride = static_cast<int>(yStride);
    mPixUvOff = uvOff;
    if (!configureAndStartPixStream(kNumBufs, /*tryDmabuf=*/true)) {
        return false;
    }
    return mUseDmabuf && static_cast<size_t>(mPixYStride) == yStride && mPixUvOff == uvOff;
}

bool Imx230Camera::start() {
    if (mStreaming) return true;
    stop();

    mExposure = 1100;
    mMaxExposure = 2074;
    mGain = 128;
    mDigitalGain = 256;
    mStillExposureNs = 0;
    mStillIso = 0;
    mRGain = 1.62f;
    mBGain = 1.72f;
    mCct = 4300.0f;
    updateCcmForCct();
    mLastHwWbR = -1;
    mLastHwWbB = -1;
    mLastHwLsc = -1;
    memset(mLastHwCcm, 0, sizeof(mLastHwCcm));
    mFrameCount = 0;
    mFpsWindowStartNs = bootTimeNs();
    mFpsWindowFrames = 0;
    mIspAccumNs = 0;
    mIspSamples = 0;
    mAfPhase = AfPhase::Idle;
    mAeState = ANDROID_CONTROL_AE_STATE_SEARCHING;
    mAfState = ANDROID_CONTROL_AF_STATE_INACTIVE;
    mLensMoving = false;
    mFocusDac = kFocusInf;
    mFineCenterDac = kFocusInf;
    mAfSettle = 0;
    mOisEnabled = false;
    mLockedSharpness = 0;
    mHasLockedGrid = false;
    mSceneChanged = false;
    mSceneStableFrames = 0;
    mCafCooldown = 0;
    mAeSkipFrames = 0;

    if (!discoverTopology()) {
        stop();
        return false;
    }

    if (!mDevLens.empty()) {
        mLensFd = open(mDevLens.c_str(), O_RDWR);
        if (mLensFd >= 0) {
            LOG(INFO) << "ROHM BU242xx OIS+AF actuator opened (" << mDevLens << ")";
            setLensFocus(kFocusInf);
            setLensOis(true);
        } else {
            PLOG(WARNING) << "open lens " << mDevLens << " (continuing fixed focus)";
        }
    }

    if (mHwIspAvailable && configureAndStartPixStream(kNumBufs)) {
        return true;
    }
    LOG(WARNING) << "falling back to CPU NEON ISP over RDI0";
    if (!configureAndStartRdiStream(kRawW, kRawH, kNumBufs)) {
        stop();
        return false;
    }
    return true;
}

void Imx230Camera::stop() {
    stopStreamOnly();
    setHardwarePdafEnabled(false);
    if (mPixelArrayFd >= 0) {
        close(mPixelArrayFd);
        mPixelArrayFd = -1;
    }
    if (mLensFd >= 0) {
        setLensOis(false);
        close(mLensFd);
        mLensFd = -1;
    }
    mUseHwIsp = false;
}

bool Imx230Camera::captureFullResFrame(std::vector<uint8_t>& outRaw, bool hdrMode) {
    if (!mStreaming) return false;
    const bool wasHwIsp = mUseHwIsp;
    const bool wasDmabuf = mUseDmabuf;
    const int64_t prevLineNs = mLineNs;
    const int64_t tStart = bootTimeNs();
    LOG(INFO) << "switching IMX230 to native 20 MP (" << kFullW << "x" << kFullH
              << (hdrMode ? ", HDR+" : "") << ") for still";
    stopStreamOnly();
    setHardwarePdafEnabled(false);
    const int64_t tStopped = bootTimeNs();
    LOG(INFO) << "20 MP switch: PIX stopped in " << ((tStopped - tStart) / 1000000LL) << " ms";

    const int savedExp = mExposure;
    const int savedGain = mGain;
    const int savedDg = mDigitalGain;
    const float curAg = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(savedGain));
    const float curDg = static_cast<float>(savedDg) / 256.0f;
    const float prevExpUs = static_cast<float>(savedExp) * (static_cast<float>(prevLineNs) * 1e-3f);
    const float totalEvUs = prevExpUs * curAg * curDg;

    float stillExpUs = prevExpUs;
    if (savedDg > 256 || savedGain > 220) {
        const float maxStillUs = mOisEnabled ? 65000.0f : 35000.0f;
        const float targetAgFloor = (savedGain > 360) ? 2.2f : 1.4f;
        stillExpUs = std::clamp(totalEvUs / targetAgFloor, prevExpUs,
                                std::max(prevExpUs, maxStillUs));
    }
    const float remGain = totalEvUs / std::max(60.0f, stillExpUs);
    const float stillAg = std::clamp(remGain, 1.0f, 8.0f);
    const float stillDg = std::clamp(remGain / stillAg, 1.0f, 2.5f);
    mExposure = std::clamp(static_cast<int>(stillExpUs / 30.603f + 0.5f), 4, 4082);
    mGain = std::clamp(static_cast<int>(512.0f - 512.0f / stillAg + 0.5f), 0, 448);
    mDigitalGain = std::clamp(static_cast<int>(stillDg * 256.0f + 0.5f), 256, 640);

    bool ok = false;
    const bool wantNightStack = (!hdrMode && stillAg * stillDg >= 7.5f);  // ISO >= ~750
    const int rdiBufs = (wantNightStack || hdrMode) ? 3 : 2;
    if (configureAndStartRdiStream(kFullW, kFullH, rdiBufs)) {
        // Re-compute exact exposure lines using the live queried 20 MP line time.
        const float fullLineUs = static_cast<float>(mLineNs) * 1e-3f;
        mExposure = std::clamp(static_cast<int>(stillExpUs / fullLineUs + 0.5f), 4, mMaxExposure);
        applyExposureAndGain();
        mStillExposureNs = exposureNs();
        mStillIso = iso();

        const uint8_t* raw = nullptr;
        size_t bytes = 0;
        int64_t ts = 0;
        const size_t expectedBytes = static_cast<size_t>((kFullW * 3) / 2) * kFullH;
        // Discard 2 settle frames so exposure & readout are 100% applied in 1x1 native mode.
        for (int skip = 0; skip < 2; skip++) {
            int skipIdx = acquireFrame(&raw, &bytes, &ts, 2000);
            if (skipIdx >= 0) releaseFrame(skipIdx);
        }

        if (hdrMode) {
            // 20 MP NEON 3-bracket HDR+ exposure fusion (-1.5 / 0 / +1.5 EV) in linear Bayer
            // space prior to 16-wide NEON Hamilton-Adams demosaic.
            constexpr int kPatchW = 256;
            constexpr int kPatchH = 192;
            constexpr int kMaxQShift = 8;
            const int bpl = (kFullW * 3) / 2;
            const int64_t tHdr0 = bootTimeNs();

            auto extractNormPatch = [&](const uint8_t* rawBuf, float scale, uint8_t* dstPatch) {
                const int cx = ((kFullW / 2) - kPatchW) & ~1;
                const int cy = ((kFullH / 2) - kPatchH) & ~1;
                for (int iy = 0; iy < kPatchH; iy++) {
                    const uint8_t* row = rawBuf + static_cast<size_t>(cy + iy * 2) * bpl;
                    uint8_t* out = dstPatch + static_cast<size_t>(iy) * kPatchW;
                    for (int ix = 0; ix < kPatchW; ix++) {
                        const int gx = cx + ix * 2;
                        float lin = std::max(0.0f, static_cast<float>(row[(gx >> 1) * 3 + 1]) - 16.0f);
                        int v = static_cast<int>(lin * scale + 16.5f);
                        out[ix] = static_cast<uint8_t>(std::clamp(v, 0, 255));
                    }
                }
            };
            auto hdrSad = [&](const uint8_t* a, const uint8_t* b, int qx, int qy) -> uint64_t {
                uint64_t sad = 0;
                constexpr int kWinW = kPatchW - 2 * kMaxQShift;
                constexpr int kWinH = kPatchH - 2 * kMaxQShift;
                for (int y = kMaxQShift; y < kMaxQShift + kWinH; y++) {
                    const uint8_t* ra = a + static_cast<size_t>(y) * kPatchW + kMaxQShift;
                    const uint8_t* rb =
                            b + static_cast<size_t>(y + qy) * kPatchW + (kMaxQShift + qx);
                    int x = 0;
#if defined(__aarch64__)
                    uint32x4_t vRow = vdupq_n_u32(0);
                    for (; x + 16 <= kWinW; x += 16) {
                        uint8x16_t d = vabdq_u8(vld1q_u8(ra + x), vld1q_u8(rb + x));
                        vRow = vpadalq_u16(vRow, vpaddlq_u8(d));
                    }
                    sad += vaddvq_u32(vRow);
#endif
                    for (; x < kWinW; x++) {
                        sad += static_cast<uint64_t>(std::abs(int(ra[x]) - int(rb[x])));
                    }
                }
                return sad;
            };
            auto alignPatch = [&](const uint8_t* refP, const uint8_t* curP, int& dx, int& dy) {
                uint64_t best = hdrSad(refP, curP, 0, 0);
                int bqx = 0, bqy = 0;
                for (int qy = -kMaxQShift; qy <= kMaxQShift; qy += 2) {
                    for (int qx = -kMaxQShift; qx <= kMaxQShift; qx += 2) {
                        if (qx == 0 && qy == 0) continue;
                        uint64_t s = hdrSad(refP, curP, qx, qy);
                        if (s < best) { best = s; bqx = qx; bqy = qy; }
                    }
                }
                for (int qy = std::max(-kMaxQShift, bqy - 1);
                     qy <= std::min(kMaxQShift, bqy + 1); qy++) {
                    for (int qx = std::max(-kMaxQShift, bqx - 1);
                         qx <= std::min(kMaxQShift, bqx + 1); qx++) {
                        uint64_t s = hdrSad(refP, curP, qx, qy);
                        if (s < best) { best = s; bqx = qx; bqy = qy; }
                    }
                }
                const uint64_t z = hdrSad(refP, curP, 0, 0);
                if (best * 100ULL >= z * 98ULL) { bqx = 0; bqy = 0; }
                dx = bqx * 2;
                dy = bqy * 2;
            };

            const int baseExp = mExposure;
            const int baseGain = mGain;
            const int baseDg = mDigitalGain;
            const float baseAg = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(baseGain));
            const float baseEv = static_cast<float>(baseExp) * baseAg * (baseDg / 256.0f);

            // Frame 0: EV 0 (reference)
            int idx0 = acquireFrame(&raw, &bytes, &ts, 3000);
            if (idx0 >= 0 && raw && bytes >= expectedBytes) {
                outRaw.assign(raw, raw + expectedBytes);
                releaseFrame(idx0);

                // Frame 1: EV -1.5 (highlight protection, ~0.35x exposure)
                float underEvTarget = std::max(4.0f, baseEv * 0.35f);
                mDigitalGain = 256;
                mGain = std::clamp(static_cast<int>(512.0f - 512.0f / std::clamp(baseAg * 0.5f, 1.0f, 8.0f) + 0.5f), 0, 448);
                float underAg = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(mGain));
                mExposure = std::clamp(static_cast<int>(underEvTarget / underAg + 0.5f), 4, mMaxExposure);
                const float ratioUnder = baseEv / std::max(1.0f, static_cast<float>(mExposure) * underAg);
                applyExposureAndGain();
                // Flush 3 frames (rdiBufs=3 + IMX230 2-frame exposure/gain pipeline latency) so
                // rawUnder actually reflects the new EV -1.5 exposure/gain.
                for (int s = 0; s < 3; s++) {
                    int si = acquireFrame(&raw, &bytes, &ts, 2000);
                    if (si >= 0) releaseFrame(si);
                }
                std::vector<uint8_t> rawUnder;
                int idxU = acquireFrame(&raw, &bytes, &ts, 3000);
                if (idxU >= 0 && raw && bytes >= expectedBytes) {
                    rawUnder.assign(raw, raw + expectedBytes);
                }
                if (idxU >= 0) releaseFrame(idxU);

                // Frame 2: EV +1.5 (shadow lift, ~2.5x exposure)
                float overEvTarget = baseEv * 2.5f;
                int overExp = std::clamp(static_cast<int>(static_cast<float>(baseExp) * 2.5f + 0.5f), 4, mMaxExposure);
                float remOverAg = overEvTarget / std::max(1.0f, static_cast<float>(overExp));
                float overAg = std::clamp(remOverAg, 1.0f, 8.0f);
                float overDg = std::clamp(remOverAg / overAg, 1.0f, 2.5f);
                mExposure = overExp;
                mGain = std::clamp(static_cast<int>(512.0f - 512.0f / overAg + 0.5f), 0, 448);
                mDigitalGain = std::clamp(static_cast<int>(overDg * 256.0f + 0.5f), 256, 640);
                const float actualOverAg = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(mGain));
                const float ratioOver = std::max(1.0f, (static_cast<float>(mExposure) * actualOverAg * (mDigitalGain / 256.0f)) / std::max(1.0f, baseEv));
                applyExposureAndGain();
                // Flush 3 frames so rawOver actually reflects the new EV +1.5 exposure/gain.
                for (int s = 0; s < 3; s++) {
                    int si = acquireFrame(&raw, &bytes, &ts, 2000);
                    if (si >= 0) releaseFrame(si);
                }
                std::vector<uint8_t> rawOver;
                int idxO = acquireFrame(&raw, &bytes, &ts, 3000);
                if (idxO >= 0 && raw && bytes >= expectedBytes) {
                    rawOver.assign(raw, raw + expectedBytes);
                }
                if (idxO >= 0) releaseFrame(idxO);

                if (!rawUnder.empty() && !rawOver.empty()) {
                    // Measure actual empirical brightness ratios on unsaturated midtone pixels
                    // so gain quantization or sensor latency can NEVER skew R/G/B channel balance.
                    auto measureRatio = [&](const uint8_t* refB, const uint8_t* othB,
                                            bool othIsDarker, float fallback) -> float {
                        double sumRef = 0.0, sumOth = 0.0;
                        int cnt = 0;
                        std::vector<uint16_t> rA(kFullW), rB(kFullW);
                        for (int y = kFullH / 6; y < (kFullH * 5) / 6; y += 32) {
                            unpackRaw12Row(refB + static_cast<size_t>(y) * bpl, kFullW, rA.data());
                            unpackRaw12Row(othB + static_cast<size_t>(y) * bpl, kFullW, rB.data());
                            for (int x = kFullW / 6; x < (kFullW * 5) / 6; x += 16) {
                                int a = static_cast<int>(rA[x]) - kBlackLevel;
                                int b = static_cast<int>(rB[x]) - kBlackLevel;
                                if (a >= 90 && a <= 650 && b >= 45 && b <= 650) {
                                    sumRef += a;
                                    sumOth += b;
                                    cnt++;
                                }
                            }
                        }
                        if (cnt < 64 || sumRef < 1.0 || sumOth < 1.0) return fallback;
                        return othIsDarker ? static_cast<float>(sumRef / sumOth)
                                           : static_cast<float>(sumOth / sumRef);
                    };

                    const float empUnder = measureRatio(outRaw.data(), rawUnder.data(), true, ratioUnder);
                    const float empOver = measureRatio(outRaw.data(), rawOver.data(), false, ratioOver);
                    const bool useUnder = (empUnder >= 1.25f && empUnder <= 6.5f);
                    const bool useOver = (empOver >= 1.25f && empOver <= 5.5f);

                    std::vector<uint8_t> refP(kPatchW * kPatchH), uP(kPatchW * kPatchH), oP(kPatchW * kPatchH);
                    extractNormPatch(outRaw.data(), 1.0f, refP.data());
                    int dxU = 0, dyU = 0, dxO = 0, dyO = 0;
                    if (useUnder) {
                        extractNormPatch(rawUnder.data(), empUnder, uP.data());
                        alignPatch(refP.data(), uP.data(), dxU, dyU);
                    }
                    if (useOver) {
                        extractNormPatch(rawOver.data(), 1.0f / empOver, oP.data());
                        alignPatch(refP.data(), oP.data(), dxO, dyO);
                    }

                    // Quad-coupled (2x2 Bayer cell) linear HDR fusion:
                    // All 4 channels (R, Gr, Gb, B) of every 2x2 Bayer cell share ONE blend weight
                    // and ONE motion-guard decision, with ZERO per-channel non-linear compression
                    // prior to WB/demosaic. This guarantees zero green shadow cast and zero magenta
                    // highlight fringes.
                    const float invEmpOver = useOver ? (1.0f / empOver) : 1.0f;
                    std::atomic<uint64_t> hlCount{0}, shCount{0};
                    parallelForRows(kFullH / 2, [&](int qy0, int qy1) {
                        std::vector<uint16_t> r0A(kFullW), r0B(kFullW);
                        std::vector<uint16_t> rUA(kFullW), rUB(kFullW);
                        std::vector<uint16_t> rOA(kFullW), rOB(kFullW);
                        std::vector<uint16_t> outA(kFullW), outB(kFullW);
                        uint64_t lHl = 0, lSh = 0;
                        for (int qy = qy0; qy < qy1; qy++) {
                            const int y = qy * 2;
                            unpackRaw12Row(outRaw.data() + static_cast<size_t>(y) * bpl, kFullW, r0A.data());
                            unpackRaw12Row(outRaw.data() + static_cast<size_t>(y + 1) * bpl, kFullW, r0B.data());
                            if (useUnder) {
                                const int syU = std::clamp(y + dyU, 0, kFullH - 2) & ~1;
                                unpackRaw12Row(rawUnder.data() + static_cast<size_t>(syU) * bpl, kFullW, rUA.data());
                                unpackRaw12Row(rawUnder.data() + static_cast<size_t>(syU + 1) * bpl, kFullW, rUB.data());
                            }
                            if (useOver) {
                                const int syO = std::clamp(y + dyO, 0, kFullH - 2) & ~1;
                                unpackRaw12Row(rawOver.data() + static_cast<size_t>(syO) * bpl, kFullW, rOA.data());
                                unpackRaw12Row(rawOver.data() + static_cast<size_t>(syO + 1) * bpl, kFullW, rOB.data());
                            }
                            for (int x = 0; x + 1 < kFullW; x += 2) {
                                const int p00 = r0A[x], p01 = r0A[x + 1];
                                const int p10 = r0B[x], p11 = r0B[x + 1];
                                const int qMax = std::max(std::max(p00, p01), std::max(p10, p11));
                                float f00 = std::max(0.0f, static_cast<float>(p00 - kBlackLevel));
                                float f01 = std::max(0.0f, static_cast<float>(p01 - kBlackLevel));
                                float f10 = std::max(0.0f, static_cast<float>(p10 - kBlackLevel));
                                float f11 = std::max(0.0f, static_cast<float>(p11 - kBlackLevel));

                                if (useUnder && qMax >= 840) {
                                    const int sxU = std::clamp(x + dxU, 0, kFullW - 2) & ~1;
                                    const float u00 = std::max(0.0f, static_cast<float>(rUA[sxU] - kBlackLevel)) * empUnder;
                                    const float u01 = std::max(0.0f, static_cast<float>(rUA[sxU + 1] - kBlackLevel)) * empUnder;
                                    const float u10 = std::max(0.0f, static_cast<float>(rUB[sxU] - kBlackLevel)) * empUnder;
                                    const float u11 = std::max(0.0f, static_cast<float>(rUB[sxU + 1] - kBlackLevel)) * empUnder;
                                    const float wU = std::clamp((static_cast<float>(qMax) - 840.0f) / 140.0f, 0.0f, 1.0f);
                                    f00 = f00 * (1.0f - wU) + u00 * wU;
                                    f01 = f01 * (1.0f - wU) + u01 * wU;
                                    f10 = f10 * (1.0f - wU) + u10 * wU;
                                    f11 = f11 * (1.0f - wU) + u11 * wU;
                                    // Uniform quad-level highlight shoulder into [760..959] so ALL 4
                                    // channels scale by the exact same ratio -> zero magenta shift.
                                    const float fMax = std::max(std::max(f00, f01), std::max(f10, f11));
                                    if (fMax > 760.0f) {
                                        const float over = fMax - 760.0f;
                                        const float target = 760.0f + (199.0f * over) / (over + 199.0f);
                                        const float sc = target / fMax;
                                        f00 *= sc; f01 *= sc; f10 *= sc; f11 *= sc;
                                    }
                                    lHl += 4;
                                } else if (useOver && qMax <= 260) {
                                    const int sxO = std::clamp(x + dxO, 0, kFullW - 2) & ~1;
                                    const int o00 = rOA[sxO], o01 = rOA[sxO + 1];
                                    const int o10 = rOB[sxO], o11 = rOB[sxO + 1];
                                    const int oMax = std::max(std::max(o00, o01), std::max(o10, o11));
                                    if (oMax < 920) {
                                        const float vo00 = std::max(0.0f, static_cast<float>(o00 - kBlackLevel)) * invEmpOver;
                                        const float vo01 = std::max(0.0f, static_cast<float>(o01 - kBlackLevel)) * invEmpOver;
                                        const float vo10 = std::max(0.0f, static_cast<float>(o10 - kBlackLevel)) * invEmpOver;
                                        const float vo11 = std::max(0.0f, static_cast<float>(o11 - kBlackLevel)) * invEmpOver;
                                        // Quad-coupled motion guard: all 4 channels pass or fail together!
                                        const float sum0 = f00 + f01 + f10 + f11;
                                        const float sumO = vo00 + vo01 + vo10 + vo11;
                                        const float thr = std::max(48.0f, sum0 * 0.25f);
                                        if (std::fabs(sumO - sum0) <= thr) {
                                            const float wO = std::clamp((260.0f - static_cast<float>(qMax)) / 140.0f, 0.0f, 0.65f);
                                            f00 = f00 * (1.0f - wO) + vo00 * wO;
                                            f01 = f01 * (1.0f - wO) + vo01 * wO;
                                            f10 = f10 * (1.0f - wO) + vo10 * wO;
                                            f11 = f11 * (1.0f - wO) + vo11 * wO;
                                            lSh += 4;
                                        }
                                    }
                                }
                                outA[x] = static_cast<uint16_t>(std::clamp(static_cast<int>(f00 + kBlackLevel + 0.5f), 0, 1023));
                                outA[x + 1] = static_cast<uint16_t>(std::clamp(static_cast<int>(f01 + kBlackLevel + 0.5f), 0, 1023));
                                outB[x] = static_cast<uint16_t>(std::clamp(static_cast<int>(f10 + kBlackLevel + 0.5f), 0, 1023));
                                outB[x + 1] = static_cast<uint16_t>(std::clamp(static_cast<int>(f11 + kBlackLevel + 0.5f), 0, 1023));
                            }
                            packRaw12Row(outA.data(), kFullW, outRaw.data() + static_cast<size_t>(y) * bpl);
                            packRaw12Row(outB.data(), kFullW, outRaw.data() + static_cast<size_t>(y + 1) * bpl);
                        }
                        hlCount.fetch_add(lHl, std::memory_order_relaxed);
                        shCount.fetch_add(lSh, std::memory_order_relaxed);
                    });
                    const int64_t hdrMs = (bootTimeNs() - tHdr0) / 1000000LL;
                    const double tot = static_cast<double>(kFullW) * kFullH;
                    LOG(INFO) << "captured native 20 MP RAW12P hdr3f (hdrMs=" << hdrMs
                              << ", ratios=" << ratioUnder << "/" << ratioOver
                              << ", emp=" << empUnder << "/" << empOver
                              << ", use=" << (useUnder ? 1 : 0) << "/" << (useOver ? 1 : 0)
                              << ", align=(" << dxU << "," << dyU << ")(" << dxO << "," << dyO
                              << "), hl=" << static_cast<int>(100.0 * hlCount / tot)
                              << "%, sh=" << static_cast<int>(100.0 * shCount / tot)
                              << "%, exp=" << baseExp << ", iso=" << mStillIso
                              << ", af=" << mFocusDac << ", cct=" << static_cast<int>(mCct) << "K)";
                } else {
                    LOG(WARNING) << "HDR+ bracket incomplete; returning base EV0 20 MP frame";
                }
                ok = true;
            } else if (idx0 >= 0) {
                releaseFrame(idx0);
            }
        } else if (mStillIso >= 800) {
            // Multi-frame NEON night stacking (4x 20 MP RAW12P frames with handheld Bayer-aligned
            // (dx, dy) registration in [-16, +16] px + per-pixel motion guard).
            constexpr int kNightFrames = 4;
            constexpr int kPatchW = 256;
            constexpr int kPatchH = 192;
            constexpr int kMaxQShift = 8;  // +/- 8 Bayer quads = +/- 16 full-res pixels
            const size_t totalPx = static_cast<size_t>(kFullW) * kFullH;
            const int bpl = (kFullW * 3) / 2;
            const int64_t tStack0 = bootTimeNs();
            int gotFrames = 0;
            float std1 = 0.0f;
            std::vector<uint16_t> accum;
            std::vector<uint8_t> counts;
            uint64_t acceptedTotal = 0;
            std::vector<uint8_t> refPatch(kPatchW * kPatchH);
            std::vector<uint8_t> curPatch(kPatchW * kPatchH);
            int shiftDx[kNightFrames] = {0};
            int shiftDy[kNightFrames] = {0};

            auto extractGreenPatch = [&](const uint8_t* rawBuf, uint8_t* dstPatch) {
                const int cx = ((kFullW / 2) - kPatchW) & ~1;
                const int cy = ((kFullH / 2) - kPatchH) & ~1;
                for (int iy = 0; iy < kPatchH; iy++) {
                    const uint8_t* row = rawBuf + static_cast<size_t>(cy + iy * 2) * bpl;
                    uint8_t* out = dstPatch + static_cast<size_t>(iy) * kPatchW;
                    for (int ix = 0; ix < kPatchW; ix++) {
                        // Odd x in even RGGB row is G1; in RAW12P (2 px per 3 bytes),
                        // pixel 2*k+1's top 8 MSBs sit at byte 3*k + 1.
                        const int gx = cx + ix * 2;
                        out[ix] = row[(gx >> 1) * 3 + 1];
                    }
                }
            };

            auto patchSad = [&](const uint8_t* a, const uint8_t* b, int qx, int qy) -> uint64_t {
                uint64_t sad = 0;
                constexpr int kWinW = kPatchW - 2 * kMaxQShift;  // 240 (multiple of 16)
                constexpr int kWinH = kPatchH - 2 * kMaxQShift;  // 176
                for (int y = kMaxQShift; y < kMaxQShift + kWinH; y++) {
                    const uint8_t* ra = a + static_cast<size_t>(y) * kPatchW + kMaxQShift;
                    const uint8_t* rb =
                            b + static_cast<size_t>(y + qy) * kPatchW + (kMaxQShift + qx);
                    int x = 0;
#if defined(__aarch64__)
                    uint32x4_t vRow = vdupq_n_u32(0);
                    for (; x + 16 <= kWinW; x += 16) {
                        uint8x16_t d = vabdq_u8(vld1q_u8(ra + x), vld1q_u8(rb + x));
                        vRow = vpadalq_u16(vRow, vpaddlq_u8(d));
                    }
                    sad += vaddvq_u32(vRow);
#endif
                    for (; x < kWinW; x++) {
                        sad += static_cast<uint64_t>(std::abs(int(ra[x]) - int(rb[x])));
                    }
                }
                return sad;
            };

            auto estimateShift = [&](const uint8_t* refP, const uint8_t* curP, int& outDx,
                                     int& outDy) {
                uint64_t bestSad = patchSad(refP, curP, 0, 0);
                int bestQx = 0, bestQy = 0;
                // Coarse search (step 2 quads = 4 px)
                for (int qy = -kMaxQShift; qy <= kMaxQShift; qy += 2) {
                    for (int qx = -kMaxQShift; qx <= kMaxQShift; qx += 2) {
                        if (qx == 0 && qy == 0) continue;
                        uint64_t s = patchSad(refP, curP, qx, qy);
                        if (s < bestSad) {
                            bestSad = s;
                            bestQx = qx;
                            bestQy = qy;
                        }
                    }
                }
                // Fine search (+/- 1 quad = +/- 2 px around coarse best)
                const int cx0 = std::max(-kMaxQShift, bestQx - 1);
                const int cx1 = std::min(kMaxQShift, bestQx + 1);
                const int cy0 = std::max(-kMaxQShift, bestQy - 1);
                const int cy1 = std::min(kMaxQShift, bestQy + 1);
                for (int qy = cy0; qy <= cy1; qy++) {
                    for (int qx = cx0; qx <= cx1; qx++) {
                        uint64_t s = patchSad(refP, curP, qx, qy);
                        if (s < bestSad) {
                            bestSad = s;
                            bestQx = qx;
                            bestQy = qy;
                        }
                    }
                }
                // Require at least 2% SAD improvement over (0,0) before applying a shift
                // so tripod/static shots stay strictly at (0,0) with zero false jitter.
                const uint64_t zeroSad = patchSad(refP, curP, 0, 0);
                if (bestSad * 100ULL >= zeroSad * 98ULL) {
                    bestQx = 0;
                    bestQy = 0;
                }
                outDx = bestQx * 2;
                outDy = bestQy * 2;
            };

            for (int f = 0; f < kNightFrames; f++) {
                int idx = acquireFrame(&raw, &bytes, &ts, 3000);
                if (idx < 0 || !raw || bytes < expectedBytes) {
                    if (idx >= 0) releaseFrame(idx);
                    break;
                }
                if (f == 0) {
                    outRaw.assign(raw, raw + expectedBytes);
                    extractGreenPatch(outRaw.data(), refPatch.data());
                    std1 = measureRaw12NoiseSigma(outRaw.data(), kFullW, kFullH);
                    accum.resize(totalPx);
                    counts.assign(totalPx, 1);
                    parallelForRows(kFullH, [&](int y0, int y1) {
                        for (int y = y0; y < y1; y++) {
                            unpackRaw12Row(outRaw.data() + static_cast<size_t>(y) * bpl, kFullW,
                                           accum.data() + static_cast<size_t>(y) * kFullW);
                        }
                    });
                    gotFrames = 1;
                } else {
                    extractGreenPatch(raw, curPatch.data());
                    int dx = 0, dy = 0;
                    estimateShift(refPatch.data(), curPatch.data(), dx, dy);
                    shiftDx[f] = dx;
                    shiftDy[f] = dy;

                    const int xStart = std::max(0, -dx);
                    const int xEnd = std::min(kFullW, kFullW - dx);
                    std::atomic<uint64_t> frameAccepted{0};
                    parallelForRows(kFullH, [&](int y0, int y1) {
                        std::vector<uint16_t> refRow(kFullW);
                        std::vector<uint16_t> curRow(kFullW);
                        uint64_t localAcc = 0;
                        for (int y = y0; y < y1; y++) {
                            const int sy = y + dy;
                            if (sy < 0 || sy >= kFullH) continue;
                            const size_t rowOff = static_cast<size_t>(y) * kFullW;
                            unpackRaw12Row(outRaw.data() + static_cast<size_t>(y) * bpl, kFullW,
                                           refRow.data());
                            unpackRaw12Row(raw + static_cast<size_t>(sy) * bpl, kFullW,
                                           curRow.data());
                            uint16_t* acc = accum.data() + rowOff;
                            uint8_t* cnt = counts.data() + rowOff;
                            int x = xStart;
#if defined(__aarch64__)
                            const uint16x8_t vBaseThr = vdupq_n_u16(96);
                            const uint16x8_t vZero16 = vdupq_n_u16(0);
                            const uint8x8_t vOne8 = vdup_n_u8(1);
                            const uint8x8_t vZero8 = vdup_n_u8(0);
                            for (; x + 8 <= xEnd; x += 8) {
                                uint16x8_t vRef = vld1q_u16(refRow.data() + x);
                                uint16x8_t vCur = vld1q_u16(curRow.data() + x + dx);
                                uint16x8_t vDiff = vabdq_u16(vCur, vRef);
                                uint16x8_t vThr = vaddq_u16(vBaseThr, vshrq_n_u16(vRef, 3));
                                uint16x8_t vMask16 = vcleq_u16(vDiff, vThr);
                                uint16x8_t vAdd = vbslq_u16(vMask16, vCur, vZero16);
                                vst1q_u16(acc + x, vaddq_u16(vld1q_u16(acc + x), vAdd));
                                uint8x8_t vMask8 = vmovn_u16(vMask16);
                                uint8x8_t vInc = vbsl_u8(vMask8, vOne8, vZero8);
                                vst1_u8(cnt + x, vadd_u8(vld1_u8(cnt + x), vInc));
                                localAcc += static_cast<uint64_t>(vaddlv_u8(vInc));
                            }
#endif
                            for (; x < xEnd; x++) {
                                const int r = refRow[x];
                                const int c = curRow[x + dx];
                                const int thr = 96 + (r >> 3);
                                if (std::abs(c - r) <= thr) {
                                    acc[x] = static_cast<uint16_t>(acc[x] + c);
                                    cnt[x]++;
                                    localAcc++;
                                }
                            }
                        }
                        frameAccepted.fetch_add(localAcc, std::memory_order_relaxed);
                    });
                    acceptedTotal += frameAccepted.load(std::memory_order_relaxed);
                    gotFrames++;
                }
                releaseFrame(idx);
            }

            if (gotFrames >= 2) {
                parallelForRows(kFullH, [&](int y0, int y1) {
                    std::vector<uint16_t> outRow(kFullW);
                    for (int y = y0; y < y1; y++) {
                        const size_t rowOff = static_cast<size_t>(y) * kFullW;
                        const uint16_t* acc = accum.data() + rowOff;
                        const uint8_t* cnt = counts.data() + rowOff;
                        for (int x = 0; x < kFullW; x++) {
                            const uint32_t s = acc[x];
                            const uint8_t c = cnt[x];
                            uint32_t v;
                            if (c == 4) v = (s + 2) >> 2;
                            else if (c == 3) v = (s * 21845U + 32768U) >> 16;
                            else if (c == 2) v = (s + 1) >> 1;
                            else v = s;
                            outRow[x] = static_cast<uint16_t>(std::min<uint32_t>(v, 4095U));
                        }
                        packRaw12Row(outRow.data(), kFullW,
                                     outRaw.data() + static_cast<size_t>(y) * bpl);
                    }
                });
                const float stdN = measureRaw12NoiseSigma(outRaw.data(), kFullW, kFullH);
                const int64_t stackMs = (bootTimeNs() - tStack0) / 1000000LL;
                const double accPct =
                        100.0 * static_cast<double>(acceptedTotal) /
                        std::max<double>(1.0, static_cast<double>(totalPx) * (gotFrames - 1));
                LOG(INFO) << "captured native 20 MP RAW12P nightStack=" << gotFrames
                          << "f (stackMs=" << stackMs << ", accepted=" << static_cast<int>(accPct)
                          << "%, align=(" << shiftDx[1] << "," << shiftDy[1] << ")("
                          << shiftDx[2] << "," << shiftDy[2] << ")(" << shiftDx[3] << ","
                          << shiftDy[3] << "), rawNoiseStd: 1f=" << std1 << " -> " << gotFrames
                          << "f=" << stdN << ", exp=" << mExposure << ", iso=" << mStillIso
                          << ", af=" << mFocusDac << ", cct=" << static_cast<int>(mCct) << "K)";
                ok = true;
            } else if (gotFrames == 1) {
                ok = true;
                LOG(INFO) << "captured native 20 MP RAW12P frame (1f night fallback, exp="
                          << mExposure << ", iso=" << mStillIso << ", af=" << mFocusDac
                          << ", cct=" << static_cast<int>(mCct) << "K)";
            }
        } else {
            int idx = acquireFrame(&raw, &bytes, &ts, 3000);
            if (idx >= 0 && raw && bytes >= expectedBytes) {
                outRaw.assign(raw, raw + expectedBytes);
                releaseFrame(idx);
                ok = true;
                LOG(INFO) << "captured native 20 MP RAW12P frame (" << bytes
                          << " B, exp=" << mExposure << ", iso=" << mStillIso << ", af=" << mFocusDac
                          << ", cct=" << static_cast<int>(mCct) << "K)";
            } else if (idx >= 0) {
                releaseFrame(idx);
            }
        }
        stopStreamOnly();
    }

    mExposure = savedExp;
    mGain = savedGain;
    mDigitalGain = savedDg;
    bool restored = false;
    if (wasHwIsp) {
        restored = configureAndStartPixStream(kNumBufs, wasDmabuf);
    }
    if (!restored) {
        restored = configureAndStartRdiStream(kRawW, kRawH, kNumBufs);
    }
    if (!restored) {
        LOG(ERROR) << "failed to restore preview stream after 20 MP capture";
    }
    return ok;
}

int Imx230Camera::acquireFrame(const uint8_t** outData, size_t* outBytes, int64_t* outTimestampNs,
                               int timeoutMs) {
    if (!mStreaming || mVideoFd < 0) return -1;

    struct pollfd pfd {};
    pfd.fd = mVideoFd;
    pfd.events = POLLIN;
    int pr = poll(&pfd, 1, timeoutMs);
    if (pr <= 0) return -1;

    int latestIdx = -1;
    size_t latestBytes = 0;
    for (;;) {
        struct v4l2_buffer b {};
        struct v4l2_plane pl {};
        b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        b.memory = V4L2_MEMORY_MMAP;
        b.index = 0;
        b.m.planes = &pl;
        b.length = 1;
        if (xioctl(mVideoFd, VIDIOC_DQBUF, &b) < 0) {
            if (errno == EAGAIN) break;
            if (latestIdx >= 0) break;
            return -1;
        }
        if (latestIdx >= 0) {
            releaseFrame(latestIdx);
        }
        latestIdx = static_cast<int>(b.index);
        latestBytes = pl.bytesused ? pl.bytesused : mBufs[latestIdx].len;
    }
    if (latestIdx < 0) return -1;

    const int64_t now = bootTimeNs();
    *outData = static_cast<const uint8_t*>(mBufs[latestIdx].ptr);
    *outBytes = latestBytes;
    *outTimestampNs = now;

    if (mStreamW == kRawW && ++mFpsWindowFrames >= 90) {
        double dt = static_cast<double>(now - mFpsWindowStartNs) * 1e-9;
        if (dt > 0.0) {
            double ispMs = mIspSamples > 0 ? (static_cast<double>(mIspAccumNs) / mIspSamples) * 1e-6
                                           : 0.0;
            LOG(INFO) << "IMX230 " << (mUseHwIsp ? "HW-PIX" : "CPU-RDI") << " rate: "
                      << (mFpsWindowFrames / dt) << " fps, copy/isp=" << ispMs
                      << " ms (exp=" << mExposure << "/" << mMaxExposure << ", iso=" << iso()
                      << ", cct=" << static_cast<int>(mCct) << "K, wb=" << mRGain << "/" << mBGain
                      << ", af=" << mFocusDac << ")";
        }
        mFpsWindowStartNs = now;
        mFpsWindowFrames = 0;
        mIspAccumNs = 0;
        mIspSamples = 0;
    }
    return latestIdx;
}

void Imx230Camera::releaseFrame(int bufIndex) {
    if (mVideoFd < 0 || bufIndex < 0 || bufIndex >= kNumBufs) return;
    struct v4l2_buffer b {};
    struct v4l2_plane pl {};
    b.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    b.memory = V4L2_MEMORY_MMAP;
    b.index = static_cast<uint32_t>(bufIndex);
    b.m.planes = &pl;
    b.length = 1;
    xioctl(mVideoFd, VIDIOC_QBUF, &b);
}

void Imx230Camera::applyExposureAndGain() {
    if (mPixelArrayFd < 0) return;
    setCtrlFd(mPixelArrayFd, kCtrlExposure, std::clamp(mExposure, 4, mMaxExposure));
    setCtrlFd(mPixelArrayFd, kCtrlAnalogueGain, mGain);
    setCtrlFd(mPixelArrayFd, kCtrlDigitalGain, mDigitalGain);
}

void Imx230Camera::setLensFocus(int dac) {
    if (mLensFd < 0) return;
    dac = std::clamp(dac, kFocusMin, kFocusMax);
    if (setCtrlFd(mLensFd, kCtrlFocusAbsolute, dac)) {
        mFocusDac = dac;
    }
}

void Imx230Camera::setLensOis(bool enable) {
    if (mLensFd < 0) return;
    if (enable) {
        // Select W10M BU242xx OIS mode: 2=video panning (0x0521=0x06), 1=still/VF (0x0521=0x02).
        const std::string oisPath = findBu242OisModePath();
        if (::android::base::WriteStringToFile(mVideoOisMode ? "2\n" : "1\n", oisPath)) {
            mOisEnabled = true;
            return;
        }
    }
    if (setCtrlFd(mLensFd, kCtrlImageStab, enable ? 1 : 0)) {
        mOisEnabled = enable;
    }
}

void Imx230Camera::setHardwarePdafEnabled(bool enable) {
    if (mPdafEnabled == enable) return;
    const char* v = enable ? "1\n" : "0\n";
    bool ok1 = ::android::base::WriteStringToFile(v, kImx230PdafPath);
    bool ok2 = ::android::base::WriteStringToFile(v, kVfe46PdafPath);
    if (ok1 && ok2) {
        mPdafEnabled = enable;
    } else if (!enable) {
        mPdafEnabled = false;
    }
}

bool Imx230Camera::readHardwarePdaf(const MeteringRegion& afRegion, int& outTargetDac,
                                    int& outBestConf, int& outPhaseQ2) const {
    if (!mPdafEnabled || !mUseHwIsp) return false;
    int fd = open(kVfe46PdafPath, O_RDONLY | O_CLOEXEC);
    if (fd < 0) return false;
    Vfe46PdafSnapshot snap {};
    ssize_t n = read(fd, &snap, sizeof(snap));
    close(fd);
    if (n < static_cast<ssize_t>(sizeof(snap)) || snap.magic != kVfe46PdafMagic || snap.seq == 0) {
        return false;
    }
    const int64_t nowNs = bootTimeNs();
    if (snap.ktimeNs == 0 || nowNs - static_cast<int64_t>(snap.ktimeNs) > 500000000LL) {
        return false;
    }

    // 8x6 full-frame grid packed into rows 0..5, cols 0..7 of the 16x12 RAW12 DT=0x36 buffer.
    int c0 = 2, c1 = 5, r0 = 2, r1 = 3;  // default center 4x2 zones
    if (afRegion.weight > 0 && afRegion.x1 > afRegion.x0 && afRegion.y1 > afRegion.y0) {
        const int cx = (afRegion.x0 + afRegion.x1) / 2;
        const int cy = (afRegion.y0 + afRegion.y1) / 2;
        const int cc = std::clamp((cx * 8) / kFullW, 0, 7);
        const int cr = std::clamp((cy * 6) / kFullH, 0, 5);
        c0 = std::max(0, cc - 1);
        c1 = std::min(7, cc + 1);
        r0 = std::max(0, cr - 1);
        r1 = std::min(5, cr + 1);
    }

    int bestConf = 0;
    double wSum = 0.0;
    double phSum = 0.0;
    for (int r = r0; r <= r1; r++) {
        for (int c = c0; c <= c1; c++) {
            const int idx = r * 16 + c;
            const uint8_t* p = snap.data + 6 + idx * 6;
            if (p[2] != 0x55 || p[4] != 0x55 || p[5] != 0x55) continue;
            const int conf = static_cast<int>(p[0]);
            const int phQ2 = (static_cast<int>(static_cast<int8_t>(p[1])) << 2) |
                             static_cast<int>(p[3] >> 6);
            if (phQ2 <= -510 || phQ2 >= 510) continue;
            if (conf > bestConf) bestConf = conf;
            if (conf >= 90) {
                // Favor high-confidence cells (W10M NIPS3A >= 230 tier) quadratically.
                const double w = static_cast<double>(conf) * static_cast<double>(conf);
                wSum += w;
                phSum += w * static_cast<double>(phQ2);
            }
        }
    }
    if (bestConf < 100 || wSum <= 0.0) return false;

    const int avgPhQ2 = static_cast<int>(std::lround(phSum / wSum));
    const int deltaDac = static_cast<int>(std::lround(static_cast<double>(avgPhQ2) * kPdafDacPerQ2));
    outTargetDac = std::clamp(mFocusDac - deltaDac, kFocusMin, kFocusMax);
    outBestConf = bestConf;
    outPhaseQ2 = avgPhQ2;
    return true;
}

void Imx230Camera::unpackRaw12ToRaw16(const uint8_t* raw, int width, int height, uint8_t* dst,
                                      uint32_t dstStrideBytes) const {
    const int srcBpl = (width * 3) / 2;
    const uint32_t rowStride =
            (dstStrideBytes >= static_cast<uint32_t>(width) * 2) ? dstStrideBytes
                                                                 : static_cast<uint32_t>(width) * 2;
    parallelForRows(height, [&](int yStart, int yEnd) {
        for (int y = yStart; y < yEnd; y++) {
            uint16_t* outRow = reinterpret_cast<uint16_t*>(dst + static_cast<size_t>(y) * rowStride);
            unpackRaw12Row(raw + static_cast<size_t>(y) * srcBpl, width, outRow);
        }
    });
}

int64_t Imx230Camera::exposureNs() const {
    return static_cast<int64_t>(mExposure) * mLineNs;
}

int32_t Imx230Camera::iso() const {
    float ag = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(mGain));
    float dg = static_cast<float>(mDigitalGain) / 256.0f;
    return static_cast<int32_t>(100.0f * ag * dg + 0.5f);
}

float Imx230Camera::focusDistanceDiopters() const {
    float t = static_cast<float>(mFocusDac - kFocusInf) /
              static_cast<float>(kFocusMax - kFocusInf);
    return std::clamp(t * 10.0f, 0.0f, 10.0f);
}

void Imx230Camera::computeLumaGridNv12(const uint8_t* nv12, float outGrid[48]) const {
    constexpr int kCols = 8, kRows = 6;
    const int cellW = mPixW / kCols;
    const int cellH = mPixH / kRows;
    for (int gy = 0; gy < kRows; gy++) {
        for (int gx = 0; gx < kCols; gx++) {
            uint32_t sum = 0;
            int cnt = 0;
            const int y0 = gy * cellH + 16;
            const int x0 = gx * cellW + 16;
            for (int y = y0; y < gy * cellH + cellH - 8; y += 32) {
                const uint8_t* row = nv12 + static_cast<size_t>(y) * mPixYStride;
                for (int x = x0; x < gx * cellW + cellW - 8; x += 32) {
                    sum += row[x];
                    cnt++;
                }
            }
            outGrid[gy * kCols + gx] = cnt > 0 ? static_cast<float>(sum) / cnt : 0.0f;
        }
    }
}

void Imx230Camera::computeLumaGridRaw(const uint8_t* raw, int bpl, float outGrid[48]) const {
    constexpr int kCols = 8, kRows = 6;
    const int cellW = kQuadW / kCols;
    const int cellH = kQuadH / kRows;
    for (int gy = 0; gy < kRows; gy++) {
        for (int gx = 0; gx < kCols; gx++) {
            uint32_t sum = 0;
            int cnt = 0;
            for (int qy = gy * cellH + 16; qy < (gy + 1) * cellH - 8; qy += 32) {
                for (int qx = gx * cellW + 16; qx < (gx + 1) * cellW - 8; qx += 32) {
                    int r, g, b;
                    readQuad(raw, bpl, qx, qy, r, g, b);
                    sum += static_cast<uint32_t>(std::max(0, g - kBlackLevel));
                    cnt++;
                }
            }
            // Scale linear 0..959 to ~0..255 sRGB-like magnitude so grid thresholds match NV12.
            float lin = cnt > 0 ? (static_cast<float>(sum) / cnt) / 959.0f : 0.0f;
            outGrid[gy * kCols + gx] = std::sqrt(std::clamp(lin, 0.0f, 1.0f)) * 255.0f;
        }
    }
}

uint64_t Imx230Camera::computeSharpnessNv12(const uint8_t* nv12,
                                            const MeteringRegion& afRegion) const {
    int x0 = (mPixW * 4) / 16, x1 = (mPixW * 12) / 16;
    int y0 = (mPixH * 4) / 16, y1 = (mPixH * 12) / 16;
    if (afRegion.weight > 0 && afRegion.x1 > afRegion.x0 && afRegion.y1 > afRegion.y0) {
        int rx0 = (afRegion.x0 * mPixW) / kFullW;
        int rx1 = (afRegion.x1 * mPixW) / kFullW;
        int ry0 = (afRegion.y0 * mPixH) / kFullH;
        int ry1 = (afRegion.y1 * mPixH) / kFullH;
        // Ensure a generous minimum ROI around the tapped point so close-up taps always have
        // enough edge samples without drifting off the selected subject.
        const int minW = std::max(120, mPixW / 8);
        const int minH = std::max(90, mPixH / 8);
        if (rx1 - rx0 < minW) {
            int cx = (rx0 + rx1) / 2;
            rx0 = cx - minW / 2;
            rx1 = cx + minW / 2;
        }
        if (ry1 - ry0 < minH) {
            int cy = (ry0 + ry1) / 2;
            ry0 = cy - minH / 2;
            ry1 = cy + minH / 2;
        }
        x0 = std::clamp(rx0, 4, mPixW - 12);
        x1 = std::clamp(rx1, x0 + 8, mPixW - 4);
        y0 = std::clamp(ry0, 4, mPixH - 12);
        y1 = std::clamp(ry1, y0 + 8, mPixH - 4);
    }

    // Noise-thresholded 2-pixel Brenner/Tenengrad gradient on hardware-demosaiced Y plane.
    // Stage each sampled row into L1 via memcpy so uncached DMABUF reads stay fast.
    // Note: IMX230 on-sensor DPC removes hot pixels, so do NOT clip high-contrast edges (dx>140)
    // which are the strongest focus cues on close-up text/objects.
    const int noiseFloor = 8 + (iso() / 64);
    uint64_t gradSum = 0;
    uint64_t lumaSum = 0;
    const int span = std::max(4, x1 - x0 + 2);
    std::vector<uint8_t> row0(span);
    std::vector<uint8_t> row2(span);
    for (int y = y0; y < y1 - 2; y += 2) {
        memcpy(row0.data(), nv12 + static_cast<size_t>(y) * mPixYStride + x0, span);
        memcpy(row2.data(), nv12 + static_cast<size_t>(y + 2) * mPixYStride + x0, span);
        const uint8_t* r0 = row0.data();
        const uint8_t* r2 = row2.data();
        for (int i = 0; i < (x1 - x0) - 2; i += 2) {
            const int c = r0[i];
            const int dx = std::abs(static_cast<int>(r0[i + 2]) - c);
            const int dy = std::abs(static_cast<int>(r2[i]) - c);
            const int mag2 = dx * dx + dy * dy;
            if (mag2 > noiseFloor) {
                gradSum += static_cast<uint64_t>(mag2 - noiseFloor);
            }
            lumaSum += static_cast<uint64_t>(c);
        }
    }
    return (gradSum << 12) / std::max<uint64_t>(lumaSum, 4096ULL);
}

uint64_t Imx230Camera::computeSharpnessRaw(const uint8_t* raw, int bpl,
                                           const MeteringRegion& afRegion) const {
    int qx0 = (kQuadW * 5) / 16, qx1 = (kQuadW * 11) / 16;
    int qy0 = (kQuadH * 5) / 16, qy1 = (kQuadH * 11) / 16;
    if (afRegion.weight > 0 && afRegion.x1 > afRegion.x0 && afRegion.y1 > afRegion.y0) {
        qx0 = std::clamp((afRegion.x0 * kQuadW) / kFullW, 2, kQuadW - 4);
        qx1 = std::clamp((afRegion.x1 * kQuadW) / kFullW, qx0 + 2, kQuadW - 2);
        qy0 = std::clamp((afRegion.y0 * kQuadH) / kFullH, 2, kQuadH - 4);
        qy1 = std::clamp((afRegion.y1 * kQuadH) / kFullH, qy0 + 2, kQuadH - 2);
    }

    const int noiseFloor = 72 + (iso() / 6);
    uint64_t gradSum = 0;
    uint64_t lumaSum = 0;
    for (int qy = qy0; qy < qy1 - 1; qy += 2) {
        const uint8_t* r0 = raw + (qy * 2) * bpl;
        const uint8_t* r1 = r0 + bpl;
        const uint8_t* rn0 = raw + ((qy + 1) * 2) * bpl;
        const uint8_t* rn1 = rn0 + bpl;
        for (int qx = qx0; qx < qx1 - 1; qx += 2) {
            const uint8_t* p0 = r0 + qx * 3;
            const uint8_t* p1 = r1 + qx * 3;
            const uint8_t* px0 = p0 + 3;
            const uint8_t* px1 = p1 + 3;
            const uint8_t* py0 = rn0 + qx * 3;
            const uint8_t* py1 = rn1 + qx * 3;
            int g0 = ((static_cast<int>(p0[1]) << 4) | (p0[2] >> 4)) +
                     ((static_cast<int>(p1[0]) << 4) | (p1[2] & 0x0F));
            int gx = ((static_cast<int>(px0[1]) << 4) | (px0[2] >> 4)) +
                     ((static_cast<int>(px1[0]) << 4) | (px1[2] & 0x0F));
            int gy = ((static_cast<int>(py0[1]) << 4) | (py0[2] >> 4)) +
                     ((static_cast<int>(py1[0]) << 4) | (py1[2] & 0x0F));
            int dx = std::abs(gx - g0);
            int dy = std::abs(gy - g0);
            if (dx <= 360 && dy <= 360) {
                int mag2 = dx * dx + dy * dy;
                if (mag2 > noiseFloor) {
                    gradSum += static_cast<uint64_t>(mag2 - noiseFloor);
                }
            }
            lumaSum += static_cast<uint64_t>(std::max(0, g0 - 2 * kBlackLevel));
        }
    }
    return (gradSum << 6) / std::max<uint64_t>(lumaSum, 4096ULL);
}

void Imx230Camera::update3A(const uint8_t* frame, size_t bytes, int32_t aeCompSteps, bool aeLock,
                            bool awbLock, uint8_t aePrecap, const MeteringRegion& aeRegion,
                            uint8_t afMode, uint8_t afTrigger, float focusDistanceDiopters,
                            const MeteringRegion& afRegion, bool oisOn, int32_t minFps,
                            uint8_t aeMode, int32_t manualIso, int64_t manualExpNs,
                            uint8_t awbMode) {
    const int bpl = (kRawW * 3) / 2;
    const size_t minBytes = mUseHwIsp ? (static_cast<size_t>(mPixW) * mPixH * 3 / 2)
                                      : (static_cast<size_t>(bpl) * kRawH);
    if (bytes < minBytes) return;

    mFrameCount++;

    if (mLensFd >= 0 && oisOn != mOisEnabled) {
        setLensOis(oisOn);
    }

    auto measureSharpness = [&]() -> uint64_t {
        const MeteringRegion& reg = (mUserAfTrigger && mSweepAfRegion.weight > 0) ? mSweepAfRegion
                                                                                  : afRegion;
        return mUseHwIsp ? computeSharpnessNv12(frame, reg)
                         : computeSharpnessRaw(frame, bpl, reg);
    };

    float curGrid[48];
    const bool needGrid = (mAfPhase == AfPhase::SettleLock) || !mHasLockedGrid || mSceneChanged ||
                          (mCafCooldown == 0 && (mFrameCount & 3) == 0);
    if (needGrid) {
        if (mUseHwIsp) {
            computeLumaGridNv12(frame, curGrid);
        } else {
            computeLumaGridRaw(frame, bpl, curGrid);
        }
    }

    // --- Zero-Wave Scene-Change-Gated CDAF on ROHM BU242xx ---
    if (mLensFd >= 0) {
        if (afMode == ANDROID_CONTROL_AF_MODE_OFF) {
            int targetDac = kFocusInf +
                            static_cast<int>(std::clamp(focusDistanceDiopters, 0.0f, 10.0f) *
                                                     (kFocusMax - kFocusInf) / 10.0f +
                                             0.5f);
            if (std::abs(targetDac - mFocusDac) >= 2) {
                setLensFocus(targetDac);
            }
            mAfPhase = AfPhase::Idle;
            mAfSettle = 0;
            mAfState = ANDROID_CONTROL_AF_STATE_INACTIVE;
            mLensMoving = false;
        } else {
            auto startAfSearch = [&](bool isUser, const MeteringRegion& region) {
                mUserAfTrigger = isUser;
                mUserAfLocked = false;
                mSweepAfRegion = isUser ? region : MeteringRegion{};
                mAfState = isUser ? ANDROID_CONTROL_AF_STATE_ACTIVE_SCAN
                                  : ANDROID_CONTROL_AF_STATE_PASSIVE_SCAN;
                mLensMoving = true;

                int pdafTarget = mFocusDac, pdafConf = 0, pdafPhQ2 = 0;
                if (readHardwarePdaf(mSweepAfRegion, pdafTarget, pdafConf, pdafPhQ2)) {
                    mPdafUsed = true;
                    LOG(INFO) << "BU242xx PDAF jump: cur=" << mFocusDac << " -> target="
                              << pdafTarget << " (phaseQ2=" << pdafPhQ2 << ", conf=" << pdafConf
                              << ", user=" << (isUser ? 1 : 0) << ")";
                    mBestDac = pdafTarget;
                    mFineCenterDac = pdafTarget;
                    mBestSharpness = 0;
                    mFineScores[0] = mFineScores[1] = mFineScores[2] = 0;
                    if (pdafConf >= 200 && std::abs(pdafTarget - mFocusDac) <= 12) {
                        setLensFocus(pdafTarget);
                        mAfPhase = AfPhase::SettleLock;
                        mAfSettle = kAfSettleFrames;
                    } else {
                        // 1-frame PDAF jump + 3-point +/-18 DAC micro-CDAF polish.
                        mAfPhase = AfPhase::FineSweep;
                        mSweepStep = 0;
                        setLensFocus(std::clamp(mFineCenterDac - kFineStepDac, kFocusMin,
                                                kFocusMax));
                        mAfSettle = kAfSettleFrames;
                    }
                    return;
                }

                mPdafUsed = false;
                mAfPhase = AfPhase::CoarseSweep;
                mSweepStep = 0;
                mBestSharpness = 0;
                mWorstSharpness = UINT64_MAX;
                mBestDac = isUser ? mFocusDac : kFocusInf;
                setLensFocus(kCoarseSweep[0]);
                mAfSettle = kAfSettleFrames;
            };

            if (afTrigger == ANDROID_CONTROL_AF_TRIGGER_CANCEL) {
                mAfPhase = AfPhase::Idle;
                mAfSettle = 0;
                mAfState = ANDROID_CONTROL_AF_STATE_INACTIVE;
                mLensMoving = false;
                mUserAfTrigger = false;
                mUserAfLocked = false;
                mSweepAfRegion = {};
            } else if (afTrigger == ANDROID_CONTROL_AF_TRIGGER_START) {
                startAfSearch(/*isUser=*/true, afRegion);
            } else if (mAfPhase == AfPhase::CoarseSweep) {
                if (mAfSettle > 0) {
                    mAfSettle--;
                } else {
                    uint64_t s = measureSharpness();
                    if (s < mWorstSharpness) mWorstSharpness = s;
                    if (mBestSharpness == 0 || s * 100 > mBestSharpness * 102) {
                        mBestSharpness = s;
                        mBestDac = mFocusDac;
                    }
                    mSweepStep++;
                    if (mSweepStep < kCoarseCount) {
                        setLensFocus(kCoarseSweep[mSweepStep]);
                        mAfSettle = kAfSettleFrames;
                    } else {
                        // On passive CAF, fall back to infinity on blank/flat scenes; on explicit
                        // user tap-to-focus, trust any genuine focus peak (>1.08x) so close-ups
                        // never get discarded back to infinity.
                        const uint64_t minSignal = mUserAfTrigger ? 40ULL : (mUseHwIsp ? 140ULL : 90ULL);
                        const uint64_t minRatioPct = mUserAfTrigger ? 108ULL : 125ULL;
                        if (mBestSharpness < minSignal ||
                            (mWorstSharpness < UINT64_MAX &&
                             mBestSharpness * 100 <
                                     std::max<uint64_t>(mWorstSharpness, 1ULL) * minRatioPct)) {
                            mBestDac = kFocusInf;
                        }
                        mFineCenterDac = mBestDac;
                        mAfPhase = AfPhase::FineSweep;
                        mSweepStep = 0;
                        mFineScores[0] = mFineScores[1] = mFineScores[2] = 0;
                        setLensFocus(std::clamp(mFineCenterDac - kFineStepDac, kFocusMin, kFocusMax));
                        mAfSettle = kAfSettleFrames;
                    }
                }
            } else if (mAfPhase == AfPhase::FineSweep) {
                if (mAfSettle > 0) {
                    mAfSettle--;
                } else {
                    uint64_t s = measureSharpness();
                    if (mSweepStep < 3) mFineScores[mSweepStep] = s;
                    if (s > mBestSharpness) {
                        mBestSharpness = s;
                        mBestDac = mFocusDac;
                    }
                    mSweepStep++;
                    if (mSweepStep < 3) {
                        int nextDac = mFineCenterDac - kFineStepDac + mSweepStep * kFineStepDac;
                        setLensFocus(std::clamp(nextDac, kFocusMin, kFocusMax));
                        mAfSettle = kAfSettleFrames;
                    } else {
                        double y0 = static_cast<double>(mFineScores[0]);
                        double y1 = static_cast<double>(mFineScores[1]);
                        double y2 = static_cast<double>(mFineScores[2]);
                        double denom = 2.0 * (y0 - 2.0 * y1 + y2);
                        int finalDac = mFineCenterDac;
                        if (y1 >= y0 && y1 >= y2 && denom < -1e-3) {
                            double delta = std::clamp((y0 - y2) / denom, -0.5, 0.5);
                            finalDac = std::clamp(
                                    static_cast<int>(mFineCenterDac + delta * kFineStepDac + 0.5),
                                    kFocusMin, kFocusMax);
                        } else if (y0 > y1 && y0 >= y2) {
                            finalDac = std::clamp(mFineCenterDac - kFineStepDac, kFocusMin, kFocusMax);
                        } else if (y2 > y1 && y2 > y0) {
                            finalDac = std::clamp(mFineCenterDac + kFineStepDac, kFocusMin, kFocusMax);
                        }
                        setLensFocus(finalDac);
                        mAfPhase = AfPhase::SettleLock;
                        mAfSettle = kAfSettleFrames;
                    }
                }
            } else if (mAfPhase == AfPhase::SettleLock) {
                if (mAfSettle > 0) {
                    mAfSettle--;
                } else {
                    // Latch TRUE settled sharpness & 8x6 scene-luma grid at finalDac so passive CAF
                    // never suffers self-induced re-triggering ("focus breathing wave").
                    mLockedSharpness = std::max<uint64_t>(measureSharpness(), 1ULL);
                    memcpy(mLockedLumaGrid, curGrid, sizeof(mLockedLumaGrid));
                    memcpy(mPrevLumaGrid, curGrid, sizeof(mPrevLumaGrid));
                    mHasLockedGrid = true;
                    mSceneChanged = false;
                    mSceneStableFrames = 0;
                    mAfPhase = AfPhase::Locked;
                    mLensMoving = false;
                    mCafCooldown = mUserAfTrigger ? 90 : 60;
                    const bool isUserLock =
                            mUserAfTrigger || (afMode == ANDROID_CONTROL_AF_MODE_AUTO);
                    mUserAfLocked = mUserAfTrigger;
                    mUserAfTrigger = false;
                    mAfState = isUserLock ? ANDROID_CONTROL_AF_STATE_FOCUSED_LOCKED
                                          : ANDROID_CONTROL_AF_STATE_PASSIVE_FOCUSED;
                    LOG(INFO) << "BU242xx " << (mPdafUsed ? "PDAF+CDAF" : "CDAF")
                              << " locked: dac=" << mFocusDac
                              << " (user=" << (isUserLock ? 1 : 0)
                              << ", center=" << mFineCenterDac << ", scores=" << mFineScores[0]
                              << "/" << mFineScores[1] << "/" << mFineScores[2]
                              << ", settled=" << mLockedSharpness << ")";
                }
            } else if (afMode == ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE ||
                       afMode == ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO) {
                if (mCafCooldown > 0) {
                    mCafCooldown--;
                } else {
                    const bool aeReady =
                            (mAeState == ANDROID_CONTROL_AE_STATE_CONVERGED || mFrameCount >= 18);
                    if (aeReady) {
                        if (!mHasLockedGrid) {
                            // One initial autofocus sweep once AE settles after camera open.
                            startAfSearch(/*isUser=*/false, MeteringRegion{});
                        } else if (needGrid) {
                            // Compare exposure-normalized 8x6 grids so AE brightness adjustments
                            // never falsely trigger CDAF focus-hunting waves.
                            float curMean = 0.0f, lockMean = 0.0f, prevMean = 0.0f;
                            for (int i = 0; i < 48; i++) {
                                curMean += curGrid[i];
                                lockMean += mLockedLumaGrid[i];
                                prevMean += mPrevLumaGrid[i];
                            }
                            const float curScale = 128.0f / std::max(12.0f, curMean / 48.0f);
                            const float lockScale = 128.0f / std::max(12.0f, lockMean / 48.0f);
                            const float prevScale = 128.0f / std::max(12.0f, prevMean / 48.0f);
                            float lockDiff = 0.0f;
                            float frameDiff = 0.0f;
                            for (int i = 0; i < 48; i++) {
                                const float c = curGrid[i] * curScale;
                                lockDiff += std::abs(c - mLockedLumaGrid[i] * lockScale);
                                frameDiff += std::abs(c - mPrevLumaGrid[i] * prevScale);
                            }
                            lockDiff /= 48.0f;
                            frameDiff /= 48.0f;

                            // Trigger scene-change flag only on a real scene pan/subject change
                            // (matching W10M iRgbsGridSceneStableRatioStillPml=850 -> ~15% delta).
                            if (!mSceneChanged) {
                                if (lockDiff >= 14.0f) {
                                    mSceneChanged = true;
                                    mSceneStableFrames = 0;
                                } else if (lockDiff >= 7.0f && (mFrameCount % 15) == 0) {
                                    uint64_t s = measureSharpness();
                                    if (mLockedSharpness > 200 && s * 100 < mLockedSharpness * 45) {
                                        mSceneChanged = true;
                                        mSceneStableFrames = 0;
                                    }
                                }
                            } else {
                                // Wait until the phone stops panning (4 consecutive stable frames).
                                if (frameDiff < 4.5f) {
                                    mSceneStableFrames++;
                                } else {
                                    mSceneStableFrames = 0;
                                }
                                if (mSceneStableFrames >= 4) {
                                    mSceneChanged = false;
                                    mSceneStableFrames = 0;
                                    startAfSearch(/*isUser=*/false, MeteringRegion{});
                                }
                            }
                        }
                    }
                }
            }
        }
    } else {
        mAfState = (afMode == ANDROID_CONTROL_AF_MODE_OFF)
                           ? ANDROID_CONTROL_AF_STATE_INACTIVE
                           : ANDROID_CONTROL_AF_STATE_FOCUSED_LOCKED;
        mLensMoving = false;
    }
    if (needGrid) {
        memcpy(mPrevLumaGrid, curGrid, sizeof(mPrevLumaGrid));
    }

    // Hold AE/AWB briefly only while actively sweeping focus (never during SettleLock/Locked).
    if (mAfPhase == AfPhase::CoarseSweep || mAfPhase == AfPhase::FineSweep) return;

    // Manual White Balance presets (Lumia Pro dial: WB 2800K..7500K)
    bool manualWbApplied = false;
    if (awbMode != ANDROID_CONTROL_AWB_MODE_AUTO) {
        float targetR = mRGain, targetB = mBGain, targetCct = mCct;
        switch (awbMode) {
            case ANDROID_CONTROL_AWB_MODE_INCANDESCENT:     targetCct = 2850.0f; targetR = 1.24f; targetB = 2.15f; break;
            case ANDROID_CONTROL_AWB_MODE_FLUORESCENT:      targetCct = 4000.0f; targetR = 1.56f; targetB = 1.66f; break;
            case ANDROID_CONTROL_AWB_MODE_DAYLIGHT:         targetCct = 5500.0f; targetR = 1.88f; targetB = 1.38f; break;
            case ANDROID_CONTROL_AWB_MODE_CLOUDY_DAYLIGHT:  targetCct = 6500.0f; targetR = 2.02f; targetB = 1.28f; break;
            case ANDROID_CONTROL_AWB_MODE_SHADE:            targetCct = 7500.0f; targetR = 2.14f; targetB = 1.20f; break;
            default: break;
        }
        if (std::abs(mCct - targetCct) > 20.0f || std::abs(mRGain - targetR) > 0.02f) {
            mCct = targetCct;
            mRGain = targetR;
            mBGain = targetB;
            updateCcmForCct();
            applyHwIspParams(/*force=*/false);
        }
        manualWbApplied = true;
    }

    // Manual ISO + Shutter (Lumia Pro dial: CONTROL_AE_MODE_OFF)
    if (aeMode == ANDROID_CONTROL_AE_MODE_OFF && (manualIso > 0 || manualExpNs > 0)) {
        if (manualExpNs > 0 && mLineNs > 0) {
            int lines = static_cast<int>(manualExpNs / mLineNs);
            mExposure = std::clamp(lines, 4, mMaxExposure);
        }
        if (manualIso > 0) {
            float totalGain = std::clamp(static_cast<float>(manualIso) / 100.0f, 1.0f, 32.0f);
            float ag = std::min(totalGain, 8.0f);
            float dg = std::clamp(totalGain / ag, 1.0f, 4.0f);
            mGain = std::clamp(static_cast<int>(512.0f - 512.0f / ag + 0.5f), 0, 448);
            mDigitalGain = std::clamp(static_cast<int>(dg * 256.0f + 0.5f), 256, 1024);
        }
        applyExposureAndGain();
        mAeState = ANDROID_CONTROL_AE_STATE_INACTIVE;
        if (manualWbApplied || awbLock) return;
        aeLock = true;
    }

    if (mAeState == ANDROID_CONTROL_AE_STATE_CONVERGED && (mFrameCount & 3) != 0) return;
    if (aeLock) {
        mAeState = ANDROID_CONTROL_AE_STATE_LOCKED;
    }
    if (aeLock && (awbLock || manualWbApplied)) return;

    (void)minFps;

    if (mUseHwIsp) {
        // --- Fast Closed-Loop AE & 0AEACA05.dcc Planckian AWB directly on VFE 4.6 HW NV12 ---
        const uint8_t* yPlane = frame;
        const uint8_t* uvPlane = frame + mPixUvOff;

        double yWeighted = 0.0, yWeightSum = 0.0;
        int totalSamples = 0, hiSamples = 0, clipSamples = 0;
        double cbBiasSum = 0.0, crBiasSum = 0.0, awbYSum = 0.0;
        int awbCount = 0;

        for (int y = mPixH / 12; y < (mPixH * 11) / 12; y += 16) {
            const uint8_t* yRow = yPlane + static_cast<size_t>(y) * mPixYStride;
            const uint8_t* uvRow = uvPlane + static_cast<size_t>(y >> 1) * mPixYStride;
            const bool midY = (y >= mPixH / 4 && y <= (mPixH * 3) / 4);
            for (int x = mPixW / 12; x < (mPixW * 11) / 12; x += 16) {
                const int Y = yRow[x];
                const double w = (midY && x >= mPixW / 4 && x <= (mPixW * 3) / 4) ? 3.0 : 1.0;
                yWeighted += Y * w;
                yWeightSum += w;
                totalSamples++;
                if (Y >= 230) hiSamples++;
                if (Y >= 246) clipSamples++;

                if (Y >= 40 && Y <= 228) {
                    const int cx = x & ~1;
                    const int dCb = static_cast<int>(uvRow[cx]) - 128;
                    const int dCr = static_cast<int>(uvRow[cx + 1]) - 128;
                    // Select near-neutral pixels (walls, paper, floors, skin) for rock-solid AWB.
                    if (std::abs(dCb) <= 38 && std::abs(dCr) <= 38) {
                        cbBiasSum += dCb;
                        crBiasSum += dCr;
                        awbYSum += Y;
                        awbCount++;
                    }
                }
            }
        }
        if (yWeightSum <= 0.0) return;

        if (!awbLock && !manualWbApplied && awbCount >= 24) {
            const float meanCb = static_cast<float>(cbBiasSum / awbCount);
            const float meanCr = static_cast<float>(crBiasSum / awbCount);
            const float meanAwbY = std::max(40.0f, static_cast<float>(awbYSum / awbCount));
            if (std::abs(meanCr) > 2.0f || std::abs(meanCb) > 2.0f) {
                // Closed-loop proportional step in gamma-2.2 NV12 space:
                // dCr ≈ +0.5*(R - G), dCb ≈ +0.5*(B - G); negative feedback drives (dCb, dCr) -> 0.
                const float errR = std::clamp(-meanCr / (0.5f * meanAwbY), -0.35f, 0.35f);
                const float errB = std::clamp(-meanCb / (0.5f * meanAwbY), -0.35f, 0.35f);
                float candR = mRGain * (1.0f + 0.22f * errR);
                float candB = mBGain * (1.0f + 0.22f * errB);
                float matchedCct = mCct;
                projectToPlanckLocus(candR, candB, matchedCct);
                mRGain = mRGain * 0.70f + candR * 0.30f;
                mBGain = mBGain * 0.70f + candB * 0.30f;
                mCct = mCct * 0.80f + matchedCct * 0.20f;
                updateCcmForCct();
                applyHwIspParams(/*force=*/false);
            }
        }

        if (aeLock) return;
        if (mAeSkipFrames > 0) {
            mAeSkipFrames--;
            return;
        }

        float aeY = static_cast<float>(yWeighted / yWeightSum);
        if (aeRegion.weight > 0 && aeRegion.x1 > aeRegion.x0 && aeRegion.y1 > aeRegion.y0) {
            int rx0 = std::clamp((aeRegion.x0 * mPixW) / kFullW, 0, mPixW - 4);
            int rx1 = std::clamp((aeRegion.x1 * mPixW) / kFullW, rx0 + 2, mPixW);
            int ry0 = std::clamp((aeRegion.y0 * mPixH) / kFullH, 0, mPixH - 4);
            int ry1 = std::clamp((aeRegion.y1 * mPixH) / kFullH, ry0 + 2, mPixH);
            int stepX = std::max(2, (rx1 - rx0) / 24);
            int stepY = std::max(2, (ry1 - ry0) / 24);
            uint64_t regY = 0;
            int regCnt = 0;
            for (int y = ry0; y < ry1; y += stepY) {
                const uint8_t* yRow = yPlane + y * mPixW;
                for (int x = rx0; x < rx1; x += stepX) {
                    regY += yRow[x];
                    regCnt++;
                }
            }
            if (regCnt > 0) {
                aeY = 0.75f * (static_cast<float>(regY) / regCnt) + 0.25f * aeY;
            }
        }

        // Natural PureView indoor sRGB metering (~102/255) with active highlight protection so
        // dark objects (monitors/chairs) never drag bright white surfaces +2 EV into clipping.
        const int32_t clampedEv = std::clamp(aeCompSteps, -6, 6);
        const float evScale = std::pow(2.0f, static_cast<float>(clampedEv) / 3.0f);
        const float targetY = std::clamp(102.0f * std::pow(evScale, 1.0f / 2.2f), 38.0f, 195.0f);

        const int hiPct = (totalSamples > 0) ? ((hiSamples * 100) / totalSamples) : 0;
        const int clipPct = (totalSamples > 0) ? ((clipSamples * 100) / totalSamples) : 0;

        float ratio = std::pow(targetY / std::max(aeY, 5.0f), 2.2f);
        // Active highlight pullback: if >= 4% of frame is blowing out (Y >= 246), pull exposure
        // down even if dark areas make average luma look normal; stop boosting if >= 8% is bright.
        if (clampedEv <= 0) {
            if (clipPct >= 10) {
                ratio = std::min(ratio, 0.68f);
            } else if (clipPct >= 4) {
                ratio = std::min(ratio, 0.82f);
            } else if (hiPct >= 8 && ratio > 1.0f) {
                ratio = 1.0f;
            }
        }

        if (ratio >= 0.92f && ratio <= 1.09f) {
            mAeState = ANDROID_CONTROL_AE_STATE_CONVERGED;
            return;
        }

        mAeState = (aePrecap == ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_START)
                           ? ANDROID_CONTROL_AE_STATE_PRECAPTURE
                           : ANDROID_CONTROL_AE_STATE_SEARCHING;

        float step = std::clamp(1.0f + (ratio - 1.0f) * 0.48f, 0.42f, 2.0f);
        float curAg = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(mGain));
        float curDg = static_cast<float>(mDigitalGain) / 256.0f;
        float totalExp = static_cast<float>(mExposure) * curAg * curDg * step;

        const float maxPrevExp = static_cast<float>(mMaxExposure);
        const float stage1Exp = std::min(1990.0f, maxPrevExp);

        float newExp = std::clamp(totalExp, 8.0f, stage1Exp);
        float rem = totalExp / newExp;
        float newAg = 1.0f;
        float newDg = 1.0f;
        if (rem > 1.0f) {
            newAg = std::clamp(rem, 1.0f, 4.0f);
            rem = totalExp / (newExp * newAg);
        }
        if (rem > 1.0f && maxPrevExp > stage1Exp) {
            newExp = std::clamp(newExp * rem, stage1Exp, maxPrevExp);
            rem = totalExp / (newExp * newAg);
        }
        if (rem > 1.0f) {
            newAg = std::clamp(newAg * rem, 4.0f, 8.0f);
            rem = totalExp / (newExp * newAg);
        }
        if (rem > 1.0f) {
            newDg = std::clamp(rem, 1.0f, 2.5f);
        }

        mExposure = static_cast<int>(newExp + 0.5f);
        mGain = std::clamp(static_cast<int>(512.0f - 512.0f / newAg + 0.5f), 0, 448);
        mDigitalGain = std::clamp(static_cast<int>(newDg * 256.0f + 0.5f), 256, 640);
        applyExposureAndGain();
        mAeSkipFrames = 2;
        return;
    }

    // --- Fallback RAW12P 3A (used only if VFE 4.6 PIX is unavailable) ---
    uint64_t awbR = 0, awbG = 0, awbB = 0;
    uint64_t awbWeightSum = 0;
    uint64_t aeWeightedG = 0;
    uint64_t aeWeightSum = 0;
    for (int qy = kQuadH / 12; qy < (kQuadH * 11) / 12; qy += 16) {
        const bool midY = (qy >= kQuadH / 4 && qy <= (kQuadH * 3) / 4);
        for (int qx = kQuadW / 12; qx < (kQuadW * 11) / 12; qx += 16) {
            int r, g, b;
            readQuad(frame, bpl, qx, qy, r, g, b);
            int rl = std::max(0, r - kBlackLevel);
            int gl = std::max(0, g - kBlackLevel);
            int bl = std::max(0, b - kBlackLevel);
            const uint64_t w = (midY && qx >= kQuadW / 4 && qx <= (kQuadW * 3) / 4) ? 3ULL : 1ULL;
            aeWeightedG += static_cast<uint64_t>(gl) * w;
            aeWeightSum += w;
            if (gl > 32 && rl > 16 && bl > 16 && r < 890 && g < 890 && b < 890) {
                const bool nearPlanck = (rl * 100 >= gl * 38 && rl * 100 <= gl * 105 &&
                                         bl * 100 >= gl * 35 && bl * 100 <= gl * 115);
                const uint64_t aw = nearPlanck ? 4ULL : 1ULL;
                awbR += static_cast<uint64_t>(rl) * aw;
                awbG += static_cast<uint64_t>(gl) * aw;
                awbB += static_cast<uint64_t>(bl) * aw;
                awbWeightSum += aw;
            }
        }
    }
    if (aeWeightSum == 0) return;

    const float meanG = static_cast<float>(aeWeightedG) / static_cast<float>(aeWeightSum);

    if (!awbLock && awbWeightSum >= 24) {
        const float meanR = static_cast<float>(awbR) / static_cast<float>(awbWeightSum);
        const float meanAG = static_cast<float>(awbG) / static_cast<float>(awbWeightSum);
        const float meanB = static_cast<float>(awbB) / static_cast<float>(awbWeightSum);
        if (meanAG > 16.0f && meanR > 6.0f && meanB > 6.0f) {
            float candR = std::clamp(meanAG / meanR, 1.05f, 2.45f);
            float candB = std::clamp(meanAG / meanB, 0.95f, 2.85f);
            float matchedCct = mCct;
            projectToPlanckLocus(candR, candB, matchedCct);
            mRGain = mRGain * 0.72f + candR * 0.28f;
            mBGain = mBGain * 0.72f + candB * 0.28f;
            mCct = mCct * 0.80f + matchedCct * 0.20f;
            updateCcmForCct();
        }
    }

    if (aeLock) return;

    float aeG = meanG;
    if (aeRegion.weight > 0 && aeRegion.x1 > aeRegion.x0 && aeRegion.y1 > aeRegion.y0) {
        int qx0 = std::clamp((aeRegion.x0 * kQuadW) / kFullW, 0, kQuadW - 2);
        int qx1 = std::clamp((aeRegion.x1 * kQuadW) / kFullW, qx0 + 1, kQuadW);
        int qy0 = std::clamp((aeRegion.y0 * kQuadH) / kFullH, 0, kQuadH - 2);
        int qy1 = std::clamp((aeRegion.y1 * kQuadH) / kFullH, qy0 + 1, kQuadH);
        int stepX = std::max(1, (qx1 - qx0) / 24);
        int stepY = std::max(1, (qy1 - qy0) / 24);
        uint64_t regG = 0;
        int regCnt = 0;
        for (int qy = qy0; qy < qy1; qy += stepY) {
            for (int qx = qx0; qx < qx1; qx += stepX) {
                int r, g, b;
                readQuad(frame, bpl, qx, qy, r, g, b);
                regG += std::max(0, g - kBlackLevel);
                regCnt++;
            }
        }
        if (regCnt > 0) {
            aeG = 0.75f * (static_cast<float>(regG) / regCnt) + 0.25f * meanG;
        }
    }

    const int32_t clampedEv = std::clamp(aeCompSteps, -6, 6);
    const float targetG = std::clamp(225.0f * std::pow(2.0f, static_cast<float>(clampedEv) / 3.0f),
                                     45.0f, 580.0f);
    float curG = std::max(aeG, 1.0f);
    float ratio = targetG / curG;
    if (ratio > 0.89f && ratio < 1.13f) {
        mAeState = ANDROID_CONTROL_AE_STATE_CONVERGED;
        return;
    }

    mAeState = (aePrecap == ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_START)
                       ? ANDROID_CONTROL_AE_STATE_PRECAPTURE
                       : ANDROID_CONTROL_AE_STATE_SEARCHING;

    float step = std::clamp(1.0f + (ratio - 1.0f) * 0.65f, 0.35f, 2.4f);
    float curAg = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(mGain));
    float curDg = static_cast<float>(mDigitalGain) / 256.0f;
    float totalExp = static_cast<float>(mExposure) * curAg * curDg * step;

    const float maxPrevExp = static_cast<float>(mMaxExposure);
    const float stage1Exp = std::min(1990.0f, maxPrevExp);

    float newExp = std::clamp(totalExp, 8.0f, stage1Exp);
    float rem = totalExp / newExp;
    float newAg = 1.0f;
    float newDg = 1.0f;
    if (rem > 1.0f) {
        newAg = std::clamp(rem, 1.0f, 4.0f);
        rem = totalExp / (newExp * newAg);
    }
    if (rem > 1.0f && maxPrevExp > stage1Exp) {
        newExp = std::clamp(newExp * rem, stage1Exp, maxPrevExp);
        rem = totalExp / (newExp * newAg);
    }
    if (rem > 1.0f) {
        newAg = std::clamp(newAg * rem, 4.0f, 8.0f);
        rem = totalExp / (newExp * newAg);
    }
    if (rem > 1.0f) {
        newDg = std::clamp(rem, 1.0f, 2.5f);
    }

    mExposure = static_cast<int>(newExp + 0.5f);
    mGain = std::clamp(static_cast<int>(512.0f - 512.0f / newAg + 0.5f), 0, 448);
    mDigitalGain = std::clamp(static_cast<int>(newDg * 256.0f + 0.5f), 256, 640);
    applyExposureAndGain();
}

void Imx230Camera::renderToYCbCr(const uint8_t* frame, const android_ycbcr& dst, int dstW, int dstH,
                                 const CropRect& activeCrop) const {
    if (mUseHwIsp) {
        renderNv12ToYCbCr(frame, dst, dstW, dstH, activeCrop);
    } else {
        renderRawToYCbCr(frame, dst, dstW, dstH, activeCrop);
    }
}

void Imx230Camera::renderNv12ToYCbCr(const uint8_t* nv12, const android_ycbcr& dst, int dstW,
                                     int dstH, const CropRect& activeCrop) const {
    if (dstW <= 0 || dstH <= 0) return;
    const int64_t t0 = bootTimeNs();

    const uint8_t* srcY = nv12;
    const uint8_t* srcUv = nv12 + mPixUvOff;
    const size_t srcStride = static_cast<size_t>(mPixYStride);
    uint8_t* yBase = static_cast<uint8_t*>(dst.y);
    uint8_t* cbBase = static_cast<uint8_t*>(dst.cb);
    uint8_t* crBase = static_cast<uint8_t*>(dst.cr);
    const size_t yStride = dst.ystride;
    const size_t cStride = dst.cstride;
    const size_t cStep = dst.chroma_step;

    const bool fullCrop = (activeCrop.x == 0 && activeCrop.y == 0 && activeCrop.w == kFullW &&
                           activeCrop.h == kFullH);

    // Single-threaded 1:1 fast copy path (1280x960 photo / 1920x1080 or 1280x720 video).
    // Avoid waking the 2 helper threads 32x/sec for a ~1.8 MB linear copy so A57s stay idle.
    if (fullCrop && dstW == mPixW && dstH == mPixH) {
        const int srcW = mPixW;
        const int uvH = mPixH / 2;
        if (yStride == static_cast<size_t>(srcW) && srcStride == static_cast<size_t>(srcW)) {
            memcpy(yBase, srcY, static_cast<size_t>(srcW) * mPixH);
        } else {
            for (int y = 0; y < mPixH; y++) {
                memcpy(yBase + y * yStride, srcY + y * srcStride, srcW);
            }
        }
        if (cStep == 2 && crBase == cbBase + 1) {
            if (cStride == static_cast<size_t>(srcW) && srcStride == static_cast<size_t>(srcW)) {
                memcpy(cbBase, srcUv, static_cast<size_t>(srcW) * uvH);
            } else {
                for (int y = 0; y < uvH; y++) {
                    memcpy(cbBase + y * cStride, srcUv + y * srcStride, srcW);
                }
            }
        } else if (cStep == 2 && cbBase == crBase + 1) {
            for (int y = 0; y < uvH; y++) {
                const uint8_t* s = srcUv + y * srcStride;
                uint8_t* d = crBase + y * cStride;
                int x = 0;
#if defined(__aarch64__)
                for (; x + 16 <= srcW; x += 16) {
                    vst1q_u8(d + x, vrev16q_u8(vld1q_u8(s + x)));
                }
#endif
                for (; x + 1 < srcW; x += 2) {
                    d[x] = s[x + 1];
                    d[x + 1] = s[x];
                }
            }
        } else if (cStep == 1) {
            for (int y = 0; y < uvH; y++) {
                const uint8_t* s = srcUv + y * srcStride;
                uint8_t* cb = cbBase + y * cStride;
                uint8_t* cr = crBase + y * cStride;
                int x = 0;
#if defined(__aarch64__)
                for (; x + 16 <= srcW / 2; x += 16) {
                    uint8x16x2_t v = vld2q_u8(s + x * 2);
                    vst1q_u8(cb + x, v.val[0]);
                    vst1q_u8(cr + x, v.val[1]);
                }
#endif
                for (; x < srcW / 2; x++) {
                    cb[x] = s[x * 2];
                    cr[x] = s[x * 2 + 1];
                }
            }
        } else {
            for (int y = 0; y < uvH; y++) {
                const uint8_t* s = srcUv + y * srcStride;
                uint8_t* cb = cbBase + y * cStride;
                uint8_t* cr = crBase + y * cStride;
                for (int x = 0; x < srcW / 2; x++) {
                    cb[x * cStep] = s[x * 2];
                    cr[x * cStep] = s[x * 2 + 1];
                }
            }
        }
        mIspAccumNs += (bootTimeNs() - t0);
        mIspSamples++;
        return;
    }

    // Aspect-fitted / zoomed ARM64 NEON bilinear resize path (1280x960 / 1280x720 preview
    // alongside 1080p30 video, digital zoom). Uses NEON 16-wide vertical blend + vqtbl1/vqtbl2
    // 8-wide horizontal resample so dual-stream 1080p30 video runs at locked 30+ fps.
    int sx0 = std::clamp((activeCrop.x * mPixW) / kFullW, 0, mPixW - 4);
    int sy0 = std::clamp((activeCrop.y * mPixH) / kFullH, 0, mPixH - 4);
    int scW = std::clamp((activeCrop.w * mPixW) / kFullW, 4, mPixW - sx0);
    int scH = std::clamp((activeCrop.h * mPixH) / kFullH, 4, mPixH - sy0);

    int fitW = scW, fitH = scH;
    if (dstW * scH > dstH * scW) {
        fitH = std::max(2, (scW * dstH) / dstW);
    } else {
        fitW = std::max(2, (scH * dstW) / dstH);
    }
    const int offX = sx0 + (scW - fitW) / 2;
    const int offY = sy0 + (scH - fitH) / 2;

    std::vector<uint16_t> xIdx(dstW);
    std::vector<uint8_t> wxArr(dstW);
    for (int x = 0; x < dstW; x++) {
        int x16 = (offX << 4) + ((x * (fitW - 1)) << 4) / std::max(1, dstW - 1);
        xIdx[x] = static_cast<uint16_t>(std::clamp(x16 >> 4, 0, mPixW - 2));
        wxArr[x] = static_cast<uint8_t>(x16 & 0x0F);
    }
    const int xMin = xIdx[0];
    const int xEnd = std::min(mPixW, static_cast<int>(xIdx[dstW - 1]) + 2);

    const int dstUvW = dstW / 2;
    const int dstUvH = dstH / 2;
    const int srcUvW = mPixW / 2;
    const int srcUvH = mPixH / 2;
    std::vector<uint16_t> uvXIdx(dstUvW);
    for (int x = 0; x < dstUvW; x++) {
        int cx = (offX / 2) + (x * std::max(1, fitW / 2 - 1)) / std::max(1, dstUvW - 1);
        uvXIdx[x] = static_cast<uint16_t>(std::clamp(cx, 0, srcUvW - 1));
    }
    const int uvMinByte = uvXIdx[0] * 2;
    const int uvEndByte = std::min(mPixW, static_cast<int>(uvXIdx[dstUvW - 1]) * 2 + 2);

#if defined(__aarch64__)
    const int nYBlk = dstW / 8;
    std::vector<uint16_t> yBlkBase(nYBlk);
    std::vector<uint8_t> yBlkIdx0(static_cast<size_t>(nYBlk) * 8);
    std::vector<uint8_t> yBlkIdx1(static_cast<size_t>(nYBlk) * 8);
    std::vector<uint8_t> yBlkWx(static_cast<size_t>(nYBlk) * 8);
    std::vector<uint8_t> yBlkIwx(static_cast<size_t>(nYBlk) * 8);
    int yMaxSpan = 0;
    for (int b = 0; b < nYBlk; b++) {
        const uint16_t base = xIdx[b * 8];
        yBlkBase[b] = base;
        const int span = static_cast<int>(xIdx[b * 8 + 7] + 1 - base) + 1;
        if (span > yMaxSpan) yMaxSpan = span;
        for (int k = 0; k < 8; k++) {
            const uint8_t d = static_cast<uint8_t>(xIdx[b * 8 + k] - base);
            yBlkIdx0[b * 8 + k] = d;
            yBlkIdx1[b * 8 + k] = static_cast<uint8_t>(d + 1);
            yBlkWx[b * 8 + k] = wxArr[b * 8 + k];
            yBlkIwx[b * 8 + k] = static_cast<uint8_t>(16 - wxArr[b * 8 + k]);
        }
    }

    const bool uvSwap = (cStep == 2 && cbBase == crBase + 1);
    const bool uvFastInterleaved =
            (cStep == 2 && (crBase == cbBase + 1 || cbBase == crBase + 1));
    const int nUvBlk = uvFastInterleaved ? (dstUvW / 8) : 0;
    std::vector<uint16_t> uvBlkBase(nUvBlk);
    std::vector<uint8_t> uvBlkTbl(static_cast<size_t>(nUvBlk) * 16);
    int uvMaxSpan = 0;
    for (int b = 0; b < nUvBlk; b++) {
        const uint16_t base = static_cast<uint16_t>(uvXIdx[b * 8] * 2);
        uvBlkBase[b] = base;
        const int span = static_cast<int>(uvXIdx[b * 8 + 7] * 2 + 1 - base) + 1;
        if (span > uvMaxSpan) uvMaxSpan = span;
        for (int k = 0; k < 8; k++) {
            const uint8_t d = static_cast<uint8_t>(uvXIdx[b * 8 + k] * 2 - base);
            uvBlkTbl[b * 16 + k * 2 + 0] = uvSwap ? static_cast<uint8_t>(d + 1) : d;
            uvBlkTbl[b * 16 + k * 2 + 1] = uvSwap ? d : static_cast<uint8_t>(d + 1);
        }
    }
#endif

    parallelForRows(dstH, [&](int yStart, int yEnd) {
        // L1-resident blended row buffers (+32B tail padding for safe NEON vld1q_u8_x2 gathers).
        std::vector<uint8_t> vertBuf(static_cast<size_t>(mPixW) + 32);
        std::vector<uint8_t> uvRowBuf(static_cast<size_t>(mPixW) + 32);
        int cachedCySrc = -100;

        for (int y = yStart; y < yEnd; y++) {
            const int y16 = (offY << 4) + ((y * (fitH - 1)) << 4) / std::max(1, dstH - 1);
            const int sy = std::clamp(y16 >> 4, 0, mPixH - 2);
            const int wy = y16 & 0x0F;
            const int iwy = 16 - wy;
            const uint8_t* sRow0 = srcY + static_cast<size_t>(sy) * srcStride;
            const uint8_t* sRow1 = srcY + static_cast<size_t>(sy + 1) * srcStride;
            uint8_t* vBuf = vertBuf.data();

            if (wy == 0) {
                memcpy(vBuf + xMin, sRow0 + xMin, static_cast<size_t>(xEnd - xMin));
            } else {
                int sx = xMin;
#if defined(__aarch64__)
                const uint8x8_t vWy = vdup_n_u8(static_cast<uint8_t>(wy));
                const uint8x8_t vIwy = vdup_n_u8(static_cast<uint8_t>(iwy));
                for (; sx + 16 <= xEnd; sx += 16) {
                    uint8x16_t a = vld1q_u8(sRow0 + sx);
                    uint8x16_t b = vld1q_u8(sRow1 + sx);
                    uint16x8_t lo =
                            vmlal_u8(vmull_u8(vget_low_u8(a), vIwy), vget_low_u8(b), vWy);
                    uint16x8_t hi =
                            vmlal_u8(vmull_u8(vget_high_u8(a), vIwy), vget_high_u8(b), vWy);
                    vst1q_u8(vBuf + sx, vcombine_u8(vrshrn_n_u16(lo, 4), vrshrn_n_u16(hi, 4)));
                }
#endif
                for (; sx < xEnd; sx++) {
                    vBuf[sx] = static_cast<uint8_t>((iwy * sRow0[sx] + wy * sRow1[sx] + 8) >> 4);
                }
            }
            const uint8_t padY = vBuf[xEnd - 1];
            memset(vBuf + xEnd, padY, 32);

            uint8_t* yOut = yBase + static_cast<size_t>(y) * yStride;
            int x = 0;
#if defined(__aarch64__)
            if (yMaxSpan <= 16) {
                for (int b = 0; b < nYBlk; b++, x += 8) {
                    uint8x16_t src16 = vld1q_u8(vBuf + yBlkBase[b]);
                    uint8x8_t p0 = vqtbl1_u8(src16, vld1_u8(yBlkIdx0.data() + b * 8));
                    uint8x8_t p1 = vqtbl1_u8(src16, vld1_u8(yBlkIdx1.data() + b * 8));
                    uint16x8_t acc = vmull_u8(p0, vld1_u8(yBlkIwx.data() + b * 8));
                    acc = vmlal_u8(acc, p1, vld1_u8(yBlkWx.data() + b * 8));
                    vst1_u8(yOut + x, vrshrn_n_u16(acc, 4));
                }
            } else if (yMaxSpan <= 32) {
                for (int b = 0; b < nYBlk; b++, x += 8) {
                    uint8x16x2_t src32 = vld1q_u8_x2(vBuf + yBlkBase[b]);
                    uint8x8_t p0 = vqtbl2_u8(src32, vld1_u8(yBlkIdx0.data() + b * 8));
                    uint8x8_t p1 = vqtbl2_u8(src32, vld1_u8(yBlkIdx1.data() + b * 8));
                    uint16x8_t acc = vmull_u8(p0, vld1_u8(yBlkIwx.data() + b * 8));
                    acc = vmlal_u8(acc, p1, vld1_u8(yBlkWx.data() + b * 8));
                    vst1_u8(yOut + x, vrshrn_n_u16(acc, 4));
                }
            }
#endif
            for (; x < dstW; x++) {
                const int sx = xIdx[x];
                const int wx = wxArr[x];
                yOut[x] = static_cast<uint8_t>(((16 - wx) * vBuf[sx] + wx * vBuf[sx + 1] + 8) >> 4);
            }

            if ((y & 1) == 0) {
                const int cyDst = y >> 1;
                const int cySrc = std::clamp(
                        (offY / 2) + (cyDst * std::max(1, fitH / 2 - 1)) / std::max(1, dstUvH - 1),
                        0, srcUvH - 1);
                if (cySrc != cachedCySrc) {
                    memcpy(uvRowBuf.data() + uvMinByte,
                           srcUv + static_cast<size_t>(cySrc) * srcStride + uvMinByte,
                           static_cast<size_t>(uvEndByte - uvMinByte));
                    uvRowBuf[uvEndByte] = uvRowBuf[uvEndByte - 2];
                    uvRowBuf[uvEndByte + 1] = uvRowBuf[uvEndByte - 1];
                    for (int p = 2; p < 32; p += 2) {
                        uvRowBuf[uvEndByte + p] = uvRowBuf[uvEndByte - 2];
                        uvRowBuf[uvEndByte + p + 1] = uvRowBuf[uvEndByte - 1];
                    }
                    cachedCySrc = cySrc;
                }
                const uint8_t* uvSrcRow = uvRowBuf.data();
                uint8_t* cbOut = cbBase + static_cast<size_t>(cyDst) * cStride;
                uint8_t* crOut = crBase + static_cast<size_t>(cyDst) * cStride;
                if (cStep == 2 && (crOut == cbOut + 1 || cbOut == crOut + 1)) {
                    uint8_t* uvDst = (crOut == cbOut + 1) ? cbOut : crOut;
                    int ux = 0;
#if defined(__aarch64__)
                    if (uvMaxSpan <= 16) {
                        for (int b = 0; b < nUvBlk; b++, ux += 8) {
                            uint8x16_t src16 = vld1q_u8(uvSrcRow + uvBlkBase[b]);
                            uint8x16_t idx16 = vld1q_u8(uvBlkTbl.data() + b * 16);
                            vst1q_u8(uvDst + ux * 2, vqtbl1q_u8(src16, idx16));
                        }
                    } else if (uvMaxSpan <= 32) {
                        for (int b = 0; b < nUvBlk; b++, ux += 8) {
                            uint8x16x2_t src32 = vld1q_u8_x2(uvSrcRow + uvBlkBase[b]);
                            uint8x16_t idx16 = vld1q_u8(uvBlkTbl.data() + b * 16);
                            vst1q_u8(uvDst + ux * 2, vqtbl2q_u8(src32, idx16));
                        }
                    }
#endif
                    if (crOut == cbOut + 1) {
                        for (; ux < dstUvW; ux++) {
                            const int sx = uvXIdx[ux] * 2;
                            uvDst[ux * 2] = uvSrcRow[sx];
                            uvDst[ux * 2 + 1] = uvSrcRow[sx + 1];
                        }
                    } else {
                        for (; ux < dstUvW; ux++) {
                            const int sx = uvXIdx[ux] * 2;
                            uvDst[ux * 2] = uvSrcRow[sx + 1];
                            uvDst[ux * 2 + 1] = uvSrcRow[sx];
                        }
                    }
                } else {
                    for (int ux = 0; ux < dstUvW; ux++) {
                        const int sx = uvXIdx[ux] * 2;
                        cbOut[ux * cStep] = uvSrcRow[sx];
                        crOut[ux * cStep] = uvSrcRow[sx + 1];
                    }
                }
            }
        }
    });

    mIspAccumNs += (bootTimeNs() - t0);
    mIspSamples++;
}

void Imx230Camera::renderRawToYCbCr(const uint8_t* raw, const android_ycbcr& dst, int dstW,
                                    int dstH, const CropRect& activeCrop) const {
    if (dstW <= 0 || dstH <= 0) return;
    const int64_t t0 = bootTimeNs();
    const int bpl = (kRawW * 3) / 2;

    int qx0 = std::clamp((activeCrop.x * kQuadW) / kFullW, 0, kQuadW - 4);
    int qy0 = std::clamp((activeCrop.y * kQuadH) / kFullH, 0, kQuadH - 4);
    int cropW = std::clamp((activeCrop.w * kQuadW) / kFullW, 4, kQuadW - qx0);
    int cropH = std::clamp((activeCrop.h * kQuadH) / kFullH, 4, kQuadH - qy0);

    int fitW = cropW, fitH = cropH;
    if (dstW * cropH > dstH * cropW) {
        fitH = std::max(2, (cropW * dstH) / dstW);
    } else {
        fitW = std::max(2, (cropH * dstW) / dstH);
    }
    const int offX = qx0 + (cropW - fitW) / 2;
    const int offY = qy0 + (cropH - fitH) / 2;

    const int rGainQ8 = static_cast<int>(mRGain * 256.0f + 0.5f);
    const int bGainQ8 = static_cast<int>(mBGain * 256.0f + 0.5f);
    const int* ccm = mCcmQ8;

    uint8_t* yBase = static_cast<uint8_t*>(dst.y);
    uint8_t* cbBase = static_cast<uint8_t*>(dst.cb);
    uint8_t* crBase = static_cast<uint8_t*>(dst.cr);
    const size_t yStride = dst.ystride;
    const size_t cStride = dst.cstride;
    const size_t cStep = dst.chroma_step;

    std::vector<uint16_t> qxIdx(dstW);
    std::vector<uint8_t> wxArr(dstW);
    std::vector<uint8_t> colR2(dstW);
    const int64_t qW2 = static_cast<int64_t>(kQuadW) * kQuadW;
    const int64_t qH2 = static_cast<int64_t>(kQuadH) * kQuadH;
    const int maxQx = kQuadW - 2;
    const int maxQy = kQuadH - 2;
    const uint8_t* gammaLut = mGammaLut;
    const uint16_t* lscLut = mLscLut;
    for (int x = 0; x < dstW; x++) {
        int qx16 = (offX << 4) + ((x * (fitW - 1)) << 4) / std::max(1, dstW - 1);
        int qx = std::clamp(qx16 >> 4, 0, maxQx);
        qxIdx[x] = static_cast<uint16_t>(qx);
        wxArr[x] = static_cast<uint8_t>(qx16 & 0x0F);
        int64_t dx = 2LL * qx - kQuadW;
        colR2[x] = static_cast<uint8_t>(std::min<int64_t>(32, (dx * dx * 32) / qW2));
    }
    const int qxMin = qxIdx[0];
    const int qxEnd = std::min(kQuadW, static_cast<int>(qxIdx[dstW - 1]) + 2);
    const int qxSpan = std::max(2, qxEnd - qxMin);

    parallelForRows(dstH, [&](int yStart, int yEnd) {
        uint16_t rRowA[kQuadW], gRowA[kQuadW], bRowA[kQuadW];
        uint16_t rRowB[kQuadW], gRowB[kQuadW], bRowB[kQuadW];
        uint16_t rVert[kQuadW], gVert[kQuadW], bVert[kQuadW];
        uint16_t *r0 = rRowA, *g0 = gRowA, *b0 = bRowA;
        uint16_t *r1 = rRowB, *g1 = gRowB, *b1 = bRowB;
        int cachedQy = -10;

        for (int y = yStart; y < yEnd; y++) {
            const int qy16 = (offY << 4) + ((y * (fitH - 1)) << 4) / std::max(1, dstH - 1);
            const int qy = std::clamp(qy16 >> 4, 0, maxQy);
            const uint16_t wy = static_cast<uint16_t>(qy16 & 0x0F);
            const uint16_t iwy = static_cast<uint16_t>(16 - wy);

            if (qy == cachedQy + 1) {
                std::swap(r0, r1);
                std::swap(g0, g1);
                std::swap(b0, b1);
                unpackQuadRow(raw + ((qy + 1) * 2) * bpl + qxMin * 3, bpl, qxSpan, r1 + qxMin,
                              g1 + qxMin, b1 + qxMin);
                cachedQy = qy;
            } else if (qy != cachedQy) {
                unpackQuadRow(raw + (qy * 2) * bpl + qxMin * 3, bpl, qxSpan, r0 + qxMin, g0 + qxMin,
                              b0 + qxMin);
                unpackQuadRow(raw + ((qy + 1) * 2) * bpl + qxMin * 3, bpl, qxSpan, r1 + qxMin,
                              g1 + qxMin, b1 + qxMin);
                cachedQy = qy;
            }

            for (int q = qxMin; q < qxEnd; q++) {
                rVert[q] = static_cast<uint16_t>((iwy * r0[q] + wy * r1[q] + 8) >> 4);
                gVert[q] = static_cast<uint16_t>((iwy * g0[q] + wy * g1[q] + 8) >> 4);
                bVert[q] = static_cast<uint16_t>((iwy * b0[q] + wy * b1[q] + 8) >> 4);
            }

            const int64_t dy = 2LL * qy - kQuadH;
            const int rowR2 = static_cast<int>(std::min<int64_t>(32, (dy * dy * 32) / qH2));
            uint8_t* yOut = yBase + y * yStride;
            const bool writeChroma = ((y & 1) == 0);
            uint8_t* cbOut = writeChroma ? (cbBase + (y >> 1) * cStride) : nullptr;
            uint8_t* crOut = writeChroma ? (crBase + (y >> 1) * cStride) : nullptr;

            for (int x = 0; x < dstW; x++) {
                const int qi = qxIdx[x];
                const int wx = wxArr[x];
                const int iwx = 16 - wx;
                int r = (iwx * rVert[qi] + wx * rVert[qi + 1] + 8) >> 4;
                int g = (iwx * gVert[qi] + wx * gVert[qi + 1] + 8) >> 4;
                int b = (iwx * bVert[qi] + wx * bVert[qi + 1] + 8) >> 4;
                uint8_t R, G, B;
                processRgb(r, g, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[x]], ccm, gammaLut, R, G,
                           B);
                yOut[x] = clampU8((77 * R + 150 * G + 29 * B + 128) >> 8);
                if (writeChroma && ((x & 1) == 0)) {
                    const size_t ci = static_cast<size_t>(x >> 1) * cStep;
                    cbOut[ci] = clampU8(((-43 * R - 85 * G + 128 * B + 128) >> 8) + 128);
                    crOut[ci] = clampU8(((128 * R - 107 * G - 21 * B + 128) >> 8) + 128);
                }
            }
        }
    });

    mIspAccumNs += (bootTimeNs() - t0);
    mIspSamples++;
}

size_t Imx230Camera::renderNv12ToJpeg(const uint8_t* nv12, int srcW, int srcH, int dstW, int dstH,
                                      int quality, int orientationDeg, const CropRect& activeCrop,
                                      uint8_t* dst, size_t maxDstBytes) const {
    const uint8_t* srcY = nv12;
    const size_t srcStride = (srcW == mPixW && srcH == mPixH) ? static_cast<size_t>(mPixYStride)
                                                              : static_cast<size_t>(srcW);
    const uint8_t* srcUv = nv12 + ((srcW == mPixW && srcH == mPixH)
                                           ? mPixUvOff
                                           : (static_cast<size_t>(srcW) * srcH));

    int sx0 = std::clamp((activeCrop.x * srcW) / kFullW, 0, srcW - 4);
    int sy0 = std::clamp((activeCrop.y * srcH) / kFullH, 0, srcH - 4);
    int scW = std::clamp((activeCrop.w * srcW) / kFullW, 4, srcW - sx0);
    int scH = std::clamp((activeCrop.h * srcH) / kFullH, 4, srcH - sy0);

    int fitW = scW, fitH = scH;
    if (dstW * scH > dstH * scW) {
        fitH = std::max(2, (scW * dstH) / dstW);
    } else {
        fitW = std::max(2, (scH * dstW) / dstH);
    }
    const int offX = sx0 + (scW - fitW) / 2;
    const int offY = sy0 + (scH - fitH) / 2;

    const int deg = ((orientationDeg % 360) + 360) % 360;
    const bool rot90or270 = (deg == 90 || deg == 270);
    const int encW = rot90or270 ? dstH : dstW;
    const int encH = rot90or270 ? dstW : dstH;
    std::vector<uint8_t> rgb(static_cast<size_t>(encW) * encH * 3);

    for (int y = 0; y < dstH; y++) {
        const int sy = std::clamp(offY + (y * (fitH - 1)) / std::max(1, dstH - 1), 0, srcH - 1);
        const uint8_t* yRow = srcY + static_cast<size_t>(sy) * srcStride;
        const uint8_t* uvRow = srcUv + static_cast<size_t>(sy >> 1) * srcStride;
        for (int x = 0; x < dstW; x++) {
            const int sx = std::clamp(offX + (x * (fitW - 1)) / std::max(1, dstW - 1), 0, srcW - 1);
            const int Y = yRow[sx];
            const int u = static_cast<int>(uvRow[sx & ~1]) - 128;
            const int v = static_cast<int>(uvRow[(sx & ~1) + 1]) - 128;
            const uint8_t R = clampU8(Y + ((359 * v) >> 8));
            const uint8_t G = clampU8(Y - ((88 * u + 183 * v) >> 8));
            const uint8_t B = clampU8(Y + ((454 * u) >> 8));

            int dx = x, dy = y;
            if (deg == 90) {
                dx = dstH - 1 - y;
                dy = x;
            } else if (deg == 180) {
                dx = dstW - 1 - x;
                dy = dstH - 1 - y;
            } else if (deg == 270) {
                dx = y;
                dy = dstW - 1 - x;
            }
            uint8_t* dPx = rgb.data() + (static_cast<size_t>(dy) * encW + dx) * 3;
            dPx[0] = R;
            dPx[1] = G;
            dPx[2] = B;
        }
    }

    return compressRgbToJpeg(rgb.data(), encW, encH, quality, exposureNs(), iso(), dst,
                             maxDstBytes);
}

size_t Imx230Camera::renderToJpeg(const uint8_t* raw, int srcW, int srcH, int dstW, int dstH,
                                  int quality, int orientationDeg, const CropRect& activeCrop,
                                  uint8_t* dst, size_t maxDstBytes) const {
    const int bpl = (srcW * 3) / 2;
    const int rGainQ8 = static_cast<int>(mRGain * 256.0f + 0.5f);
    const int bGainQ8 = static_cast<int>(mBGain * 256.0f + 0.5f);
    const int* ccm = mCcmQ8;
    const uint8_t* gammaLut = mGammaLut;
    const uint16_t* lscLut = mLscLut;

    const int64_t capExpNs =
            (srcW == kFullW && mStillExposureNs > 0) ? mStillExposureNs : exposureNs();
    const int32_t capIso = (srcW == kFullW && mStillIso > 0) ? mStillIso : iso();

    const int isoFactor = std::clamp((capIso - 100) / 150, 0, 10);
    const int chromaLumaThr = 18 + isoFactor * 3;
    const int lumaCore = 2 + (isoFactor * 3) / 4;
    const int sharpGain = std::max(2, 7 - isoFactor / 2);

    int sx0 = std::clamp((activeCrop.x * srcW) / kFullW, 0, srcW - 8) & ~1;
    int sy0 = std::clamp((activeCrop.y * srcH) / kFullH, 0, srcH - 8) & ~1;
    int scW = std::clamp((activeCrop.w * srcW) / kFullW, 8, srcW - sx0) & ~1;
    int scH = std::clamp((activeCrop.h * srcH) / kFullH, 8, srcH - sy0) & ~1;

    int fitW = scW, fitH = scH;
    if (dstW * scH > dstH * scW) {
        fitH = std::max(8, (scW * dstH) / dstW) & ~1;
    } else {
        fitW = std::max(8, (scH * dstW) / dstH) & ~1;
    }
    const int offX = (sx0 + (scW - fitW) / 2) & ~1;
    const int offY = (sy0 + (scH - fitH) / 2) & ~1;

    const int deg = ((orientationDeg % 360) + 360) % 360;
    const bool rot90or270 = (deg == 90 || deg == 270);
    const int encW = rot90or270 ? dstH : dstW;
    const int encH = rot90or270 ? dstW : dstH;

    std::vector<uint8_t> rgb(static_cast<size_t>(encW) * encH * 3);

    std::vector<int> srcXMap(dstW);
    std::vector<uint8_t> colR2(dstW);
    const int64_t sW2 = static_cast<int64_t>(srcW) * srcW;
    const int64_t sH2 = static_cast<int64_t>(srcH) * srcH;
    for (int x = 0; x < dstW; x++) {
        int sx = std::clamp(offX + (x * fitW) / dstW, 2, srcW - 3);
        srcXMap[x] = sx;
        int64_t dx = 2LL * sx - srcW;
        colR2[x] = static_cast<uint8_t>(std::min<int64_t>(32, (dx * dx * 32) / sW2));
    }

    auto flushStrip = [&](const uint8_t* strip, int y0, int count) {
        if (deg == 90) {
            for (int x = 0; x < dstW; x++) {
                uint8_t* dRow =
                        rgb.data() + (static_cast<size_t>(x) * encW + (dstH - y0 - count)) * 3;
                for (int k = count - 1; k >= 0; k--) {
                    const uint8_t* sPx = strip + (static_cast<size_t>(k) * dstW + x) * 3;
                    dRow[0] = sPx[0];
                    dRow[1] = sPx[1];
                    dRow[2] = sPx[2];
                    dRow += 3;
                }
            }
        } else if (deg == 270) {
            for (int x = 0; x < dstW; x++) {
                uint8_t* dRow = rgb.data() + (static_cast<size_t>(dstW - 1 - x) * encW + y0) * 3;
                for (int k = 0; k < count; k++) {
                    const uint8_t* sPx = strip + (static_cast<size_t>(k) * dstW + x) * 3;
                    dRow[0] = sPx[0];
                    dRow[1] = sPx[1];
                    dRow[2] = sPx[2];
                    dRow += 3;
                }
            }
        } else if (deg == 180) {
            for (int k = 0; k < count; k++) {
                const int y = y0 + k;
                const uint8_t* sRow = strip + static_cast<size_t>(k) * dstW * 3;
                uint8_t* dRow = rgb.data() + static_cast<size_t>(dstH - 1 - y) * dstW * 3;
                for (int x = 0; x < dstW; x++) {
                    const uint8_t* sPx = sRow + (dstW - 1 - x) * 3;
                    dRow[x * 3 + 0] = sPx[0];
                    dRow[x * 3 + 1] = sPx[1];
                    dRow[x * 3 + 2] = sPx[2];
                }
            }
        } else {
            memcpy(rgb.data() + static_cast<size_t>(y0) * dstW * 3, strip,
                   static_cast<size_t>(count) * dstW * 3);
        }
    };

    const int64_t tRender0 = bootTimeNs();
    if (dstW <= fitW / 2 && dstH <= fitH / 2) {
        const int srcQuadW = srcW / 2;
        const int srcQuadH = srcH / 2;
        const int qOffX = offX / 2, qOffY = offY / 2;
        const int qFitW = std::max(2, fitW / 2), qFitH = std::max(2, fitH / 2);
        const int maxQx = srcQuadW - 2, maxQy = srcQuadH - 2;

        std::vector<int> qxMap(dstW);
        std::vector<uint8_t> wxMap(dstW);
        for (int x = 0; x < dstW; x++) {
            int qx16 = (qOffX << 4) + ((x * (qFitW - 1)) << 4) / std::max(1, dstW - 1);
            qxMap[x] = std::clamp(qx16 >> 4, 0, maxQx);
            wxMap[x] = static_cast<uint8_t>(qx16 & 0x0F);
        }

        parallelForRows(dstH, [&](int yStart, int yEnd) {
            constexpr int kStrip = 32;
            std::vector<uint16_t> rA(srcQuadW), gA(srcQuadW), bA(srcQuadW);
            std::vector<uint16_t> rB(srcQuadW), gB(srcQuadW), bB(srcQuadW);
            uint16_t *r0 = rA.data(), *g0 = gA.data(), *b0 = bA.data();
            uint16_t *r1 = rB.data(), *g1 = gB.data(), *b1 = bB.data();
            int cachedQy = -10;

            std::vector<uint8_t> rawStrip(static_cast<size_t>(kStrip + 2) * dstW * 3);
            std::vector<int16_t> yStrip(static_cast<size_t>(kStrip + 2) * dstW);
            std::vector<int16_t> uStrip(static_cast<size_t>(kStrip + 2) * dstW);
            std::vector<int16_t> vStrip(static_cast<size_t>(kStrip + 2) * dstW);
            std::vector<uint8_t> filtStrip(static_cast<size_t>(kStrip) * dstW * 3);

            for (int y0 = yStart; y0 < yEnd; y0 += kStrip) {
                const int cnt = std::min(kStrip, yEnd - y0);
                for (int k = -1; k <= cnt; k++) {
                    const int y = std::clamp(y0 + k, 0, dstH - 1);
                    const int qy16 =
                            (qOffY << 4) + ((y * (qFitH - 1)) << 4) / std::max(1, dstH - 1);
                    const int qy = std::clamp(qy16 >> 4, 0, maxQy);
                    const int wy = qy16 & 0x0F;
                    const int iwy = 16 - wy;
                    if (qy == cachedQy + 1) {
                        std::swap(r0, r1);
                        std::swap(g0, g1);
                        std::swap(b0, b1);
                        unpackQuadRow(raw + ((qy + 1) * 2) * bpl, bpl, srcQuadW, r1, g1, b1);
                        cachedQy = qy;
                    } else if (qy != cachedQy) {
                        unpackQuadRow(raw + (qy * 2) * bpl, bpl, srcQuadW, r0, g0, b0);
                        unpackQuadRow(raw + ((qy + 1) * 2) * bpl, bpl, srcQuadW, r1, g1, b1);
                        cachedQy = qy;
                    }

                    const int64_t dy = 2LL * (qy * 2) - srcH;
                    const int rowR2 =
                            static_cast<int>(std::min<int64_t>(32, (dy * dy * 32) / sH2));
                    uint8_t* out = rawStrip.data() + static_cast<size_t>(k + 1) * dstW * 3;
                    for (int x = 0; x < dstW; x++) {
                        const int qi = qxMap[x];
                        const int wx = wxMap[x];
                        const int iwx = 16 - wx;
                        const int w00 = iwx * iwy, w01 = wx * iwy;
                        const int w10 = iwx * wy, w11 = wx * wy;
                        int r = (w00 * r0[qi] + w01 * r0[qi + 1] + w10 * r1[qi] +
                                 w11 * r1[qi + 1] + 128) >>
                                8;
                        int g = (w00 * g0[qi] + w01 * g0[qi + 1] + w10 * g1[qi] +
                                 w11 * g1[qi + 1] + 128) >>
                                8;
                        int b = (w00 * b0[qi] + w01 * b0[qi + 1] + w10 * b1[qi] +
                                 w11 * b1[qi + 1] + 128) >>
                                8;
                        processRgb(r, g, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[x]], ccm,
                                   gammaLut, out[x * 3 + 0], out[x * 3 + 1], out[x * 3 + 2]);
                    }
                    const size_t yOff = static_cast<size_t>(k + 1) * dstW;
                    rgbRowToYuvCoCg(out, yStrip.data() + yOff, uStrip.data() + yOff,
                                    vStrip.data() + yOff, dstW);
                }
                for (int k = 0; k < cnt; k++) {
                    const size_t up = static_cast<size_t>(k) * dstW;
                    const size_t mid = static_cast<size_t>(k + 1) * dstW;
                    const size_t dn = static_cast<size_t>(k + 2) * dstW;
                    enhanceYuvRowFast(yStrip.data() + up, uStrip.data() + up, vStrip.data() + up,
                                      yStrip.data() + mid, uStrip.data() + mid, vStrip.data() + mid,
                                      yStrip.data() + dn, uStrip.data() + dn, vStrip.data() + dn,
                                      rawStrip.data() + mid * 3,
                                      filtStrip.data() + static_cast<size_t>(k) * dstW * 3, dstW,
                                      chromaLumaThr, lumaCore, sharpGain);
                }
                flushStrip(filtStrip.data(), y0, cnt);
            }
        });
    } else {
        // Full-resolution 20 MP 5x5 Hamilton-Adams edge-directed demosaic +
        // impulse/PDAF outlier clamp + NEON bilateral chroma denoise & cored unsharp mask.
        parallelForRows(dstH, [&](int yStart, int yEnd) {
            constexpr int kStrip = 32;
            std::vector<uint16_t> buf0(srcW), buf1(srcW), buf2(srcW), buf3(srcW), buf4(srcW);
            uint16_t* pM2 = buf0.data();
            uint16_t* pM1 = buf1.data();
            uint16_t* p0 = buf2.data();
            uint16_t* pP1 = buf3.data();
            uint16_t* pP2 = buf4.data();
            int cachedSy = -10;

            std::vector<uint8_t> rawStrip(static_cast<size_t>(kStrip + 2) * dstW * 3);
            std::vector<int16_t> yStrip(static_cast<size_t>(kStrip + 2) * dstW);
            std::vector<int16_t> uStrip(static_cast<size_t>(kStrip + 2) * dstW);
            std::vector<int16_t> vStrip(static_cast<size_t>(kStrip + 2) * dstW);
            std::vector<uint8_t> filtStrip(static_cast<size_t>(kStrip) * dstW * 3);

            for (int y0 = yStart; y0 < yEnd; y0 += kStrip) {
                const int cnt = std::min(kStrip, yEnd - y0);
                for (int k = -1; k <= cnt; k++) {
                    const int y = std::clamp(y0 + k, 0, dstH - 1);
                    const int sy = std::clamp(offY + (y * fitH) / dstH, 2, srcH - 3);
                    if (sy == cachedSy + 1) {
                        uint16_t* tmp = pM2;
                        pM2 = pM1;
                        pM1 = p0;
                        p0 = pP1;
                        pP1 = pP2;
                        pP2 = tmp;
                        unpackRaw12Row(raw + (sy + 2) * bpl, srcW, pP2);
                        cachedSy = sy;
                    } else if (sy != cachedSy) {
                        unpackRaw12Row(raw + (sy - 2) * bpl, srcW, pM2);
                        unpackRaw12Row(raw + (sy - 1) * bpl, srcW, pM1);
                        unpackRaw12Row(raw + sy * bpl, srcW, p0);
                        unpackRaw12Row(raw + (sy + 1) * bpl, srcW, pP1);
                        unpackRaw12Row(raw + (sy + 2) * bpl, srcW, pP2);
                        cachedSy = sy;
                    }

                    const int64_t dy = 2LL * sy - srcH;
                    const int rowR2 =
                            static_cast<int>(std::min<int64_t>(32, (dy * dy * 32) / sH2));
                    uint8_t* out = rawStrip.data() + static_cast<size_t>(k + 1) * dstW * 3;
                    const bool isEvenRow = (sy & 1) == 0;
                    const bool directX = (offX == 0 && fitW == srcW && dstW == srcW);

                    auto demosaicRB = [&](int sx, bool isRed, int colIdx, uint8_t* dstPx) {
                        const int c = cleanBayerPel(pM2, p0, pP2, sx);
                        const int gL = p0[sx - 1], gR = p0[sx + 1];
                        const int gU = pM1[sx], gD = pP1[sx];
                        const int lapH = 2 * c - p0[sx - 2] - p0[sx + 2];
                        const int lapV = 2 * c - pM2[sx] - pP2[sx];
                        const int dh = std::abs(gL - gR) * 2 + std::abs(lapH);
                        const int dv = std::abs(gU - gD) * 2 + std::abs(lapV);
                        int g;
                        if (dh * 4 < dv * 3) {
                            g = ((gL + gR + 1) >> 1) + std::clamp((lapH + 2) >> 2, -48, 48);
                        } else if (dv * 4 < dh * 3) {
                            g = ((gU + gD + 1) >> 1) + std::clamp((lapV + 2) >> 2, -48, 48);
                        } else {
                            g = ((gL + gR + gU + gD + 2) >> 2) +
                                std::clamp((lapH + lapV + 4) >> 3, -48, 48);
                        }
                        g = clamp10(g);
                        const int diag =
                                ((pM1[sx - 1] + pM1[sx + 1] + pP1[sx - 1] + pP1[sx + 1] + 2) >>
                                 2) +
                                std::clamp(((4 * g - gL - gR - gU - gD) * 3) >> 3, -48, 48);
                        const int r = isRed ? c : clamp10(diag);
                        const int b = isRed ? clamp10(diag) : c;
                        processRgb(r, g, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[colIdx]], ccm,
                                   gammaLut, dstPx[0], dstPx[1], dstPx[2]);
                    };
                    auto demosaicG = [&](int sx, bool redHoriz, int colIdx, uint8_t* dstPx) {
                        const int c = cleanBayerPel(pM2, p0, pP2, sx);
                        const int hVal = ((p0[sx - 1] + p0[sx + 1] + 1) >> 1) +
                                         std::clamp((2 * c - p0[sx - 2] - p0[sx + 2] + 2) >> 2,
                                                    -48, 48);
                        const int vVal = ((pM1[sx] + pP1[sx] + 1) >> 1) +
                                         std::clamp((2 * c - pM2[sx] - pP2[sx] + 2) >> 2, -48,
                                                    48);
                        const int r = clamp10(redHoriz ? hVal : vVal);
                        const int b = clamp10(redHoriz ? vVal : hVal);
                        processRgb(r, c, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[colIdx]], ccm,
                                   gammaLut, dstPx[0], dstPx[1], dstPx[2]);
                    };

                    if (directX) {
                        // Fast unzoomed 20 MP path: sx == x in [2..srcW-3], ARM64 NEON 16 px/iter.
                        for (int x = 0; x < 2; x++) {
                            const int sx = srcXMap[x];
                            if (isEvenRow) {
                                if ((sx & 1) == 0) demosaicRB(sx, true, x, out + x * 3);
                                else demosaicG(sx, true, x, out + x * 3);
                            } else {
                                if ((sx & 1) == 0) demosaicG(sx, false, x, out + x * 3);
                                else demosaicRB(sx, false, x, out + x * 3);
                            }
                        }
                        int x = 2;
#if defined(__aarch64__)
                        const int16x8_t v28 = vdupq_n_s16(28);
                        const int16x8_t v48 = vdupq_n_s16(48);
                        const int16x8_t vM48 = vdupq_n_s16(-48);
                        const int16x8_t vZero16 = vdupq_n_s16(0);
                        const int16x8_t v1023 = vdupq_n_s16(1023);
                        const int16x8_t v959 = vdupq_n_s16(959);
                        const int16x8_t vBlk = vdupq_n_s16(kBlackLevel);
                        const int32x4_t vRG = vdupq_n_s32(rGainQ8);
                        const int32x4_t vBG = vdupq_n_s32(bGainQ8);

                        auto clean8 = [&](int16x8_t c, int16x8_t a, int16x8_t b, int16x8_t u,
                                          int16x8_t d) -> int16x8_t {
                            int16x8_t lo =
                                    vsubq_s16(vminq_s16(vminq_s16(a, b), vminq_s16(u, d)), v28);
                            int16x8_t hi =
                                    vaddq_s16(vmaxq_s16(vmaxq_s16(a, b), vmaxq_s16(u, d)), v28);
                            return vminq_s16(vmaxq_s16(c, lo), hi);
                        };
                        auto clamp10v = [&](int16x8_t v) -> int16x8_t {
                            return vminq_s16(vmaxq_s16(v, vZero16), v1023);
                        };
                        auto clamp48v = [&](int16x8_t v) -> int16x8_t {
                            return vminq_s16(vmaxq_s16(v, vM48), v48);
                        };
                        auto proc8 = [&](int16x8_t rV, int16x8_t gV, int16x8_t bV,
                                         const int16_t lscArr[8], uint8_t outR[8], uint8_t outG[8],
                                         uint8_t outB[8]) {
                            int16x8_t lscV = vld1q_s16(lscArr);
                            int16x8_t r0v = vmaxq_s16(vsubq_s16(rV, vBlk), vZero16);
                            int16x8_t g0v = vmaxq_s16(vsubq_s16(gV, vBlk), vZero16);
                            int16x8_t b0v = vmaxq_s16(vsubq_s16(bV, vBlk), vZero16);

                            int32x4_t rlLo = vshrq_n_s32(
                                    vmull_s16(vget_low_s16(r0v), vget_low_s16(lscV)), 8);
                            int32x4_t rlHi = vshrq_n_s32(
                                    vmull_high_s16(r0v, lscV), 8);
                            int32x4_t glLo = vshrq_n_s32(
                                    vmull_s16(vget_low_s16(g0v), vget_low_s16(lscV)), 8);
                            int32x4_t glHi = vshrq_n_s32(
                                    vmull_high_s16(g0v, lscV), 8);
                            int32x4_t blLo = vshrq_n_s32(
                                    vmull_s16(vget_low_s16(b0v), vget_low_s16(lscV)), 8);
                            int32x4_t blHi = vshrq_n_s32(
                                    vmull_high_s16(b0v, lscV), 8);

                            int16x8_t rl = vcombine_s16(vmovn_s32(rlLo), vmovn_s32(rlHi));
                            int16x8_t gl = vcombine_s16(vmovn_s32(glLo), vmovn_s32(glHi));
                            int16x8_t bl = vcombine_s16(vmovn_s32(blLo), vmovn_s32(blHi));
                            int16x8_t maxRaw = vmaxq_s16(rl, vmaxq_s16(gl, bl));

                            // Keep WB-scaled channels UNCLAMPED before filmic highlight compression
                            // so R/B WB gains never hard-clip ahead of G and cause magenta fringes.
                            int16x8_t rw = vmaxq_s16(
                                    vcombine_s16(vmovn_s32(vshrq_n_s32(vmulq_s32(rlLo, vRG), 8)),
                                                 vmovn_s32(vshrq_n_s32(vmulq_s32(rlHi, vRG), 8))),
                                    vZero16);
                            int16x8_t gw = vmaxq_s16(gl, vZero16);
                            int16x8_t bw = vmaxq_s16(
                                    vcombine_s16(vmovn_s32(vshrq_n_s32(vmulq_s32(blLo, vBG), 8)),
                                                 vmovn_s32(vshrq_n_s32(vmulq_s32(blHi, vBG), 8))),
                                    vZero16);

                            int16x8_t maxWb = vmaxq_s16(rw, vmaxq_s16(gw, bw));
                            if (vmaxvq_s16(maxWb) > 640 || vmaxvq_s16(maxRaw) > 840) {
                                int16_t rA[8], gA[8], bA[8], mrA[8];
                                vst1q_s16(rA, rw);
                                vst1q_s16(gA, gw);
                                vst1q_s16(bA, bw);
                                vst1q_s16(mrA, maxRaw);
                                for (int k = 0; k < 8; k++) {
                                    int rk = rA[k], gk = gA[k], bk = bA[k];
                                    int mw = std::max(rk, std::max(gk, bk));
                                    if (mw > 640) {
                                        int over = mw - 640;
                                        int target = 640 + (319 * over) / (over + 319);
                                        rk = (rk * target) / mw;
                                        gk = (gk * target) / mw;
                                        bk = (bk * target) / mw;
                                    }
                                    if (mrA[k] > 840) {
                                        int a = std::min(128, ((mrA[k] - 840) * 128) / 119);
                                        int hi = std::max(rk, std::max(gk, bk));
                                        rk += ((hi - rk) * a) >> 7;
                                        gk += ((hi - gk) * a) >> 7;
                                        bk += ((hi - bk) * a) >> 7;
                                    }
                                    rA[k] = static_cast<int16_t>(clamp959(rk));
                                    gA[k] = static_cast<int16_t>(clamp959(gk));
                                    bA[k] = static_cast<int16_t>(clamp959(bk));
                                }
                                rw = vld1q_s16(rA);
                                gw = vld1q_s16(gA);
                                bw = vld1q_s16(bA);
                            } else {
                                rw = vminq_s16(rw, v959);
                                gw = vminq_s16(gw, v959);
                                bw = vminq_s16(bw, v959);
                            }

                            auto ccmRow = [&](int c0, int c1, int c2) -> int16x8_t {
                                int32x4_t lo = vmulq_n_s32(vmovl_s16(vget_low_s16(rw)), c0);
                                lo = vmlaq_n_s32(lo, vmovl_s16(vget_low_s16(gw)), c1);
                                lo = vmlaq_n_s32(lo, vmovl_s16(vget_low_s16(bw)), c2);
                                int32x4_t hi = vmulq_n_s32(vmovl_high_s16(rw), c0);
                                hi = vmlaq_n_s32(hi, vmovl_high_s16(gw), c1);
                                hi = vmlaq_n_s32(hi, vmovl_high_s16(bw), c2);
                                return clamp10v(vcombine_s16(vmovn_s32(vshrq_n_s32(lo, 8)),
                                                             vmovn_s32(vshrq_n_s32(hi, 8))));
                            };
                            int16_t crA[8], cgA[8], cbA[8];
                            vst1q_s16(crA, ccmRow(ccm[0], ccm[1], ccm[2]));
                            vst1q_s16(cgA, ccmRow(ccm[3], ccm[4], ccm[5]));
                            vst1q_s16(cbA, ccmRow(ccm[6], ccm[7], ccm[8]));
                            for (int k = 0; k < 8; k++) {
                                outR[k] = gammaLut[crA[k]];
                                outG[k] = gammaLut[cgA[k]];
                                outB[k] = gammaLut[cbA[k]];
                            }
                        };

                        for (; x + 16 <= srcW - 2; x += 16) {
                            uint16x8x2_t r0C = vld2q_u16(p0 + x);
                            uint16x8x2_t r0L = vld2q_u16(p0 + x - 2);
                            uint16x8x2_t r0R = vld2q_u16(p0 + x + 2);
                            uint16x8x2_t rM1 = vld2q_u16(pM1 + x);
                            uint16x8x2_t rP1 = vld2q_u16(pP1 + x);
                            uint16x8x2_t rM1L = vld2q_u16(pM1 + x - 2);
                            uint16x8x2_t rM1R = vld2q_u16(pM1 + x + 2);
                            uint16x8x2_t rP1L = vld2q_u16(pP1 + x - 2);
                            uint16x8x2_t rP1R = vld2q_u16(pP1 + x + 2);
                            uint16x8x2_t rM2 = vld2q_u16(pM2 + x);
                            uint16x8x2_t rP2 = vld2q_u16(pP2 + x);

                            int16x8_t eC = vreinterpretq_s16_u16(r0C.val[0]);
                            int16x8_t oC = vreinterpretq_s16_u16(r0C.val[1]);
                            int16x8_t eL2 = vreinterpretq_s16_u16(r0L.val[0]);
                            int16x8_t oL2 = vreinterpretq_s16_u16(r0L.val[1]);
                            int16x8_t eR2 = vreinterpretq_s16_u16(r0R.val[0]);
                            int16x8_t oR2 = vreinterpretq_s16_u16(r0R.val[1]);
                            int16x8_t eM2 = vreinterpretq_s16_u16(rM2.val[0]);
                            int16x8_t oM2 = vreinterpretq_s16_u16(rM2.val[1]);
                            int16x8_t eP2 = vreinterpretq_s16_u16(rP2.val[0]);
                            int16x8_t oP2 = vreinterpretq_s16_u16(rP2.val[1]);
                            int16x8_t eM1 = vreinterpretq_s16_u16(rM1.val[0]);
                            int16x8_t oM1 = vreinterpretq_s16_u16(rM1.val[1]);
                            int16x8_t eP1 = vreinterpretq_s16_u16(rP1.val[0]);
                            int16x8_t oP1 = vreinterpretq_s16_u16(rP1.val[1]);

                            // Clean center pixels (even = x+2k, odd = x+2k+1)
                            int16x8_t eClean = clean8(eC, eL2, eR2, eM2, eP2);
                            int16x8_t oClean = clean8(oC, oL2, oR2, oM2, oP2);

                            // Shifted immediate left/right neighbors:
                            // For even pos (x+2k): left = p0[x+2k-1] = oL2, right = p0[x+2k+1] = oC
                            // For odd  pos (x+2k+1): left = p0[x+2k] = eC, right = p0[x+2k+2] = eR2
                            int16x8_t eR, eG, eB, oR, oG, oB;
                            auto solveRB = [&](int16x8_t c, int16x8_t cL2, int16x8_t cR2,
                                               int16x8_t cU2, int16x8_t cD2, int16x8_t gL,
                                               int16x8_t gR, int16x8_t gU, int16x8_t gD,
                                               int16x8_t dUL, int16x8_t dUR, int16x8_t dDL,
                                               int16x8_t dDR, int16x8_t& outG,
                                               int16x8_t& outDiag) {
                                int16x8_t lapH = vsubq_s16(vsubq_s16(vshlq_n_s16(c, 1), cL2), cR2);
                                int16x8_t lapV = vsubq_s16(vsubq_s16(vshlq_n_s16(c, 1), cU2), cD2);
                                int16x8_t dh = vaddq_s16(vshlq_n_s16(vabdq_s16(gL, gR), 1),
                                                         vabsq_s16(lapH));
                                int16x8_t dv = vaddq_s16(vshlq_n_s16(vabdq_s16(gU, gD), 1),
                                                         vabsq_s16(lapV));
                                int16x8_t gH = vaddq_s16(
                                        vrhaddq_s16(gL, gR),
                                        clamp48v(vshrq_n_s16(vaddq_s16(lapH, vdupq_n_s16(2)), 2)));
                                int16x8_t gV = vaddq_s16(
                                        vrhaddq_s16(gU, gD),
                                        clamp48v(vshrq_n_s16(vaddq_s16(lapV, vdupq_n_s16(2)), 2)));
                                int16x8_t gSum4 = vaddq_s16(vaddq_s16(gL, gR), vaddq_s16(gU, gD));
                                int16x8_t gB = vaddq_s16(
                                        vshrq_n_s16(vaddq_s16(gSum4, vdupq_n_s16(2)), 2),
                                        clamp48v(vshrq_n_s16(
                                                vaddq_s16(vaddq_s16(lapH, lapV), vdupq_n_s16(4)),
                                                3)));
                                uint16x8_t mH = vcltq_s16(vshlq_n_s16(dh, 2),
                                                          vaddq_s16(vshlq_n_s16(dv, 1), dv));
                                uint16x8_t mV = vcltq_s16(vshlq_n_s16(dv, 2),
                                                          vaddq_s16(vshlq_n_s16(dh, 1), dh));
                                int16x8_t g = clamp10v(vbslq_s16(mH, gH, vbslq_s16(mV, gV, gB)));
                                int16x8_t dSum =
                                        vaddq_s16(vaddq_s16(dUL, dUR), vaddq_s16(dDL, dDR));
                                int16x8_t lapG = vsubq_s16(vshlq_n_s16(g, 2), gSum4);
                                int16x8_t lapG3 = vaddq_s16(vshlq_n_s16(lapG, 1), lapG);
                                outG = g;
                                outDiag = clamp10v(vaddq_s16(
                                        vshrq_n_s16(vaddq_s16(dSum, vdupq_n_s16(2)), 2),
                                        clamp48v(vshrq_n_s16(lapG3, 3))));
                            };
                            auto solveG = [&](int16x8_t c, int16x8_t cL2, int16x8_t cR2,
                                              int16x8_t cU2, int16x8_t cD2, int16x8_t hL,
                                              int16x8_t hR, int16x8_t vU, int16x8_t vD,
                                              int16x8_t& outH, int16x8_t& outV) {
                                int16x8_t lapH = vsubq_s16(vsubq_s16(vshlq_n_s16(c, 1), cL2), cR2);
                                int16x8_t lapV = vsubq_s16(vsubq_s16(vshlq_n_s16(c, 1), cU2), cD2);
                                outH = clamp10v(vaddq_s16(
                                        vrhaddq_s16(hL, hR),
                                        clamp48v(vshrq_n_s16(vaddq_s16(lapH, vdupq_n_s16(2)), 2))));
                                outV = clamp10v(vaddq_s16(
                                        vrhaddq_s16(vU, vD),
                                        clamp48v(vshrq_n_s16(vaddq_s16(lapV, vdupq_n_s16(2)), 2))));
                            };

                            if (isEvenRow) {
                                // Even pos = R, Odd pos = Gr
                                int16x8_t dUL = vreinterpretq_s16_u16(rM1L.val[1]);
                                int16x8_t dUR = oM1;
                                int16x8_t dDL = vreinterpretq_s16_u16(rP1L.val[1]);
                                int16x8_t dDR = oP1;
                                eR = eClean;
                                solveRB(eClean, eL2, eR2, eM2, eP2, oL2, oC, eM1, eP1, dUL, dUR,
                                        dDL, dDR, eG, eB);
                                oG = oClean;
                                solveG(oClean, oL2, oR2, oM2, oP2, eC, eR2, oM1, oP1, oR, oB);
                            } else {
                                // Even pos = Gb, Odd pos = B
                                int16x8_t dUL = eM1;
                                int16x8_t dUR = vreinterpretq_s16_u16(rM1R.val[0]);
                                int16x8_t dDL = eP1;
                                int16x8_t dDR = vreinterpretq_s16_u16(rP1R.val[0]);
                                eG = eClean;
                                solveG(eClean, eL2, eR2, eM2, eP2, oL2, oC, eM1, eP1, eB, eR);
                                oB = oClean;
                                solveRB(oClean, oL2, oR2, oM2, oP2, eC, eR2, oM1, oP1, dUL, dUR,
                                        dDL, dDR, oG, oR);
                            }

                            int16_t lscE[8], lscO[8];
                            for (int k = 0; k < 8; k++) {
                                lscE[k] = static_cast<int16_t>(lscLut[rowR2 + colR2[x + k * 2]]);
                                lscO[k] = static_cast<int16_t>(
                                        lscLut[rowR2 + colR2[x + k * 2 + 1]]);
                            }
                            uint8_t er8[8], eg8[8], eb8[8], or8[8], og8[8], ob8[8];
                            proc8(eR, eG, eB, lscE, er8, eg8, eb8);
                            proc8(oR, oG, oB, lscO, or8, og8, ob8);

                            // Interleave even + odd into 16 RGB triplets via vst3q_u8.
                            uint8x16x3_t rgb16;
                            rgb16.val[0] = vzip1q_u8(vcombine_u8(vld1_u8(er8), vdup_n_u8(0)),
                                                     vcombine_u8(vld1_u8(or8), vdup_n_u8(0)));
                            rgb16.val[1] = vzip1q_u8(vcombine_u8(vld1_u8(eg8), vdup_n_u8(0)),
                                                     vcombine_u8(vld1_u8(og8), vdup_n_u8(0)));
                            rgb16.val[2] = vzip1q_u8(vcombine_u8(vld1_u8(eb8), vdup_n_u8(0)),
                                                     vcombine_u8(vld1_u8(ob8), vdup_n_u8(0)));
                            vst3q_u8(out + x * 3, rgb16);
                        }
#endif
                        if (isEvenRow) {
                            for (; x + 1 < srcW - 2; x += 2) {
                                demosaicRB(x, true, x, out + x * 3);
                                demosaicG(x + 1, true, x + 1, out + (x + 1) * 3);
                            }
                        } else {
                            for (; x + 1 < srcW - 2; x += 2) {
                                demosaicG(x, false, x, out + x * 3);
                                demosaicRB(x + 1, false, x + 1, out + (x + 1) * 3);
                            }
                        }
                        for (int tx = srcW - 2; tx < dstW; tx++) {
                            const int sx = srcXMap[tx];
                            if (isEvenRow) {
                                if ((sx & 1) == 0) demosaicRB(sx, true, tx, out + tx * 3);
                                else demosaicG(sx, true, tx, out + tx * 3);
                            } else {
                                if ((sx & 1) == 0) demosaicG(sx, false, tx, out + tx * 3);
                                else demosaicRB(sx, false, tx, out + tx * 3);
                            }
                        }
                    } else {
                        for (int x = 0; x < dstW; x++) {
                            const int sx = srcXMap[x];
                            if (isEvenRow) {
                                if ((sx & 1) == 0) demosaicRB(sx, true, x, out + x * 3);
                                else demosaicG(sx, true, x, out + x * 3);
                            } else {
                                if ((sx & 1) == 0) demosaicG(sx, false, x, out + x * 3);
                                else demosaicRB(sx, false, x, out + x * 3);
                            }
                        }
                    }
                    const size_t yOff = static_cast<size_t>(k + 1) * dstW;
                    rgbRowToYuvCoCg(out, yStrip.data() + yOff, uStrip.data() + yOff,
                                    vStrip.data() + yOff, dstW);
                }
                for (int k = 0; k < cnt; k++) {
                    const size_t up = static_cast<size_t>(k) * dstW;
                    const size_t mid = static_cast<size_t>(k + 1) * dstW;
                    const size_t dn = static_cast<size_t>(k + 2) * dstW;
                    enhanceYuvRowFast(yStrip.data() + up, uStrip.data() + up, vStrip.data() + up,
                                      yStrip.data() + mid, uStrip.data() + mid, vStrip.data() + mid,
                                      yStrip.data() + dn, uStrip.data() + dn, vStrip.data() + dn,
                                      rawStrip.data() + mid * 3,
                                      filtStrip.data() + static_cast<size_t>(k) * dstW * 3, dstW,
                                      chromaLumaThr, lumaCore, sharpGain);
                }
                flushStrip(filtStrip.data(), y0, cnt);
            }
        });
    }
    const int64_t tDemosaicDone = bootTimeNs();
    size_t outBytes = compressRgbToJpeg(rgb.data(), encW, encH, quality, capExpNs, capIso, dst,
                                        maxDstBytes);
    const int64_t tJpegDone = bootTimeNs();
    LOG(INFO) << "renderToJpeg " << dstW << "x" << dstH
              << ": demosaic+enhance=" << ((tDemosaicDone - tRender0) / 1000000LL)
              << " ms, jpeg=" << ((tJpegDone - tDemosaicDone) / 1000000LL) << " ms";
    return outBytes;
}

}  // namespace aidl::android::hardware::camera::provider::implementation
