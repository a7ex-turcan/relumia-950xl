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

constexpr int kCoarseSweep[] = {260, 340, 440, 560, 680};
constexpr int kCoarseCount = sizeof(kCoarseSweep) / sizeof(kCoarseSweep[0]);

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

inline void unpackRaw12Row(const uint8_t* packed, int width, uint16_t* dst) {
    const uint8_t* p = packed;
    int x = 0;
    for (; x + 1 < width; x += 2, p += 3) {
        dst[x] = static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 4) | (p[2] & 0x0F));
        dst[x + 1] = static_cast<uint16_t>((static_cast<uint16_t>(p[1]) << 4) | (p[2] >> 4));
    }
    if (x < width) {
        dst[x] = static_cast<uint16_t>((static_cast<uint16_t>(p[0]) << 4) | (p[2] & 0x0F));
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

inline void processRgb(int r, int g, int b, int rGainQ8, int bGainQ8, int lscQ8,
                       const uint8_t* gammaLut, uint8_t& outR, uint8_t& outG, uint8_t& outB) {
    r = r > kBlackLevel ? (((((r - kBlackLevel) * lscQ8) >> 8) * rGainQ8) >> 8) : 0;
    g = g > kBlackLevel ? (((g - kBlackLevel) * lscQ8) >> 8) : 0;
    b = b > kBlackLevel ? (((((b - kBlackLevel) * lscQ8) >> 8) * bGainQ8) >> 8) : 0;

    const int cr = (kCcmRR * r + kCcmRG * g + kCcmRB * b) >> 8;
    const int cg = (kCcmGR * r + kCcmGG * g + kCcmGB * b) >> 8;
    const int cb = (kCcmBR * r + kCcmBG * g + kCcmBB * b) >> 8;

    outR = gammaLut[clamp10(cr)];
    outG = gammaLut[clamp10(cg)];
    outB = gammaLut[clamp10(cb)];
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
    char dt[20] = "2026:12:22 00:00:00";
    time_t now = time(nullptr);
    struct tm tmLocal {};
    if (localtime_r(&now, &tmLocal)) {
        strftime(dt, sizeof(dt), "%Y:%m:%d %H:%M:%S", &tmLocal);
    }

    const uint32_t expUs = static_cast<uint32_t>(std::clamp<int64_t>(expNs / 1000LL, 100, 1000000));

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
    // TIFF header: "II", 42, offset 8
    tiff.push_back('I');
    tiff.push_back('I');
    putU16LE(tiff, 42);
    putU32LE(tiff, 8);

    // Remember offset of ExifIFDPointer value field (last entry in ifd0)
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
        // Standard sRGB OETF followed by a gentle photographic S-curve (deeper blacks,
        // punchier midtones, smooth highlight roll-off).
        float y = (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
        float sc = y * y * (3.0f - 2.0f * y);
        y = 0.78f * y + 0.22f * sc;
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

    // Prefer 336 MHz DDR (menu[3]): safe margin below CSID0's 266.67 MHz 16-bit bus clock.
    if (!setCtrlPath(mDevScaler, kCtrlLinkFreq, 3) && !setCtrlPath(mDevScaler, kCtrlLinkFreq, 1)) {
        setCtrlPath(mDevScaler, kCtrlLinkFreq, 8);
    }

    if (mPixelArrayFd < 0) {
        mPixelArrayFd = open(mDevPixelArray.c_str(), O_RDWR);
        if (mPixelArrayFd < 0) {
            PLOG(ERROR) << "open " << mDevPixelArray;
            return false;
        }
    }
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

    mStreamW = w;
    mStreamH = h;
    mStreaming = true;
    LOG(INFO) << "IMX230 streaming started (" << w << "x" << h << " pRCC)";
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

    mExposure = 2000;
    mGain = 128;
    mDigitalGain = 256;
    mRGain = 1.64f;
    mBGain = 1.06f;
    mFrameCount = 0;
    mFpsWindowStartNs = bootTimeNs();
    mFpsWindowFrames = 0;
    mIspAccumNs = 0;
    mIspSamples = 0;
    mAfPhase = AfPhase::Idle;
    mAeState = ANDROID_CONTROL_AE_STATE_CONVERGED;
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

    bool ok = false;
    if (configureAndStartStream(kFullW, kFullH, 2)) {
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
            LOG(INFO) << "captured native 20 MP RAW12P frame (" << bytes << " B)";
        } else if (idx >= 0) {
            releaseFrame(idx);
        }
        stopStreamOnly();
    }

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
                      << " ms (exp=" << mExposure << ", gain=" << mGain << ", af=" << mFocusDac
                      << ")";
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
    setCtrlFd(mPixelArrayFd, kCtrlExposure, mExposure);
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
    // 224 MHz pixel rate, line_length_pck=6024 -> ~24.4 us/line (4102 lines = 100 ms @ 10 fps)
    return static_cast<int64_t>(mExposure) * 24400LL;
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

    // Unpack full 12-bit Gr+Gb values (previous top-8-bit shortcut discarded the low 4 bits
    // of IMX230's 10-bit signal, quantizing indoor scenes to ~10 levels and blinding CDAF).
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
            int dx = gx - g0;
            int dy = gy - g0;
            gradSum += static_cast<uint64_t>(dx * dx + dy * dy);
            lumaSum += static_cast<uint64_t>(std::max(0, g0 - 2 * kBlackLevel));
        }
    }
    return (gradSum << 6) / std::max<uint64_t>(lumaSum, 4096ULL);
}

