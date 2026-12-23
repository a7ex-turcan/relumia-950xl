/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "cityman-camera"

#include "Imx230Camera.h"

#include <android-base/logging.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <jpeglib.h>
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
#include <cmath>
#include <cstdio>
#include <cstring>
#include <utility>

namespace aidl::android::hardware::camera::provider::implementation {

namespace {

constexpr uint32_t kMediaBusFmtSrggb12 = 0x3012;
constexpr uint32_t kCtrlExposure = 0x00980911;
constexpr uint32_t kCtrlAnalogueGain = 0x009e0903;
constexpr uint32_t kCtrlLinkFreq = 0x009f0901;
constexpr uint32_t kCtrlTestPattern = 0x009f0903;
constexpr uint32_t kCtrlDigitalGain = 0x009f0905;
constexpr uint32_t kCtrlFocusAbsolute = 0x009a090a;
constexpr uint32_t kCtrlImageStab = 0x009a0916;
constexpr int kBlackLevel = 64;

// Exact Lumia 950 XL D65 Camera(WB) -> linear sRGB 3x3 CCM (Q8, row sum = 256),
// derived from Microsoft 0AEACA05.dcc ISP_DNG ColorMatrix2 (D65 Daylight).
constexpr int kCcmRR = 468, kCcmRG = -147, kCcmRB = -65;
constexpr int kCcmGR = -57, kCcmGG = 412, kCcmGB = -99;
constexpr int kCcmBR = -13, kCcmBG = -147, kCcmBB = 416;

// Wide 6-step coarse sweep covering true infinity/hyperfocal (~190..265) through close macro (~670).
constexpr int kCoarseSweep[] = {190, 265, 345, 435, 540, 670};
constexpr int kCoarseCount = sizeof(kCoarseSweep) / sizeof(kCoarseSweep[0]);
constexpr int kFineStepDac = 28;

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
                        uint32_t h, uint32_t* outW = nullptr, uint32_t* outH = nullptr) {
    int fd = open(path.c_str(), O_RDWR);
    if (fd < 0) {
        PLOG(ERROR) << "open " << path;
        return false;
    }
    struct v4l2_subdev_selection sel {};
    sel.which = V4L2_SUBDEV_FORMAT_ACTIVE;
    sel.pad = pad;
    sel.target = target;
    sel.r.left = 0;
    sel.r.top = 0;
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

inline void processRgb(int r, int g, int b, int rGainQ8, int bGainQ8, int lscQ8,
                       const uint8_t* gammaLut, uint8_t& outR, uint8_t& outG, uint8_t& outB) {
    int rl = r > kBlackLevel ? (((r - kBlackLevel) * lscQ8) >> 8) : 0;
    int gl = g > kBlackLevel ? (((g - kBlackLevel) * lscQ8) >> 8) : 0;
    int bl = b > kBlackLevel ? (((b - kBlackLevel) * lscQ8) >> 8) : 0;
    const int maxRaw = std::max(rl, std::max(gl, bl));

    int rw = clamp959((rl * rGainQ8) >> 8);
    int gw = clamp959(gl);
    int bw = clamp959((bl * bGainQ8) >> 8);

    // Smooth highlight roll-off across 831..959 so clipped lamps/windows render pure white
    // instead of turning neon magenta when green clips ahead of red/blue.
    if (maxRaw > 831) {
        const int alpha = std::min(128, maxRaw - 831);
        const int maxWb = std::max(rw, std::max(gw, bw));
        rw += ((maxWb - rw) * alpha) >> 7;
        gw += ((maxWb - gw) * alpha) >> 7;
        bw += ((maxWb - bw) * alpha) >> 7;
    }

    const int cr = (kCcmRR * rw + kCcmRG * gw + kCcmRB * bw) >> 8;
    const int cg = (kCcmGR * rw + kCcmGG * gw + kCcmGB * bw) >> 8;
    const int cb = (kCcmBR * rw + kCcmBG * gw + kCcmBB * bw) >> 8;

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

// Reversible 3x3 bilateral chroma noise reduction + cored luma unsharp mask on a 3-row RGB window.
// Uses exact integer G-anchored YUV: Y = (R + 2G + B) >> 2, U = R - G, V = B - G,
// inverse: G = Y - ((U + V) >> 2), R = G + U, B = G + V.
inline void enhanceRgbRow(const uint8_t* rowUp, const uint8_t* rowMid, const uint8_t* rowDn,
                          uint8_t* dstRow, int width, int chromaLumaThr, int lumaCore,
                          int sharpGain) {
    if (width < 3) {
        memcpy(dstRow, rowMid, static_cast<size_t>(width) * 3);
        return;
    }
    dstRow[0] = rowMid[0];
    dstRow[1] = rowMid[1];
    dstRow[2] = rowMid[2];

    const uint8_t* rows[3] = {rowUp, rowMid, rowDn};
    static constexpr int kWeights[3][3] = {{1, 2, 1}, {2, 4, 2}, {1, 2, 1}};

    for (int x = 1; x < width - 1; x++) {
        const uint8_t* cPx = rowMid + x * 3;
        const int r0 = cPx[0], g0 = cPx[1], b0 = cPx[2];
        const int y0 = (r0 + (g0 << 1) + b0) >> 2;

        int sumY = 0;
        int sumU = 0, sumV = 0, wChroma = 0;
        for (int dy = 0; dy < 3; dy++) {
            const uint8_t* rPtr = rows[dy] + (x - 1) * 3;
            for (int dx = 0; dx < 3; dx++, rPtr += 3) {
                const int w = kWeights[dy][dx];
                const int rn = rPtr[0], gn = rPtr[1], bn = rPtr[2];
                const int yn = (rn + (gn << 1) + bn) >> 2;
                sumY += yn * w;
                if (std::abs(yn - y0) <= chromaLumaThr) {
                    sumU += (rn - gn) * w;
                    sumV += (bn - gn) * w;
                    wChroma += w;
                }
            }
        }

        const int yBlur = (sumY + 8) >> 4;
        const int uOut = (sumU + (wChroma >> 1)) / wChroma;
        const int vOut = (sumV + (wChroma >> 1)) / wChroma;

        const int diff = y0 - yBlur;
        const int adiff = std::abs(diff);
        int yOut;
        if (adiff <= lumaCore) {
            // Smooth fine sensor shot noise in flat regions.
            yOut = y0 - (diff >> 1);
        } else {
            const int boost = ((adiff - lumaCore) * sharpGain) >> 4;
            yOut = y0 + (diff > 0 ? boost : -boost);
        }

        const int gOut = yOut - ((uOut + vOut) >> 2);
        uint8_t* dPx = dstRow + x * 3;
        dPx[0] = clampU8(gOut + uOut);
        dPx[1] = clampU8(gOut);
        dPx[2] = clampU8(gOut + vOut);
    }

    const int last = (width - 1) * 3;
    dstRow[last + 0] = rowMid[last + 0];
    dstRow[last + 1] = rowMid[last + 1];
    dstRow[last + 2] = rowMid[last + 2];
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

}  // namespace

Imx230Camera::Imx230Camera() {
    initLuts();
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
        // Standard sRGB OETF followed by a subtle photographic S-curve (clean shadow separation,
        // natural midtones, smooth highlight shoulder).
        float y = (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
        float sc = y * y * (3.0f - 2.0f * y);
        y = 0.82f * y + 0.18f * sc;
        mGammaLut[i] = clampU8(static_cast<int>(y * 255.0f + 0.5f));
    }
    // Gentle radial Lens Shading Correction (Q8: 1.00x at center -> 1.30x at far corners)
    // compensating natural cos^4 falloff of the wide-angle f/1.9 Carl Zeiss optics.
    for (int i = 0; i <= 64; i++) {
        float r2 = static_cast<float>(i) / 64.0f;
        mLscLut[i] = static_cast<uint16_t>((1.0f + 0.30f * r2) * 256.0f + 0.5f);
    }
}

bool Imx230Camera::discoverTopology() {
    int mfd = open("/dev/media0", O_RDWR);
    if (mfd < 0) {
        PLOG(ERROR) << "open /dev/media0";
        return false;
    }

    mEntPhy = mEntCsid = mEntIspif = mEntVfe = 0;
    mDevPhy.clear();
    mDevCsid.clear();
    mDevIspif.clear();
    mDevVfe.clear();
    mDevVideo.clear();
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
            mEntVfe = ent.id;
            mDevVfe = dn;
        } else if (name == "msm_vfe0_video0") {
            mDevVideo = dn;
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

    if (!mEntPhy || !mEntCsid || !mEntIspif || !mEntVfe || mDevVideo.empty() || mDevScaler.empty() ||
        mDevPixelArray.empty()) {
        LOG(ERROR) << "incomplete CAMSS/IMX230 topology on /dev/media0";
        close(mfd);
        return false;
    }

    bool ok = setupLink(mfd, mEntPhy, 1, mEntCsid, 0, true) &&
              setupLink(mfd, mEntCsid, 1, mEntIspif, 0, true) &&
              setupLink(mfd, mEntIspif, 1, mEntVfe, 0, true);
    close(mfd);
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

bool Imx230Camera::configureAndStartStream(int w, int h, int numBufs) {
    uint32_t binW = 0, binH = 0, outW = 0, outH = 0;
    if (!mDevBinner.empty()) {
        setSubdevFmt(mDevBinner, 0, kFullW, kFullH, kMediaBusFmtSrggb12);
        setSubdevSelection(mDevBinner, 0, V4L2_SEL_TGT_COMPOSE, w, h, &binW, &binH);
        setSubdevFmt(mDevBinner, 1, w, h, kMediaBusFmtSrggb12);
        LOG(INFO) << "IMX230 binner compose: " << binW << "x" << binH;
    }

    if (!setSubdevFmt(mDevScaler, 1, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevScaler, 0, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevScaler, 1, w, h, kMediaBusFmtSrggb12, &outW, &outH) ||
        !setSubdevFmt(mDevPhy, 0, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevCsid, 0, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevIspif, 0, w, h, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(mDevVfe, 0, w, h, kMediaBusFmtSrggb12)) {
        return false;
    }
    LOG(INFO) << "IMX230 scaler active output: " << outW << "x" << outH;

    // Use 600 MHz DDR (menu[8]) now that CAMSS clocks CSID0 at 266.67 MHz and VFE0 at 400 MHz:
    // streams 2x2 binned 2672x2008 at a full 31.71 fps (15.058 us/line) and native 5344x4016
    // 20 MP stills cleanly without link renegotiation.
    if (!setCtrlPath(mDevScaler, kCtrlLinkFreq, 8) && !setCtrlPath(mDevScaler, kCtrlLinkFreq, 3) &&
        !setCtrlPath(mDevScaler, kCtrlLinkFreq, 1)) {
        setCtrlPath(mDevScaler, kCtrlLinkFreq, 0);
    }

    if (mPixelArrayFd < 0) {
        mPixelArrayFd = open(mDevPixelArray.c_str(), O_RDWR);
        if (mPixelArrayFd < 0) {
            PLOG(ERROR) << "open " << mDevPixelArray;
            return false;
        }
    }
    mStreamW = w;
    mStreamH = h;
    mMaxExposure = queryMaxExposure();
    mExposure = std::min(mExposure, mMaxExposure);
    setCtrlFd(mPixelArrayFd, kCtrlTestPattern, 0);
    applyExposureAndGain();

    mVideoFd = open(mDevVideo.c_str(), O_RDWR | O_NONBLOCK);
    if (mVideoFd < 0) {
        PLOG(ERROR) << "open " << mDevVideo;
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
        PLOG(ERROR) << "VIDIOC_S_FMT";
        stopStreamOnly();
        return false;
    }

    struct v4l2_requestbuffers req {};
    req.count = static_cast<uint32_t>(std::clamp(numBufs, 2, kNumBufs));
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(mVideoFd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        PLOG(ERROR) << "VIDIOC_REQBUFS";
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
            PLOG(ERROR) << "VIDIOC_QUERYBUF";
            stopStreamOnly();
            return false;
        }
        mBufs[i].len = pl.length;
        mBufs[i].ptr =
                mmap(nullptr, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, mVideoFd, pl.m.mem_offset);
        if (mBufs[i].ptr == MAP_FAILED) {
            mBufs[i].ptr = nullptr;
            PLOG(ERROR) << "mmap";
            stopStreamOnly();
            return false;
        }
        if (xioctl(mVideoFd, VIDIOC_QBUF, &b) < 0) {
            PLOG(ERROR) << "VIDIOC_QBUF";
            stopStreamOnly();
            return false;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(mVideoFd, VIDIOC_STREAMON, &type) < 0) {
        PLOG(ERROR) << "VIDIOC_STREAMON";
        stopStreamOnly();
        return false;
    }

    mStreaming = true;
    LOG(INFO) << "IMX230 streaming started (" << w << "x" << h << " pRCC, maxExp=" << mMaxExposure
              << ")";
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
    mRGain = 1.58f;
    mBGain = 1.48f;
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
    mCafCooldown = 0;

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

    if (!configureAndStartStream(kRawW, kRawH, kNumBufs)) {
        stop();
        return false;
    }
    return true;
}

void Imx230Camera::stop() {
    stopStreamOnly();
    if (mPixelArrayFd >= 0) {
        close(mPixelArrayFd);
        mPixelArrayFd = -1;
    }
    if (mLensFd >= 0) {
        setLensOis(false);
        close(mLensFd);
        mLensFd = -1;
    }
}

bool Imx230Camera::captureFullResFrame(std::vector<uint8_t>& outRaw) {
    if (!mStreaming) return false;
    LOG(INFO) << "switching IMX230 to native 20 MP (" << kFullW << "x" << kFullH << ") for still";
    stopStreamOnly();

    // Save preview AE state and convert exact real integration time from 2x2 binned preview
    // (15.058 us/line at 600 MHz DDR, vt_pix_clk=400 MHz) to 1x1 native 20 MP (30.603 us/line at
    // 600 MHz DDR, vt_pix_clk=200 MHz), while trading digital/high-ISO gain into OIS-stabilized
    // integration time (up to ~65 ms) for low-noise 20 MP PureView stills.
    const int savedExp = mExposure;
    const int savedGain = mGain;
    const int savedDg = mDigitalGain;
    const float curAg = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(savedGain));
    const float curDg = static_cast<float>(savedDg) / 256.0f;
    const float prevExpUs = static_cast<float>(savedExp) * 15.058f;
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
    if (configureAndStartStream(kFullW, kFullH, 2)) {
        mStillExposureNs = exposureNs();
        mStillIso = iso();
        const uint8_t* raw = nullptr;
        size_t bytes = 0;
        int64_t ts = 0;
        // Discard frame 0 so exposure & readout are fully settled in 1x1 native mode,
        // then grab frame 1 as the clean full-resolution 20 MP capture.
        int skipIdx = acquireFrame(&raw, &bytes, &ts, 2000);
        if (skipIdx >= 0) {
            releaseFrame(skipIdx);
        }
        int idx = acquireFrame(&raw, &bytes, &ts, 3000);
        if (idx >= 0 && raw && bytes >= static_cast<size_t>((kFullW * 3) / 2) * kFullH) {
            outRaw.assign(raw, raw + bytes);
            releaseFrame(idx);
            ok = true;
            LOG(INFO) << "captured native 20 MP RAW12P frame (" << bytes
                      << " B, exp=" << mExposure << ", iso=" << mStillIso << ", af=" << mFocusDac
                      << ")";
        } else if (idx >= 0) {
            releaseFrame(idx);
        }
        stopStreamOnly();
    }

    mExposure = savedExp;
    mGain = savedGain;
    mDigitalGain = savedDg;
    if (!configureAndStartStream(kRawW, kRawH, kNumBufs)) {
        LOG(ERROR) << "failed to restore 2x2 binned stream after 20 MP capture";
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

    if (mStreamW == kRawW && ++mFpsWindowFrames >= 60) {
        double dt = static_cast<double>(now - mFpsWindowStartNs) * 1e-9;
        if (dt > 0.0) {
            double ispMs = mIspSamples > 0 ? (static_cast<double>(mIspAccumNs) / mIspSamples) * 1e-6
                                           : 0.0;
            LOG(INFO) << "IMX230 rate: " << (mFpsWindowFrames / dt) << " fps, isp=" << ispMs
                      << " ms (exp=" << mExposure << "/" << mMaxExposure << ", iso=" << iso()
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
    if (setCtrlFd(mLensFd, kCtrlImageStab, enable ? 1 : 0)) {
        mOisEnabled = enable;
    }
}

int64_t Imx230Camera::exposureNs() const {
    // At 600 MHz DDR (menu[8]): 2x2 binned 2672x2008 runs at 400 MHz vt_pix_clk (15.058 us/line),
    // while 1x1 native 5344x4016 runs at 200 MHz vt_pix_clk (30.603 us/line).
    const int64_t lineNs = (mStreamW > kRawW) ? 30603LL : 15058LL;
    return static_cast<int64_t>(mExposure) * lineNs;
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

uint64_t Imx230Camera::computeSharpness(const uint8_t* raw, int bpl,
                                        const MeteringRegion& afRegion) const {
    int qx0 = (kQuadW * 5) / 16, qx1 = (kQuadW * 11) / 16;
    int qy0 = (kQuadH * 5) / 16, qy1 = (kQuadH * 11) / 16;
    if (afRegion.weight > 0 && afRegion.x1 > afRegion.x0 && afRegion.y1 > afRegion.y0) {
        qx0 = std::clamp((afRegion.x0 * kQuadW) / kFullW, 2, kQuadW - 4);
        qx1 = std::clamp((afRegion.x1 * kQuadW) / kFullW, qx0 + 2, kQuadW - 2);
        qy0 = std::clamp((afRegion.y0 * kQuadH) / kFullH, 2, kQuadH - 4);
        qy1 = std::clamp((afRegion.y1 * kQuadH) / kFullH, qy0 + 2, kQuadH - 2);
    }

    // Noise-thresholded & impulse-clamped 12-bit Gr+Gb Tenengrad sharpness metric:
    // subtracting the ISO-scaled shot-noise floor prevents flat noisy regions from diluting the
    // focus peak, while ignoring single-pixel |dx|,|dy| > 360 glitches prevents hot pixels or
    // specular glints from hijacking CDAF.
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

void Imx230Camera::update3A(const uint8_t* raw, size_t bytes, int32_t aeCompSteps, bool aeLock,
                            bool awbLock, uint8_t aePrecap, const MeteringRegion& aeRegion,
                            uint8_t afMode, uint8_t afTrigger, float focusDistanceDiopters,
                            const MeteringRegion& afRegion, bool oisOn, int32_t minFps) {
    const int bpl = (kRawW * 3) / 2;
    if (bytes < static_cast<size_t>(bpl) * kRawH) return;

    mFrameCount++;

    if (mLensFd >= 0 && oisOn != mOisEnabled) {
        setLensOis(oisOn);
    }

    // --- Fast 12-bit Contrast-Detection Autofocus (CDAF) on ROHM BU242xx ---
    // Wait until AE converges (or frame 14) before launching passive CAF so CDAF never sweeps
    // on an underexposed cold-start frame.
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
            if (afTrigger == ANDROID_CONTROL_AF_TRIGGER_CANCEL) {
                mAfPhase = AfPhase::Idle;
                mAfSettle = 0;
                mAfState = ANDROID_CONTROL_AF_STATE_INACTIVE;
                mLensMoving = false;
            } else if (afTrigger == ANDROID_CONTROL_AF_TRIGGER_START) {
                mAfPhase = AfPhase::CoarseSweep;
                mSweepStep = 0;
                mBestSharpness = 0;
                mWorstSharpness = UINT64_MAX;
                mBestDac = kFocusInf;
                mAfState = ANDROID_CONTROL_AF_STATE_ACTIVE_SCAN;
                mLensMoving = true;
                setLensFocus(kCoarseSweep[0]);
                mAfSettle = 1;
            } else if (mAfPhase == AfPhase::CoarseSweep) {
                if (mAfSettle > 0) {
                    mAfSettle--;
                } else {
                    uint64_t s = computeSharpness(raw, bpl, afRegion);
                    if (s < mWorstSharpness) mWorstSharpness = s;
                    // Require >2% gain to advance toward closer macro DACs so flat/low-detail
                    // scenes naturally favor hyperfocal/infinity instead of drifting to macro.
                    if (mBestSharpness == 0 || s * 100 > mBestSharpness * 102) {
                        mBestSharpness = s;
                        mBestDac = mFocusDac;
                    }
                    mSweepStep++;
                    if (mSweepStep < kCoarseCount) {
                        setLensFocus(kCoarseSweep[mSweepStep]);
                        mAfSettle = 1;
                    } else {
                        // If total contrast variation across the entire sweep is <15% or signal is
                        // too dark (<90), park at hyperfocal room focus (dac=265) so distant
                        // subjects stay crisp at f/1.9.
                        if (mBestSharpness < 90 ||
                            (mWorstSharpness < UINT64_MAX &&
                             mBestSharpness * 100 <
                                     std::max<uint64_t>(mWorstSharpness, 1ULL) * 115)) {
                            mBestDac = kFocusInf;
                        }
                        mFineCenterDac = mBestDac;
                        mAfPhase = AfPhase::FineSweep;
                        mSweepStep = 0;
                        mFineScores[0] = mFineScores[1] = mFineScores[2] = 0;
                        setLensFocus(std::clamp(mFineCenterDac - kFineStepDac, kFocusMin, kFocusMax));
                        mAfSettle = 1;
                    }
                }
            } else if (mAfPhase == AfPhase::FineSweep) {
                if (mAfSettle > 0) {
                    mAfSettle--;
                } else {
                    uint64_t s = computeSharpness(raw, bpl, afRegion);
                    if (mSweepStep < 3) mFineScores[mSweepStep] = s;
                    if (s > mBestSharpness) {
                        mBestSharpness = s;
                        mBestDac = mFocusDac;
                    }
                    mSweepStep++;
                    if (mSweepStep < 3) {
                        int nextDac = mFineCenterDac - kFineStepDac + mSweepStep * kFineStepDac;
                        setLensFocus(std::clamp(nextDac, kFocusMin, kFocusMax));
                        mAfSettle = 1;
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
                        mLockedSharpness = std::max<uint64_t>(mBestSharpness, 1ULL);
                        mAfPhase = AfPhase::Locked;
                        mLensMoving = false;
                        mCafCooldown = 50;
                        mAfState = (afMode == ANDROID_CONTROL_AF_MODE_AUTO)
                                           ? ANDROID_CONTROL_AF_STATE_FOCUSED_LOCKED
                                           : ANDROID_CONTROL_AF_STATE_PASSIVE_FOCUSED;
                        LOG(INFO) << "BU242xx CDAF locked: dac=" << finalDac
                                  << " (center=" << mFineCenterDac << ", scores=" << mFineScores[0]
                                  << "/" << mFineScores[1] << "/" << mFineScores[2] << ")";
                    }
                }
            } else if ((afMode == ANDROID_CONTROL_AF_MODE_CONTINUOUS_PICTURE ||
                        afMode == ANDROID_CONTROL_AF_MODE_CONTINUOUS_VIDEO)) {
                if (mCafCooldown > 0) {
                    mCafCooldown--;
                } else {
                    const bool aeReady =
                            (mAeState == ANDROID_CONTROL_AE_STATE_CONVERGED || mFrameCount >= 14);
                    if (aeReady && (mLockedSharpness == 0 || (mFrameCount % 30) == 0)) {
                        uint64_t s = computeSharpness(raw, bpl, afRegion);
                        if (mLockedSharpness == 0 ||
                            (s * 100 < mLockedSharpness * 58 && mLockedSharpness > 1200)) {
                            mAfPhase = AfPhase::CoarseSweep;
                            mSweepStep = 0;
                            mBestSharpness = 0;
                            mWorstSharpness = UINT64_MAX;
                            mBestDac = kFocusInf;
                            mAfState = ANDROID_CONTROL_AF_STATE_PASSIVE_SCAN;
                            mLensMoving = true;
                            setLensFocus(kCoarseSweep[0]);
                            mAfSettle = 1;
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

    // Hold AE steady during an active focus sweep so brightness changes don't disturb CDAF.
    if (mAfPhase == AfPhase::CoarseSweep || mAfPhase == AfPhase::FineSweep) return;

    // Run AE on EVERY frame while searching/precapture for <0.2 s convergence, and every 2nd
    // frame once converged.
    if (mAeState == ANDROID_CONTROL_AE_STATE_CONVERGED && (mFrameCount & 1) != 0) return;
    if (aeLock) {
        mAeState = ANDROID_CONTROL_AE_STATE_LOCKED;
    }
    if (aeLock && awbLock) return;

    // Center-weighted metering + neutral-weighted Gray-World AWB (excluding deep shadows and
    // near-clipped highlights so saturated lamps never skew white balance).
    uint64_t awbR = 0, awbG = 0, awbB = 0;
    uint64_t awbWeightSum = 0;
    uint64_t aeWeightedG = 0;
    uint64_t aeWeightSum = 0;
    for (int qy = kQuadH / 12; qy < (kQuadH * 11) / 12; qy += 16) {
        const bool midY = (qy >= kQuadH / 4 && qy <= (kQuadH * 3) / 4);
        for (int qx = kQuadW / 12; qx < (kQuadW * 11) / 12; qx += 16) {
            int r, g, b;
            readQuad(raw, bpl, qx, qy, r, g, b);
            int rl = std::max(0, r - kBlackLevel);
            int gl = std::max(0, g - kBlackLevel);
            int bl = std::max(0, b - kBlackLevel);
            const uint64_t w = (midY && qx >= kQuadW / 4 && qx <= (kQuadW * 3) / 4) ? 3ULL : 1ULL;
            aeWeightedG += static_cast<uint64_t>(gl) * w;
            aeWeightSum += w;
            if (gl > 32 && rl > 16 && bl > 16 && r < 890 && g < 890 && b < 890) {
                // Weight near-Planckian neutral patches (walls, paper, floors, skin) 4x higher
                // than vivid saturated objects so single-color objects don't pull AWB off neutral.
                const bool nearPlanck =
                        (rl * 100 >= gl * 38 && rl * 100 <= gl * 105 &&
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
            // Subtle 1.03x R warmth matching stock W10M office reference (meanRGB ~113,108,105),
            // with full indoor 2800K..6500K R*B gain range (up to 3.6) so 4000K LED office
            // lighting renders crisp neutral white instead of mint green.
            float sceneR = std::clamp((meanAG / meanR) * 1.03f, 1.05f, 2.45f);
            float sceneB = std::clamp(meanAG / meanB, 0.95f, 2.40f);
            float targetR = 0.94f * sceneR + 0.06f * 1.58f;
            float targetB = 0.94f * sceneB + 0.06f * 1.48f;
            float prod = targetR * targetB;
            if (prod < 1.35f) {
                float s = std::sqrt(1.35f / prod);
                targetR *= s;
                targetB *= s;
            } else if (prod > 3.60f) {
                float s = std::sqrt(3.60f / prod);
                targetR *= s;
                targetB *= s;
            }
            mRGain = mRGain * 0.72f + targetR * 0.28f;
            mBGain = mBGain * 0.72f + targetB * 0.28f;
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
                readQuad(raw, bpl, qx, qy, r, g, b);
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

    // At 600 MHz DDR (15.058 us/line), every exposure all the way up to mMaxExposure=2074 lines
    // (31.23 ms = 1/32 s!) streams at the full 31.71 fps sensor rate!
    (void)minFps;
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
        // Cap preview digital gain at 2.5x (ISO 2000) to avoid blowing up 10-bit quantization noise.
        newDg = std::clamp(rem, 1.0f, 2.5f);
    }

    mExposure = static_cast<int>(newExp + 0.5f);
    mGain = std::clamp(static_cast<int>(512.0f - 512.0f / newAg + 0.5f), 0, 448);
    mDigitalGain = std::clamp(static_cast<int>(newDg * 256.0f + 0.5f), 256, 640);
    applyExposureAndGain();
}

void Imx230Camera::renderToYCbCr(const uint8_t* raw, const android_ycbcr& dst, int dstW, int dstH,
                                 const CropRect& activeCrop) const {
    if (dstW <= 0 || dstH <= 0) return;
    const int64_t t0 = bootTimeNs();
    const int bpl = (kRawW * 3) / 2;

    // Map active-array digital zoom crop [0..kFullW, 0..kFullH] into quad space [0..kQuadW, 0..kQuadH].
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

    uint8_t* yBase = static_cast<uint8_t*>(dst.y);
    uint8_t* cbBase = static_cast<uint8_t*>(dst.cb);
    uint8_t* crBase = static_cast<uint8_t*>(dst.cr);
    const size_t yStride = dst.ystride;
    const size_t cStride = dst.cstride;
    const size_t cStep = dst.chroma_step;

    uint16_t stackQx[2048];
    uint8_t stackWx[2048];
    uint8_t stackColR2[2048];
    int16_t stackColLsc[2048];
    std::vector<uint16_t> heapQx;
    std::vector<uint8_t> heapWx;
    std::vector<uint8_t> heapColR2;
    std::vector<int16_t> heapColLsc;
    uint16_t* qxIdx = stackQx;
    uint8_t* wxArr = stackWx;
    uint8_t* colR2 = stackColR2;
    int16_t* colLsc = stackColLsc;
    if (dstW > 2048) {
        heapQx.resize(dstW);
        heapWx.resize(dstW);
        heapColR2.resize(dstW);
        heapColLsc.resize(dstW);
        qxIdx = heapQx.data();
        wxArr = heapWx.data();
        colR2 = heapColR2.data();
        colLsc = heapColLsc.data();
    }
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
        uint8_t cr2 = static_cast<uint8_t>(std::min<int64_t>(32, (dx * dx * 32) / qW2));
        colR2[x] = cr2;
        colLsc[x] = static_cast<int16_t>(lscLut[cr2]);
    }
    const int qxMin = qxIdx[0];
    const int qxEnd = std::min(kQuadW, static_cast<int>(qxIdx[dstW - 1]) + 2);
    const int qxSpan = std::max(2, qxEnd - qxMin);

    // Separable L1-cached pure-NEON viewfinder ISP:
    // 1) Unpacks each required source quad row at most ONCE via NEON vld3_u8 into L1 stack buffers.
    // 2) Runs 8-wide 16-bit NEON vertical interpolation across [qxMin..qxEnd).
    // 3) Runs 8-pixel-at-a-time pure-NEON LSC + AWB + highlight roll-off + D65 CCM + hardware
    //    FSQRT sRGB curve + Y + pairwise-averaged Cb/Cr with ZERO scalar gammaLut spills.
    parallelForRows(dstH, [&](int yStart, int yEnd) {
        uint16_t rRowA[kQuadW], gRowA[kQuadW], bRowA[kQuadW];
        uint16_t rRowB[kQuadW], gRowB[kQuadW], bRowB[kQuadW];
        uint16_t rVert[kQuadW], gVert[kQuadW], bVert[kQuadW];
        uint16_t* r0 = rRowA;
        uint16_t* g0 = gRowA;
        uint16_t* b0 = bRowA;
        uint16_t* r1 = rRowB;
        uint16_t* g1 = gRowB;
        uint16_t* b1 = bRowB;
        int cachedQy = -10;

#if defined(__aarch64__)
        const int32x4_t vZero = vdupq_n_s32(0);
        const int32x4_t vMax959 = vdupq_n_s32(959);
        const int32x4_t v831 = vdupq_n_s32(831);
        const int32x4_t vBlack = vdupq_n_s32(kBlackLevel);
        const int32x4_t vRGain = vdupq_n_s32(rGainQ8);
        const int32x4_t vBGain = vdupq_n_s32(bGainQ8);
        const int32x4_t v128 = vdupq_n_s32(128);
        const int32x4_t v32896 = vdupq_n_s32(128 * 256 + 128);
        const int32x4_t v255 = vdupq_n_s32(255);
#endif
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

            // Vertical interpolation pass across [qxMin .. qxEnd) in 8-wide 16-bit NEON.
            int q = qxMin;
#if defined(__aarch64__)
            for (; q + 8 <= qxEnd; q += 8) {
                uint16x8_t vr = vrshrq_n_u16(
                        vmlaq_n_u16(vmulq_n_u16(vld1q_u16(r0 + q), iwy), vld1q_u16(r1 + q), wy), 4);
                uint16x8_t vg = vrshrq_n_u16(
                        vmlaq_n_u16(vmulq_n_u16(vld1q_u16(g0 + q), iwy), vld1q_u16(g1 + q), wy), 4);
                uint16x8_t vb = vrshrq_n_u16(
                        vmlaq_n_u16(vmulq_n_u16(vld1q_u16(b0 + q), iwy), vld1q_u16(b1 + q), wy), 4);
                vst1q_u16(rVert + q, vr);
                vst1q_u16(gVert + q, vg);
                vst1q_u16(bVert + q, vb);
            }
#endif
            for (; q < qxEnd; q++) {
                rVert[q] = static_cast<uint16_t>((iwy * r0[q] + wy * r1[q] + 8) >> 4);
                gVert[q] = static_cast<uint16_t>((iwy * g0[q] + wy * g1[q] + 8) >> 4);
                bVert[q] = static_cast<uint16_t>((iwy * b0[q] + wy * b1[q] + 8) >> 4);
            }

            const int64_t dy = 2LL * qy - kQuadH;
            const int rowR2 = static_cast<int>(std::min<int64_t>(32, (dy * dy * 32) / qH2));
            const int16_t rowLscAdd = static_cast<int16_t>(lscLut[rowR2] - 256);
            uint8_t* yOut = yBase + y * yStride;
            const bool writeChroma = ((y & 1) == 0);
            uint8_t* cbOut = writeChroma ? (cbBase + (y >> 1) * cStride) : nullptr;
            uint8_t* crOut = writeChroma ? (crBase + (y >> 1) * cStride) : nullptr;

            int x = 0;
#if defined(__aarch64__)
            const bool horizLerp = (fitW < dstW);
            const int16x8_t vRowLscAdd = vdupq_n_s16(rowLscAdd);
            const float32x4_t vEps = vdupq_n_f32(1e-6f);
            auto srgbNeon = [&](int32x4_t c) -> int32x4_t {
                float32x4_t xf = vmulq_n_f32(vcvtq_f32_s32(c), 1.0f / 959.0f);
                // Pipelined 2-cycle FRSQRTE (9-bit mantissa -> <0.5/255 error) avoids Cortex-A53/A57
                // 32-cycle non-pipelined FSQRT stalls.
                float32x4_t sq = vmulq_f32(xf, vrsqrteq_f32(vmaxq_f32(xf, vEps)));
                float32x4_t gf = vsubq_f32(vmulq_n_f32(sq, 288.15f), vmulq_n_f32(xf, 33.15f));
                return vminq_s32(vmaxq_s32(vcvtnq_s32_f32(gf), vZero), v255);
            };
            auto ccmSrgbHalf = [&](int16x4_t hr, int16x4_t hg, int16x4_t hb, int16x4_t hl,
                                   int32x4_t& vOutR, int32x4_t& vOutG, int32x4_t& vOutB) {
                int32x4_t vLsc = vmovl_s16(hl);
                int32x4_t vr = vshrq_n_s32(
                        vmulq_s32(vmaxq_s32(vsubq_s32(vmovl_s16(hr), vBlack), vZero), vLsc), 8);
                int32x4_t vg = vshrq_n_s32(
                        vmulq_s32(vmaxq_s32(vsubq_s32(vmovl_s16(hg), vBlack), vZero), vLsc), 8);
                int32x4_t vb = vshrq_n_s32(
                        vmulq_s32(vmaxq_s32(vsubq_s32(vmovl_s16(hb), vBlack), vZero), vLsc), 8);

                int32x4_t maxRaw = vmaxq_s32(vr, vmaxq_s32(vg, vb));
                vr = vminq_s32(vshrq_n_s32(vmulq_s32(vr, vRGain), 8), vMax959);
                vg = vminq_s32(vg, vMax959);
                vb = vminq_s32(vshrq_n_s32(vmulq_s32(vb, vBGain), 8), vMax959);

                // Smooth highlight roll-off across 831..959 to pure neutral white.
                int32x4_t hiAlpha = vminq_s32(vmaxq_s32(vsubq_s32(maxRaw, v831), vZero), v128);
                int32x4_t maxWb = vmaxq_s32(vr, vmaxq_s32(vg, vb));
                vr = vaddq_s32(vr, vshrq_n_s32(vmulq_s32(vsubq_s32(maxWb, vr), hiAlpha), 7));
                vg = vaddq_s32(vg, vshrq_n_s32(vmulq_s32(vsubq_s32(maxWb, vg), hiAlpha), 7));
                vb = vaddq_s32(vb, vshrq_n_s32(vmulq_s32(vsubq_s32(maxWb, vb), hiAlpha), 7));

                int32x4_t cr = vminq_s32(
                        vmaxq_s32(vshrq_n_s32(vmlaq_n_s32(vmlaq_n_s32(vmulq_n_s32(vr, kCcmRR), vg,
                                                                      kCcmRG),
                                                          vb, kCcmRB),
                                              8),
                                  vZero),
                        vMax959);
                int32x4_t cg = vminq_s32(
                        vmaxq_s32(vshrq_n_s32(vmlaq_n_s32(vmlaq_n_s32(vmulq_n_s32(vr, kCcmGR), vg,
                                                                      kCcmGG),
                                                          vb, kCcmGB),
                                              8),
                                  vZero),
                        vMax959);
                int32x4_t cb = vminq_s32(
                        vmaxq_s32(vshrq_n_s32(vmlaq_n_s32(vmlaq_n_s32(vmulq_n_s32(vr, kCcmBR), vg,
                                                                      kCcmBG),
                                                          vb, kCcmBB),
                                              8),
                                  vZero),
                        vMax959);

                vOutR = srgbNeon(cr);
                vOutG = srgbNeon(cg);
                vOutB = srgbNeon(cb);
            };

            for (; x + 8 <= dstW; x += 8) {
                int16_t r8[8], g8[8], b8[8];
                if (horizLerp) {
                    for (int k = 0; k < 8; k++) {
                        const int qi = qxIdx[x + k];
                        const int wx = wxArr[x + k];
                        const int iwx = 16 - wx;
                        r8[k] = static_cast<int16_t>((iwx * rVert[qi] + wx * rVert[qi + 1] + 8) >> 4);
                        g8[k] = static_cast<int16_t>((iwx * gVert[qi] + wx * gVert[qi + 1] + 8) >> 4);
                        b8[k] = static_cast<int16_t>((iwx * bVert[qi] + wx * bVert[qi + 1] + 8) >> 4);
                    }
                } else {
                    for (int k = 0; k < 8; k++) {
                        const int qi = qxIdx[x + k] + (wxArr[x + k] >> 3);
                        r8[k] = static_cast<int16_t>(rVert[qi]);
                        g8[k] = static_cast<int16_t>(gVert[qi]);
                        b8[k] = static_cast<int16_t>(bVert[qi]);
                    }
                }

                int16x8_t vr16 = vld1q_s16(r8);
                int16x8_t vg16 = vld1q_s16(g8);
                int16x8_t vb16 = vld1q_s16(b8);
                int16x8_t vl16 = vaddq_s16(vld1q_s16(colLsc + x), vRowLscAdd);

                int32x4_t vR0, vG0, vB0, vR1, vG1, vB1;
                ccmSrgbHalf(vget_low_s16(vr16), vget_low_s16(vg16), vget_low_s16(vb16),
                            vget_low_s16(vl16), vR0, vG0, vB0);
                ccmSrgbHalf(vget_high_s16(vr16), vget_high_s16(vg16), vget_high_s16(vb16),
                            vget_high_s16(vl16), vR1, vG1, vB1);

                int32x4_t vY0 = vshrq_n_s32(
                        vmlaq_n_s32(vmlaq_n_s32(vmlaq_n_s32(v128, vR0, 77), vG0, 150), vB0, 29), 8);
                int32x4_t vY1 = vshrq_n_s32(
                        vmlaq_n_s32(vmlaq_n_s32(vmlaq_n_s32(v128, vR1, 77), vG1, 150), vB1, 29), 8);

                uint8x8_t yVec = vqmovun_s16(vcombine_s16(vmovn_s32(vY0), vmovn_s32(vY1)));
                vst1_u8(yOut + x, yVec);

                if (writeChroma) {
                    // Pairwise 2x1 horizontal average before 4:2:0 subsampling cuts chroma
                    // aliasing & shot noise while computing 4 chroma pairs in a single vector op.
                    int32x4_t cR = vshrq_n_s32(vpaddq_s32(vR0, vR1), 1);
                    int32x4_t cG = vshrq_n_s32(vpaddq_s32(vG0, vG1), 1);
                    int32x4_t cB = vshrq_n_s32(vpaddq_s32(vB0, vB1), 1);

                    int32x4_t vCb = vminq_s32(
                            vmaxq_s32(vshrq_n_s32(vmlaq_n_s32(vmlaq_n_s32(vmlaq_n_s32(v32896, cR, -43),
                                                                          cG, -85),
                                                              cB, 128),
                                                  8),
                                      vZero),
                            v255);
                    int32x4_t vCr = vminq_s32(
                            vmaxq_s32(vshrq_n_s32(vmlaq_n_s32(vmlaq_n_s32(vmlaq_n_s32(v32896, cR, 128),
                                                                          cG, -107),
                                                              cB, -21),
                                                  8),
                                      vZero),
                            v255);

                    if (cStep == 2) {
                        uint8x8x2_t uv;
                        uv.val[0] = vqmovun_s16(vcombine_s16(vmovn_s32(vCb), vdup_n_s16(0)));
                        uv.val[1] = vqmovun_s16(vcombine_s16(vmovn_s32(vCr), vdup_n_s16(0)));
                        if (crOut == cbOut + 1) {
                            uint16x4_t packed = vreinterpret_u16_u8(
                                    vzip1_u8(uv.val[0], uv.val[1]));
                            vst1_u16(reinterpret_cast<uint16_t*>(cbOut + (x >> 1) * 2), packed);
                        } else if (cbOut == crOut + 1) {
                            uint16x4_t packed = vreinterpret_u16_u8(
                                    vzip1_u8(uv.val[1], uv.val[0]));
                            vst1_u16(reinterpret_cast<uint16_t*>(crOut + (x >> 1) * 2), packed);
                        } else {
                            int32_t cbArr[4], crArr[4];
                            vst1q_s32(cbArr, vCb);
                            vst1q_s32(crArr, vCr);
                            size_t ci = static_cast<size_t>(x >> 1) * cStep;
                            for (int k = 0; k < 4; k++, ci += cStep) {
                                cbOut[ci] = static_cast<uint8_t>(cbArr[k]);
                                crOut[ci] = static_cast<uint8_t>(crArr[k]);
                            }
                        }
                    } else if (cStep == 1) {
                        uint32_t cb4 = vget_lane_u32(
                                vreinterpret_u32_u8(
                                        vqmovun_s16(vcombine_s16(vmovn_s32(vCb), vdup_n_s16(0)))),
                                0);
                        uint32_t cr4 = vget_lane_u32(
                                vreinterpret_u32_u8(
                                        vqmovun_s16(vcombine_s16(vmovn_s32(vCr), vdup_n_s16(0)))),
                                0);
                        memcpy(cbOut + (x >> 1), &cb4, 4);
                        memcpy(crOut + (x >> 1), &cr4, 4);
                    } else {
                        int32_t cbArr[4], crArr[4];
                        vst1q_s32(cbArr, vCb);
                        vst1q_s32(crArr, vCr);
                        size_t ci = static_cast<size_t>(x >> 1) * cStep;
                        for (int k = 0; k < 4; k++, ci += cStep) {
                            cbOut[ci] = static_cast<uint8_t>(cbArr[k]);
                            crOut[ci] = static_cast<uint8_t>(crArr[k]);
                        }
                    }
                }
            }
#endif
            for (; x < dstW; x++) {
                const int qi = qxIdx[x];
                const int wx = wxArr[x];
                const int iwx = 16 - wx;
                int r = (iwx * rVert[qi] + wx * rVert[qi + 1] + 8) >> 4;
                int g = (iwx * gVert[qi] + wx * gVert[qi + 1] + 8) >> 4;
                int b = (iwx * bVert[qi] + wx * bVert[qi + 1] + 8) >> 4;
                uint8_t R, G, B;
                processRgb(r, g, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[x]], gammaLut, R, G, B);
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

size_t Imx230Camera::renderToJpeg(const uint8_t* raw, int srcW, int srcH, int dstW, int dstH,
                                  int quality, int orientationDeg, const CropRect& activeCrop,
                                  uint8_t* dst, size_t maxDstBytes) const {
    const int bpl = (srcW * 3) / 2;
    const int rGainQ8 = static_cast<int>(mRGain * 256.0f + 0.5f);
    const int bGainQ8 = static_cast<int>(mBGain * 256.0f + 0.5f);
    const uint8_t* gammaLut = mGammaLut;
    const uint16_t* lscLut = mLscLut;

    const int64_t capExpNs = (srcW == kFullW && mStillExposureNs > 0) ? mStillExposureNs : exposureNs();
    const int32_t capIso = (srcW == kFullW && mStillIso > 0) ? mStillIso : iso();

    // ISO-adaptive bilateral chroma denoise & cored luma unsharp mask parameters.
    const int isoFactor = std::clamp((capIso - 100) / 150, 0, 10);
    const int chromaLumaThr = 18 + isoFactor * 3;
    const int lumaCore = 2 + (isoFactor * 3) / 4;
    const int sharpGain = std::max(2, 7 - isoFactor / 2);

    // Map activeCrop [0..kFullW, 0..kFullH] into raw pixel coordinates [0..srcW, 0..srcH].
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

    if (dstW <= fitW / 2 && dstH <= fitH / 2) {
        // Bilinear 2x2 quad downscale + 3x3 bilateral chroma denoise & cored unsharp mask.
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
                        processRgb(r, g, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[x]], gammaLut,
                                   out[x * 3 + 0], out[x * 3 + 1], out[x * 3 + 2]);
                    }
                }
                for (int k = 0; k < cnt; k++) {
                    enhanceRgbRow(rawStrip.data() + static_cast<size_t>(k) * dstW * 3,
                                  rawStrip.data() + static_cast<size_t>(k + 1) * dstW * 3,
                                  rawStrip.data() + static_cast<size_t>(k + 2) * dstW * 3,
                                  filtStrip.data() + static_cast<size_t>(k) * dstW * 3, dstW,
                                  chromaLumaThr, lumaCore, sharpGain);
                }
                flushStrip(filtStrip.data(), y0, cnt);
            }
        });
    } else {
        // Full-resolution 20 MP 5x5 Hamilton-Adams / Malvar-He-Cutler edge-directed demosaic +
        // impulse/PDAF outlier clamp + bilateral chroma denoise & cored unsharp mask.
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
                    const int rowOdd = (sy & 1) << 1;

                    for (int x = 0; x < dstW; x++) {
                        const int sx = srcXMap[x];
                        const int c = cleanBayerPel(pM2, p0, pP2, sx);
                        const int phase = rowOdd | (sx & 1);
                        int r = 0, g = 0, b = 0;

                        if (phase == 0 || phase == 3) {
                            const int gL = p0[sx - 1], gR = p0[sx + 1];
                            const int gU = pM1[sx], gD = pP1[sx];
                            const int lapH = 2 * c - p0[sx - 2] - p0[sx + 2];
                            const int lapV = 2 * c - pM2[sx] - pP2[sx];
                            const int dh = std::abs(gL - gR) * 2 + std::abs(lapH);
                            const int dv = std::abs(gU - gD) * 2 + std::abs(lapV);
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
                            if (phase == 0) {
                                r = c;
                                b = clamp10(diag);
                            } else {
                                b = c;
                                r = clamp10(diag);
                            }
                        } else {
                            g = c;
                            const int hVal = ((p0[sx - 1] + p0[sx + 1] + 1) >> 1) +
                                             std::clamp((2 * c - p0[sx - 2] - p0[sx + 2] + 2) >> 2,
                                                        -48, 48);
                            const int vVal = ((pM1[sx] + pP1[sx] + 1) >> 1) +
                                             std::clamp((2 * c - pM2[sx] - pP2[sx] + 2) >> 2, -48,
                                                        48);
                            if (phase == 1) {
                                r = clamp10(hVal);
                                b = clamp10(vVal);
                            } else {
                                b = clamp10(hVal);
                                r = clamp10(vVal);
                            }
                        }

                        processRgb(r, g, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[x]], gammaLut,
                                   out[x * 3 + 0], out[x * 3 + 1], out[x * 3 + 2]);
                    }
                }
                for (int k = 0; k < cnt; k++) {
                    enhanceRgbRow(rawStrip.data() + static_cast<size_t>(k) * dstW * 3,
                                  rawStrip.data() + static_cast<size_t>(k + 1) * dstW * 3,
                                  rawStrip.data() + static_cast<size_t>(k + 2) * dstW * 3,
                                  filtStrip.data() + static_cast<size_t>(k) * dstW * 3, dstW,
                                  chromaLumaThr, lumaCore, sharpGain);
                }
                flushStrip(filtStrip.data(), y0, cnt);
            }
        });
    }

    const uint8_t* srcRgb = rgb.data();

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

}  // namespace aidl::android::hardware::camera::provider::implementation