void Imx230Camera::update3A(const uint8_t* raw, size_t bytes, int32_t aeCompSteps, bool aeLock,
                            bool awbLock, uint8_t aePrecap, const MeteringRegion& aeRegion,
                            uint8_t afMode, uint8_t afTrigger, float focusDistanceDiopters,
                            const MeteringRegion& afRegion, bool oisOn) {
    const int bpl = (kRawW * 3) / 2;
    if (bytes < static_cast<size_t>(bpl) * kRawH) return;

    mFrameCount++;

    // Keep hardware OIS synced with request preference.
    if (mLensFd >= 0 && oisOn != mOisEnabled) {
        setLensOis(oisOn);
    }

    // --- Fast 12-bit Contrast-Detection Autofocus (CDAF) on ROHM BU242xx ---
    // 5-step coarse sweep + 3-step fine sweep with parabolic peak interpolation (~1.4 s total).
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
                    if (s > mBestSharpness) {
                        mBestSharpness = s;
                        mBestDac = mFocusDac;
                    }
                    mSweepStep++;
                    if (mSweepStep < kCoarseCount) {
                        setLensFocus(kCoarseSweep[mSweepStep]);
                        mAfSettle = 1;
                    } else {
                        mFineCenterDac = mBestDac;
                        mAfPhase = AfPhase::FineSweep;
                        mSweepStep = 0;
                        mFineScores[0] = mFineScores[1] = mFineScores[2] = 0;
                        setLensFocus(std::clamp(mFineCenterDac - 35, kFocusMin, kFocusMax));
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
                        int nextDac = mFineCenterDac - 35 + mSweepStep * 35;
                        setLensFocus(std::clamp(nextDac, kFocusMin, kFocusMax));
                        mAfSettle = 1;
                    } else {
                        // Parabolic peak interpolation around (center-35, center, center+35)
                        double y0 = static_cast<double>(mFineScores[0]);
                        double y1 = static_cast<double>(mFineScores[1]);
                        double y2 = static_cast<double>(mFineScores[2]);
                        double denom = 2.0 * (y0 - 2.0 * y1 + y2);
                        int finalDac = mBestDac;
                        if (y1 >= y0 && y1 >= y2 && denom < -1e-3) {
                            double delta = std::clamp((y0 - y2) / denom, -0.5, 0.5);
                            finalDac = std::clamp(
                                    static_cast<int>(mFineCenterDac + delta * 35.0 + 0.5),
                                    kFocusMin, kFocusMax);
                        }
                        setLensFocus(finalDac);
                        mLockedSharpness = mBestSharpness;
                        mAfPhase = AfPhase::Locked;
                        mLensMoving = false;
                        mCafCooldown = 35;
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
                } else if (mFrameCount == 4 || (mFrameCount % 25) == 0) {
                    uint64_t s = computeSharpness(raw, bpl, afRegion);
                    if (mLockedSharpness == 0 ||
                        (s * 100 < mLockedSharpness * 65 && mLockedSharpness > 3000)) {
                        mAfPhase = AfPhase::CoarseSweep;
                        mSweepStep = 0;
                        mBestSharpness = 0;
                        mBestDac = mFocusDac;
                        mAfState = ANDROID_CONTROL_AF_STATE_PASSIVE_SCAN;
                        mLensMoving = true;
                        setLensFocus(kCoarseSweep[0]);
                        mAfSettle = 1;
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

    // --- AE & Highlight-Trimmed Gray-World AWB (every 2nd frame) ---
    if ((mFrameCount & 1) != 0) return;
    if (aeLock) {
        mAeState = ANDROID_CONTROL_AE_STATE_LOCKED;
    }
    if (aeLock && awbLock) return;

    // Sample full frame: AWB excludes saturated highlights and dark noise for clean white point.
    uint64_t awbR = 0, awbG = 0, awbB = 0;
    int awbCount = 0;
    uint64_t aeAllG = 0;
    int aeAllCount = 0;
    for (int qy = kQuadH / 10; qy < (kQuadH * 9) / 10; qy += 16) {
        for (int qx = kQuadW / 10; qx < (kQuadW * 9) / 10; qx += 16) {
            int r, g, b;
            readQuad(raw, bpl, qx, qy, r, g, b);
            int rl = std::max(0, r - kBlackLevel);
            int gl = std::max(0, g - kBlackLevel);
            int bl = std::max(0, b - kBlackLevel);
            aeAllG += gl;
            aeAllCount++;
            if (gl > 24 && r < 980 && g < 980 && b < 980) {
                awbR += rl;
                awbG += gl;
                awbB += bl;
                awbCount++;
            }
        }
    }
    if (aeAllCount == 0) return;

    const float meanG = static_cast<float>(aeAllG) / aeAllCount;

    if (!awbLock && awbCount >= 16) {
        const float meanR = static_cast<float>(awbR) / awbCount;
        const float meanAG = static_cast<float>(awbG) / awbCount;
        const float meanB = static_cast<float>(awbB) / awbCount;
        if (meanAG > 16.0f && meanR > 6.0f && meanB > 6.0f) {
            float targetR = std::clamp(meanAG / meanR, 0.95f, 2.5f);
            float targetB = std::clamp(meanAG / meanB, 0.85f, 2.2f);
            mRGain = mRGain * 0.8f + targetR * 0.2f;
            mBGain = mBGain * 0.8f + targetB * 0.2f;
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
    const float targetG = std::clamp(255.0f * std::pow(2.0f, static_cast<float>(clampedEv) / 3.0f),
                                     45.0f, 600.0f);
    float curG = std::max(aeG, 1.0f);
    float ratio = targetG / curG;
    if (ratio > 0.88f && ratio < 1.14f) {
        mAeState = ANDROID_CONTROL_AE_STATE_CONVERGED;
        return;
    }

    mAeState = (aePrecap == ANDROID_CONTROL_AE_PRECAPTURE_TRIGGER_START)
                       ? ANDROID_CONTROL_AE_STATE_PRECAPTURE
                       : ANDROID_CONTROL_AE_STATE_SEARCHING;

    float step = std::clamp(1.0f + (ratio - 1.0f) * 0.50f, 0.45f, 2.0f);
    float curAg = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(mGain));
    float curDg = static_cast<float>(mDigitalGain) / 256.0f;
    float totalExp = static_cast<float>(mExposure) * curAg * curDg * step;

    // 4-stage low-noise AE schedule (uses full 4082-line sensor exposure + up to 4x digital gain):
    // 1) Exp 10..2048 at ISO 100  2) AG 1..4x @ exp 2048  3) Exp 2048..4082 + AG 4..8x  4) DG 1..4x
    float newExp = std::clamp(totalExp, 10.0f, 2048.0f);
    float rem = totalExp / newExp;
    float newAg = 1.0f;
    float newDg = 1.0f;
    if (rem > 1.0f) {
        newAg = std::clamp(rem, 1.0f, 4.0f);
        rem = totalExp / (newExp * newAg);
    }
    if (rem > 1.0f) {
        newExp = std::clamp(newExp * rem, 2048.0f, 4082.0f);
        rem = totalExp / (newExp * newAg);
    }
    if (rem > 1.0f) {
        newAg = std::clamp(newAg * rem, 4.0f, 8.0f);
        rem = totalExp / (newExp * newAg);
    }
    if (rem > 1.0f) {
        newDg = std::clamp(rem, 1.0f, 4.0f);
    }

    mExposure = static_cast<int>(newExp + 0.5f);
    mGain = std::clamp(static_cast<int>(512.0f - 512.0f / newAg + 0.5f), 0, 448);
    mDigitalGain = std::clamp(static_cast<int>(newDg * 256.0f + 0.5f), 256, 1024);
    applyExposureAndGain();
}

void Imx230Camera::renderToYCbCr(const uint8_t* raw, const android_ycbcr& dst, int dstW, int dstH,
                                 const CropRect& activeCrop) const {
    const int64_t t0 = bootTimeNs();
    const int bpl = (kRawW * 3) / 2;

    // Map active-array digital zoom crop [0..kFullW, 0..kFullH] into quad space [0..kQuadW, 0..kQuadH].
    int qx0 = std::clamp((activeCrop.x * kQuadW) / kFullW, 0, kQuadW - 4);
    int qy0 = std::clamp((activeCrop.y * kQuadH) / kFullH, 0, kQuadH - 4);
    int cropW = std::clamp((activeCrop.w * kQuadW) / kFullW, 4, kQuadW - qx0);
    int cropH = std::clamp((activeCrop.h * kQuadH) / kFullH, 4, kQuadH - qy0);

    // Aspect-ratio center-crop inside the requested digital zoom window.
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

    // Precompute bilinear X indices (fixed-point Q4 fractional weight 0..16) + LSC radial index.
    int stackXOff[2048];
    uint8_t stackWx[2048];
    uint8_t stackColR2[2048];
    std::vector<int> heapXOff;
    std::vector<uint8_t> heapWx;
    std::vector<uint8_t> heapColR2;
    int* xOff = stackXOff;
    uint8_t* wxArr = stackWx;
    uint8_t* colR2 = stackColR2;
    if (dstW > 2048) {
        heapXOff.resize(dstW);
        heapWx.resize(dstW);
        heapColR2.resize(dstW);
        xOff = heapXOff.data();
        wxArr = heapWx.data();
        colR2 = heapColR2.data();
    }
    const int64_t qW2 = static_cast<int64_t>(kQuadW) * kQuadW;
    const int64_t qH2 = static_cast<int64_t>(kQuadH) * kQuadH;
    const int maxQx = kQuadW - 2;
    const int maxQy = kQuadH - 2;
    for (int x = 0; x < dstW; x++) {
        int qx16 = (offX << 4) + ((x * (fitW - 1)) << 4) / std::max(1, dstW - 1);
        int qx = std::clamp(qx16 >> 4, 0, maxQx);
        xOff[x] = qx * 3;
        wxArr[x] = static_cast<uint8_t>(qx16 & 0x0F);
        int64_t dx = 2LL * qx - kQuadW;
        colR2[x] = static_cast<uint8_t>(std::min<int64_t>(32, (dx * dx * 32) / qW2));
    }
    const uint8_t* gammaLut = mGammaLut;
    const uint16_t* lscLut = mLscLut;

    parallelForRows(dstH, [&](int yStart, int yEnd) {
#if defined(__aarch64__)
        const int32x4_t vZero = vdupq_n_s32(0);
        const int32x4_t vMax10 = vdupq_n_s32(1023);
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
            const int wy = qy16 & 0x0F;
            const int iwy = 16 - wy;
            const int64_t dy = 2LL * qy - kQuadH;
            const int rowR2 = static_cast<int>(std::min<int64_t>(32, (dy * dy * 32) / qH2));
            const uint8_t* r00 = raw + (qy * 2) * bpl;
            const uint8_t* r01 = r00 + bpl;
            const uint8_t* r10 = r01 + bpl;
            const uint8_t* r11 = r10 + bpl;
            if (qy + 2 < kQuadH) {
                __builtin_prefetch(r11 + bpl, 0, 1);
            }
            uint8_t* yOut = yBase + y * yStride;
            const bool writeChroma = ((y & 1) == 0);
            uint8_t* cbOut = writeChroma ? (cbBase + (y >> 1) * cStride) : nullptr;
            uint8_t* crOut = writeChroma ? (crBase + (y >> 1) * cStride) : nullptr;

            auto sampleBilinearQuad = [&](int off, int wx, int& outR, int& outG, int& outB) {
                const int iwx = 16 - wx;
                const int w00 = iwx * iwy;
                const int w01 = wx * iwy;
                const int w10 = iwx * wy;
                const int w11 = wx * wy;
                const uint8_t* a0 = r00 + off;
                const uint8_t* a1 = r01 + off;
                const uint8_t* b0 = r10 + off;
                const uint8_t* b1 = r11 + off;

                int rA = (static_cast<int>(a0[0]) << 4) | (a0[2] & 0x0F);
                int gA = (((static_cast<int>(a0[1]) << 4) | (a0[2] >> 4)) +
                          ((static_cast<int>(a1[0]) << 4) | (a1[2] & 0x0F))) >>
                         1;
                int bA = (static_cast<int>(a1[1]) << 4) | (a1[2] >> 4);

                int rB = (static_cast<int>(a0[3]) << 4) | (a0[5] & 0x0F);
                int gB = (((static_cast<int>(a0[4]) << 4) | (a0[5] >> 4)) +
                          ((static_cast<int>(a1[3]) << 4) | (a1[5] & 0x0F))) >>
                         1;
                int bB = (static_cast<int>(a1[4]) << 4) | (a1[5] >> 4);

                int rC = (static_cast<int>(b0[0]) << 4) | (b0[2] & 0x0F);
                int gC = (((static_cast<int>(b0[1]) << 4) | (b0[2] >> 4)) +
                          ((static_cast<int>(b1[0]) << 4) | (b1[2] & 0x0F))) >>
                         1;
                int bC = (static_cast<int>(b1[1]) << 4) | (b1[2] >> 4);

                int rD = (static_cast<int>(b0[3]) << 4) | (b0[5] & 0x0F);
                int gD = (((static_cast<int>(b0[4]) << 4) | (b0[5] >> 4)) +
                          ((static_cast<int>(b1[3]) << 4) | (b1[5] & 0x0F))) >>
                         1;
                int bD = (static_cast<int>(b1[4]) << 4) | (b1[5] >> 4);

                outR = (w00 * rA + w01 * rB + w10 * rC + w11 * rD + 128) >> 8;
                outG = (w00 * gA + w01 * gB + w10 * gC + w11 * gD + 128) >> 8;
                outB = (w00 * bA + w01 * bB + w10 * bC + w11 * bD + 128) >> 8;
            };

            int x = 0;
#if defined(__aarch64__)
            for (; x + 4 <= dstW; x += 4) {
                int32_t rArr[4], gArr[4], bArr[4], lscArr[4];
                for (int k = 0; k < 4; k++) {
                    sampleBilinearQuad(xOff[x + k], wxArr[x + k], rArr[k], gArr[k], bArr[k]);
                    lscArr[k] = lscLut[rowR2 + colR2[x + k]];
                }

                int32x4_t vLsc = vld1q_s32(lscArr);
                int32x4_t vr = vshrq_n_s32(
                        vmulq_s32(vmaxq_s32(vsubq_s32(vld1q_s32(rArr), vBlack), vZero), vLsc), 8);
                int32x4_t vg = vshrq_n_s32(
                        vmulq_s32(vmaxq_s32(vsubq_s32(vld1q_s32(gArr), vBlack), vZero), vLsc), 8);
                int32x4_t vb = vshrq_n_s32(
                        vmulq_s32(vmaxq_s32(vsubq_s32(vld1q_s32(bArr), vBlack), vZero), vLsc), 8);

                vr = vshrq_n_s32(vmulq_s32(vr, vRGain), 8);
                vb = vshrq_n_s32(vmulq_s32(vb, vBGain), 8);

                // Exact Lumia 950 XL D65 3x3 CCM in NEON
                int32x4_t cr = vmulq_n_s32(vr, kCcmRR);
                cr = vmlaq_n_s32(cr, vg, kCcmRG);
                cr = vmlaq_n_s32(cr, vb, kCcmRB);
                cr = vminq_s32(vmaxq_s32(vshrq_n_s32(cr, 8), vZero), vMax10);

                int32x4_t cg = vmulq_n_s32(vr, kCcmGR);
                cg = vmlaq_n_s32(cg, vg, kCcmGG);
                cg = vmlaq_n_s32(cg, vb, kCcmGB);
                cg = vminq_s32(vmaxq_s32(vshrq_n_s32(cg, 8), vZero), vMax10);

                int32x4_t cb = vmulq_n_s32(vr, kCcmBR);
                cb = vmlaq_n_s32(cb, vg, kCcmBG);
                cb = vmlaq_n_s32(cb, vb, kCcmBB);
                cb = vminq_s32(vmaxq_s32(vshrq_n_s32(cb, 8), vZero), vMax10);

                int32_t ir[4], ig[4], ib[4];
                vst1q_s32(ir, cr);
                vst1q_s32(ig, cg);
                vst1q_s32(ib, cb);

                int32_t gr8[4] = {gammaLut[ir[0]], gammaLut[ir[1]], gammaLut[ir[2]],
                                  gammaLut[ir[3]]};
                int32_t gg8[4] = {gammaLut[ig[0]], gammaLut[ig[1]], gammaLut[ig[2]],
                                  gammaLut[ig[3]]};
                int32_t gb8[4] = {gammaLut[ib[0]], gammaLut[ib[1]], gammaLut[ib[2]],
                                  gammaLut[ib[3]]};

                int32x4_t vR = vld1q_s32(gr8);
                int32x4_t vG = vld1q_s32(gg8);
                int32x4_t vB = vld1q_s32(gb8);

                int32x4_t vY = vmlaq_n_s32(v128, vR, 77);
                vY = vmlaq_n_s32(vY, vG, 150);
                vY = vmlaq_n_s32(vY, vB, 29);
                vY = vminq_s32(vmaxq_s32(vshrq_n_s32(vY, 8), vZero), v255);

                int32_t yArr[4];
                vst1q_s32(yArr, vY);
                yOut[x + 0] = static_cast<uint8_t>(yArr[0]);
                yOut[x + 1] = static_cast<uint8_t>(yArr[1]);
                yOut[x + 2] = static_cast<uint8_t>(yArr[2]);
                yOut[x + 3] = static_cast<uint8_t>(yArr[3]);

                if (writeChroma) {
                    int32x4_t vCb = vmlaq_n_s32(v32896, vR, -43);
                    vCb = vmlaq_n_s32(vCb, vG, -85);
                    vCb = vmlaq_n_s32(vCb, vB, 128);
                    vCb = vminq_s32(vmaxq_s32(vshrq_n_s32(vCb, 8), vZero), v255);

                    int32x4_t vCr = vmlaq_n_s32(v32896, vR, 128);
                    vCr = vmlaq_n_s32(vCr, vG, -107);
                    vCr = vmlaq_n_s32(vCr, vB, -21);
                    vCr = vminq_s32(vmaxq_s32(vshrq_n_s32(vCr, 8), vZero), v255);

                    int32_t cbArr[4], crArr[4];
                    vst1q_s32(cbArr, vCb);
                    vst1q_s32(crArr, vCr);
                    const size_t ci0 = static_cast<size_t>(x >> 1) * cStep;
                    const size_t ci1 = ci0 + cStep;
                    cbOut[ci0] = static_cast<uint8_t>(cbArr[0]);
                    crOut[ci0] = static_cast<uint8_t>(crArr[0]);
                    cbOut[ci1] = static_cast<uint8_t>(cbArr[2]);
                    crOut[ci1] = static_cast<uint8_t>(crArr[2]);
                }
            }
#endif
            for (; x < dstW; x++) {
                int r, g, b;
                sampleBilinearQuad(xOff[x], wxArr[x], r, g, b);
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

    // Map activeCrop [0..kFullW, 0..kFullH] into raw pixel coordinates [0..srcW, 0..srcH].
    int sx0 = std::clamp((activeCrop.x * srcW) / kFullW, 0, srcW - 4) & ~1;
    int sy0 = std::clamp((activeCrop.y * srcH) / kFullH, 0, srcH - 4) & ~1;
    int scW = std::clamp((activeCrop.w * srcW) / kFullW, 4, srcW - sx0) & ~1;
    int scH = std::clamp((activeCrop.h * srcH) / kFullH, 4, srcH - sy0) & ~1;

    int fitW = scW, fitH = scH;
    if (dstW * scH > dstH * scW) {
        fitH = std::max(4, (scW * dstH) / dstW) & ~1;
    } else {
        fitW = std::max(4, (scH * dstW) / dstH) & ~1;
    }
    const int offX = (sx0 + (scW - fitW) / 2) & ~1;
    const int offY = (sy0 + (scH - fitH) / 2) & ~1;

    const int deg = ((orientationDeg % 360) + 360) % 360;
    const bool rot90or270 = (deg == 90 || deg == 270);
    const int encW = rot90or270 ? dstH : dstW;
    const int encH = rot90or270 ? dstW : dstH;

    // Single output RGB buffer (saves 64 MiB at 20 MP vs separate pre-rotation buffer).
    std::vector<uint8_t> rgb(static_cast<size_t>(encW) * encH * 3);

    std::vector<int> srcXMap(dstW);
    std::vector<uint8_t> colR2(dstW);
    const int64_t sW2 = static_cast<int64_t>(srcW) * srcW;
    const int64_t sH2 = static_cast<int64_t>(srcH) * srcH;
    for (int x = 0; x < dstW; x++) {
        int sx = std::clamp(offX + (x * fitW) / dstW, 1, srcW - 2);
        srcXMap[x] = sx;
        int64_t dx = 2LL * sx - srcW;
        colR2[x] = static_cast<uint8_t>(std::min<int64_t>(32, (dx * dx * 32) / sW2));
    }

    auto flushStrip = [&](const uint8_t* strip, int y0, int count) {
        if (deg == 90) {
            for (int x = 0; x < dstW; x++) {
                uint8_t* dRow = rgb.data() +
                                (static_cast<size_t>(x) * encW + (dstH - y0 - count)) * 3;
                for (int k = count - 1; k >= 0; k--) {
                    const uint8_t* sPx = strip + (static_cast<size_t>(k) * dstW + x) * 3;
                    dRow[0] = sPx[0];
                    dRow[1] = sPx[1];
                    dRow[2] = sPx[2];
                    dRow += 3;
                }
            }
        } else {
            for (int x = 0; x < dstW; x++) {
                uint8_t* dRow = rgb.data() +
                                (static_cast<size_t>(dstW - 1 - x) * encW + y0) * 3;
                for (int k = 0; k < count; k++) {
                    const uint8_t* sPx = strip + (static_cast<size_t>(k) * dstW + x) * 3;
                    dRow[0] = sPx[0];
                    dRow[1] = sPx[1];
                    dRow[2] = sPx[2];
                    dRow += 3;
                }
            }
        }
    };

    if (dstW <= fitW / 2 && dstH <= fitH / 2) {
        // Fast 2x2 quad path (downscaling >= 2x) with direct cache-tiled rotation.
        const int qOffX = offX / 2, qOffY = offY / 2;
        const int qFitW = fitW / 2, qFitH = fitH / 2;
        parallelForRows(dstH, [&](int yStart, int yEnd) {
            constexpr int kStrip = 32;
            std::vector<uint8_t> strip;
            if (rot90or270) strip.resize(static_cast<size_t>(kStrip) * dstW * 3);
            for (int y0 = yStart; y0 < yEnd; y0 += kStrip) {
                const int cnt = std::min(kStrip, yEnd - y0);
                for (int k = 0; k < cnt; k++) {
                    const int y = y0 + k;
                    const int qy = qOffY + (y * qFitH) / dstH;
                    const int64_t dy = 2LL * (qy * 2) - srcH;
                    const int rowR2 =
                            static_cast<int>(std::min<int64_t>(32, (dy * dy * 32) / sH2));
                    uint8_t* out = rot90or270
                                           ? (strip.data() + static_cast<size_t>(k) * dstW * 3)
                                           : (deg == 180
                                                      ? (rgb.data() +
                                                         static_cast<size_t>(dstH - 1 - y) * dstW *
                                                                 3)
                                                      : (rgb.data() +
                                                         static_cast<size_t>(y) * dstW * 3));
                    for (int x = 0; x < dstW; x++) {
                        const int qx = qOffX + (x * qFitW) / dstW;
                        int r, g, b;
                        readQuad(raw, bpl, qx, qy, r, g, b);
                        const int dxOut = (deg == 180) ? ((dstW - 1 - x) * 3) : (x * 3);
                        processRgb(r, g, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[x]], gammaLut,
                                   out[dxOut + 0], out[dxOut + 1], out[dxOut + 2]);
                    }
                }
                if (rot90or270) flushStrip(strip.data(), y0, cnt);
            }
        });
    } else {
        // Fast full-resolution bilinear Bayer demosaic: unpacks each RAW12 row ONCE into
        // L1-resident rolling buffers (9x fewer unpack ops) + direct cache-tiled rotation.
        parallelForRows(dstH, [&](int yStart, int yEnd) {
            constexpr int kStrip = 32;
            std::vector<uint16_t> bufA(srcW), bufB(srcW), bufC(srcW);
            uint16_t* pPrev = bufA.data();
            uint16_t* pCurr = bufB.data();
            uint16_t* pNext = bufC.data();
            int cachedSy = -10;
            std::vector<uint8_t> strip;
            if (rot90or270) strip.resize(static_cast<size_t>(kStrip) * dstW * 3);

            for (int y0 = yStart; y0 < yEnd; y0 += kStrip) {
                const int cnt = std::min(kStrip, yEnd - y0);
                for (int k = 0; k < cnt; k++) {
                    const int y = y0 + k;
                    const int sy = std::clamp(offY + (y * fitH) / dstH, 1, srcH - 2);
                    if (sy == cachedSy + 1) {
                        uint16_t* tmp = pPrev;
                        pPrev = pCurr;
                        pCurr = pNext;
                        pNext = tmp;
                        unpackRaw12Row(raw + (sy + 1) * bpl, srcW, pNext);
                        cachedSy = sy;
                    } else if (sy != cachedSy) {
                        unpackRaw12Row(raw + (sy - 1) * bpl, srcW, pPrev);
                        unpackRaw12Row(raw + sy * bpl, srcW, pCurr);
                        unpackRaw12Row(raw + (sy + 1) * bpl, srcW, pNext);
                        cachedSy = sy;
                    }

                    const int64_t dy = 2LL * sy - srcH;
                    const int rowR2 =
                            static_cast<int>(std::min<int64_t>(32, (dy * dy * 32) / sH2));
                    uint8_t* out = rot90or270
                                           ? (strip.data() + static_cast<size_t>(k) * dstW * 3)
                                           : (deg == 180
                                                      ? (rgb.data() +
                                                         static_cast<size_t>(dstH - 1 - y) * dstW *
                                                                 3)
                                                      : (rgb.data() +
                                                         static_cast<size_t>(y) * dstW * 3));
                    const int rowOdd = (sy & 1) << 1;
                    for (int x = 0; x < dstW; x++) {
                        const int sx = srcXMap[x];
                        int r = 0, g = 0, b = 0;
                        const int phase = rowOdd | (sx & 1);
                        if (phase == 0) {
                            r = pCurr[sx];
                            g = (pCurr[sx - 1] + pCurr[sx + 1] + pPrev[sx] + pNext[sx]) >> 2;
                            b = (pPrev[sx - 1] + pPrev[sx + 1] + pNext[sx - 1] + pNext[sx + 1]) >>
                                2;
                        } else if (phase == 1) {
                            g = pCurr[sx];
                            r = (pCurr[sx - 1] + pCurr[sx + 1]) >> 1;
                            b = (pPrev[sx] + pNext[sx]) >> 1;
                        } else if (phase == 2) {
                            g = pCurr[sx];
                            b = (pCurr[sx - 1] + pCurr[sx + 1]) >> 1;
                            r = (pPrev[sx] + pNext[sx]) >> 1;
                        } else {
                            b = pCurr[sx];
                            g = (pCurr[sx - 1] + pCurr[sx + 1] + pPrev[sx] + pNext[sx]) >> 2;
                            r = (pPrev[sx - 1] + pPrev[sx + 1] + pNext[sx - 1] + pNext[sx + 1]) >>
                                2;
                        }
                        const int dxOut = (deg == 180) ? ((dstW - 1 - x) * 3) : (x * 3);
                        processRgb(r, g, b, rGainQ8, bGainQ8, lscLut[rowR2 + colR2[x]], gammaLut,
                                   out[dxOut + 0], out[dxOut + 1], out[dxOut + 2]);
                    }
                }
                if (rot90or270) flushStrip(strip.data(), y0, cnt);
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

    // Embed standard EXIF APP1 metadata (Make, Model, Exposure, F/1.9, ISO, 4.5mm, DateTime).
    std::vector<uint8_t> exif = buildExifApp1(encW, encH, exposureNs(), iso());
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
