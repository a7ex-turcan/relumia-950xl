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
#include <time.h>
#include <unistd.h>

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
constexpr int kBlackLevel = 64;

// Sony Exmor RS (IMX230) linear sensor RGB -> sRGB 3x3 Color Correction Matrix (Q8, row sum = 256).
constexpr int kCcmRR = 371, kCcmRG = -90, kCcmRB = -25;
constexpr int kCcmGR = -46, kCcmGG = 353, kCcmGB = -51;
constexpr int kCcmBR = -10, kCcmBG = -87, kCcmBB = 353;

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

bool setSubdevSelection(const std::string& path, uint32_t pad, uint32_t target,
                        uint32_t w, uint32_t h, uint32_t* outW = nullptr, uint32_t* outH = nullptr) {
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
        PLOG(WARNING) << "VIDIOC_SUBDEV_S_SELECTION " << path << " pad " << pad
                      << " target " << target;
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

// Unpacks one 12-bit MIPI packed pixel at column x from row base pointer (3 bytes per 2 pixels).
inline int unpackRaw12(const uint8_t* row, int x) {
    const int pair = x >> 1;
    const uint8_t* p = row + pair * 3;
    if ((x & 1) == 0) {
        return (static_cast<int>(p[0]) << 4) | (p[2] & 0x0F);
    }
    return (static_cast<int>(p[1]) << 4) | (p[2] >> 4);
}

// Fast 2x2 SRGGB quad read at quad coordinates (qx, qy) -> 10-bit values (0..1023).
inline void readQuad(const uint8_t* raw, int bpl, int qx, int qy, int& r, int& g, int& b) {
    const uint8_t* row0 = raw + (qy * 2) * bpl + qx * 3;
    const uint8_t* row1 = row0 + bpl;
    // row0: p0=R, p1=Gr; row1: p0=Gb, p1=B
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

// Applies AWB gains + 3x3 Sony CCM + sRGB gamma LUT in fixed-point integer math.
inline void processRgb(int r, int g, int b, int rGainQ8, int bGainQ8,
                       const uint8_t* gammaLut, uint8_t& outR, uint8_t& outG, uint8_t& outB) {
    r = r > kBlackLevel ? (((r - kBlackLevel) * rGainQ8) >> 8) : 0;
    g = g > kBlackLevel ? (g - kBlackLevel) : 0;
    b = b > kBlackLevel ? (((b - kBlackLevel) * bGainQ8) >> 8) : 0;

    const int cr = (kCcmRR * r + kCcmRG * g + kCcmRB * b) >> 8;
    const int cg = (kCcmGR * r + kCcmGG * g + kCcmGB * b) >> 8;
    const int cb = (kCcmBR * r + kCcmBG * g + kCcmBB * b) >> 8;

    outR = gammaLut[clamp10(cr)];
    outG = gammaLut[clamp10(cg)];
    outB = gammaLut[clamp10(cb)];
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
    initGammaLut();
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
        // Slices 1..kNumHelpers run on helpers; slice 0 runs on the caller thread.
        // Round slice boundaries to even row numbers for 4:2:0 chroma row alignment.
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
    const int y1 = ((totalRows) / totalSlices) & ~1;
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

void Imx230Camera::initGammaLut() {
    // 10-bit linear [0..1023] -> 8-bit sRGB gamma (1/2.4 with linear toe).
    for (int i = 0; i < 1024; i++) {
        float x = static_cast<float>(i) / 959.0f;
        if (x > 1.0f) x = 1.0f;
        float y = (x <= 0.0031308f) ? (12.92f * x) : (1.055f * std::pow(x, 1.0f / 2.4f) - 0.055f);
        int v = static_cast<int>(y * 255.0f + 0.5f);
        mGammaLut[i] = clampU8(v);
    }
}

bool Imx230Camera::setupMediaPipeline() {
    int mfd = open("/dev/media0", O_RDWR);
    if (mfd < 0) {
        PLOG(ERROR) << "open /dev/media0";
        return false;
    }

    uint32_t ePhy = 0, eCsid = 0, eIspif = 0, eVfe = 0;
    std::string devPhy, devCsid, devIspif, devVfe, devVideo;
    std::string devBinner, devScaler, devPixelArray;

    struct media_entity_desc ent {};
    ent.id = MEDIA_ENT_ID_FLAG_NEXT;
    while (xioctl(mfd, MEDIA_IOC_ENUM_ENTITIES, &ent) == 0) {
        std::string name(ent.name);
        std::string dn = (ent.dev.major || ent.dev.minor)
                                 ? findDevNode(ent.dev.major, ent.dev.minor)
                                 : std::string();
        if (name == "msm_csiphy0") {
            ePhy = ent.id;
            devPhy = dn;
        } else if (name == "msm_csid0") {
            eCsid = ent.id;
            devCsid = dn;
        } else if (name == "msm_ispif0") {
            eIspif = ent.id;
            devIspif = dn;
        } else if (name == "msm_vfe0_rdi0") {
            eVfe = ent.id;
            devVfe = dn;
        } else if (name == "msm_vfe0_video0") {
            devVideo = dn;
        } else if (name.find("binner") != std::string::npos) {
            devBinner = dn;
        } else if (name.find("scaler") != std::string::npos) {
            devScaler = dn;
        } else if (name.find("pixel_array") != std::string::npos) {
            devPixelArray = dn;
        }
        ent.id |= MEDIA_ENT_ID_FLAG_NEXT;
    }

    if (!ePhy || !eCsid || !eIspif || !eVfe || devVideo.empty() || devScaler.empty() ||
        devPixelArray.empty()) {
        LOG(ERROR) << "incomplete CAMSS/IMX230 topology on /dev/media0";
        close(mfd);
        return false;
    }

    bool ok = setupLink(mfd, ePhy, 1, eCsid, 0, true) &&
              setupLink(mfd, eCsid, 1, eIspif, 0, true) &&
              setupLink(mfd, eIspif, 1, eVfe, 0, true);
    close(mfd);
    if (!ok) return false;

    // Configure true 2x2 hardware binning on smiapp binner (5344x4016 -> 2672x2008)
    // for full wide-angle field of view and 4x light-gathering sensitivity.
    uint32_t binW = 0, binH = 0, outW = 0, outH = 0;
    if (!devBinner.empty()) {
        setSubdevFmt(devBinner, 0, kFullW, kFullH, kMediaBusFmtSrggb12);
        setSubdevSelection(devBinner, 0, V4L2_SEL_TGT_COMPOSE, kRawW, kRawH, &binW, &binH);
        setSubdevFmt(devBinner, 1, kRawW, kRawH, kMediaBusFmtSrggb12);
        LOG(INFO) << "IMX230 binner 2x2 compose: " << binW << "x" << binH;
    }

    // Set scaler source format first so ccs switches from 10-bit to 12-bit before locking sink.
    if (!setSubdevFmt(devScaler, 1, kRawW, kRawH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(devScaler, 0, kRawW, kRawH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(devScaler, 1, kRawW, kRawH, kMediaBusFmtSrggb12, &outW, &outH) ||
        !setSubdevFmt(devPhy, 0, kRawW, kRawH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(devCsid, 0, kRawW, kRawH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(devIspif, 0, kRawW, kRawH, kMediaBusFmtSrggb12) ||
        !setSubdevFmt(devVfe, 0, kRawW, kRawH, kMediaBusFmtSrggb12)) {
        return false;
    }
    LOG(INFO) << "IMX230 scaler active output: " << outW << "x" << outH;

    // Prefer 336 MHz DDR (menu[3]): 336 MB/s stays well within CSID0's 266.67 MHz 16-bit bus clock
    // (600 MHz can overflow RDI0 on cold start) while still delivering >30 fps at 2672x2008.
    if (!setCtrlPath(devScaler, kCtrlLinkFreq, 3) && !setCtrlPath(devScaler, kCtrlLinkFreq, 1)) {
        setCtrlPath(devScaler, kCtrlLinkFreq, 8);
    }

    mPixelArrayFd = open(devPixelArray.c_str(), O_RDWR);
    if (mPixelArrayFd < 0) {
        PLOG(ERROR) << "open " << devPixelArray;
        return false;
    }
    setCtrlFd(mPixelArrayFd, kCtrlTestPattern, 0);
    applyExposureAndGain();

    mVideoFd = open(devVideo.c_str(), O_RDWR | O_NONBLOCK);
    if (mVideoFd < 0) {
        PLOG(ERROR) << "open " << devVideo;
        return false;
    }
    return true;
}

bool Imx230Camera::start() {
    if (mStreaming) return true;
    stop();

    mExposure = 1500;
    mGain = 128;
    mRGain = 1.45f;
    mBGain = 1.55f;
    mFrameCount = 0;
    mFpsWindowStartNs = bootTimeNs();
    mFpsWindowFrames = 0;

    if (!setupMediaPipeline()) {
        stop();
        return false;
    }

    struct v4l2_format fmt {};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = kRawW;
    fmt.fmt.pix_mp.height = kRawH;
    fmt.fmt.pix_mp.pixelformat = v4l2_fourcc('p', 'R', 'C', 'C');
    fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
    fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(mVideoFd, VIDIOC_S_FMT, &fmt) < 0) {
        PLOG(ERROR) << "VIDIOC_S_FMT";
        stop();
        return false;
    }

    struct v4l2_requestbuffers req {};
    req.count = kNumBufs;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(mVideoFd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        PLOG(ERROR) << "VIDIOC_REQBUFS";
        stop();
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
            stop();
            return false;
        }
        mBufs[i].len = pl.length;
        mBufs[i].ptr =
                mmap(nullptr, pl.length, PROT_READ | PROT_WRITE, MAP_SHARED, mVideoFd, pl.m.mem_offset);
        if (mBufs[i].ptr == MAP_FAILED) {
            mBufs[i].ptr = nullptr;
            PLOG(ERROR) << "mmap";
            stop();
            return false;
        }
        if (xioctl(mVideoFd, VIDIOC_QBUF, &b) < 0) {
            PLOG(ERROR) << "VIDIOC_QBUF";
            stop();
            return false;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(mVideoFd, VIDIOC_STREAMON, &type) < 0) {
        PLOG(ERROR) << "VIDIOC_STREAMON";
        stop();
        return false;
    }

    mStreaming = true;
    LOG(INFO) << "IMX230 streaming started (" << kRawW << "x" << kRawH << " pRCC, 2x2 binned)";
    return true;
}

void Imx230Camera::stop() {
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
    if (mPixelArrayFd >= 0) {
        close(mPixelArrayFd);
        mPixelArrayFd = -1;
    }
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

    if (++mFpsWindowFrames >= 60) {
        double dt = static_cast<double>(now - mFpsWindowStartNs) * 1e-9;
        if (dt > 0.0) {
            LOG(INFO) << "IMX230 rate: " << (mFpsWindowFrames / dt)
                      << " fps (exp=" << mExposure << ", gain=" << mGain << ")";
        }
        mFpsWindowStartNs = now;
        mFpsWindowFrames = 0;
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
}

int64_t Imx230Camera::exposureNs() const {
    return static_cast<int64_t>(mExposure) * 16000LL;
}

int32_t Imx230Camera::iso() const {
    float g = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(mGain));
    return static_cast<int32_t>(100.0f * g + 0.5f);
}

void Imx230Camera::update3A(const uint8_t* raw, size_t bytes, int32_t aeCompSteps,
                            bool aeLock, bool awbLock) {
    const int bpl = (kRawW * 3) / 2;
    if (bytes < static_cast<size_t>(bpl) * kRawH) return;

    mFrameCount++;
    if ((mFrameCount & 1) != 0) return;
    if (aeLock && awbLock) return;

    uint64_t sumR = 0, sumG = 0, sumB = 0;
    int count = 0;
    for (int qy = kQuadH / 10; qy < (kQuadH * 9) / 10; qy += 16) {
        for (int qx = kQuadW / 10; qx < (kQuadW * 9) / 10; qx += 16) {
            int r, g, b;
            readQuad(raw, bpl, qx, qy, r, g, b);
            sumR += std::max(0, r - kBlackLevel);
            sumG += std::max(0, g - kBlackLevel);
            sumB += std::max(0, b - kBlackLevel);
            count++;
        }
    }
    if (count == 0) return;

    const float meanR = static_cast<float>(sumR) / count;
    const float meanG = static_cast<float>(sumG) / count;
    const float meanB = static_cast<float>(sumB) / count;

    if (!awbLock && meanG > 12.0f && meanR > 4.0f && meanB > 4.0f) {
        float targetR = std::clamp(meanG / meanR, 0.85f, 2.4f);
        float targetB = std::clamp(meanG / meanB, 0.85f, 2.4f);
        mRGain = mRGain * 0.8f + targetR * 0.2f;
        mBGain = mBGain * 0.8f + targetB * 0.2f;
    }

    if (aeLock) return;

    // Target linear green ~190/959 (~0.20 linear -> middle gray), scaled by EV compensation.
    const int32_t clampedEv = std::clamp(aeCompSteps, -6, 6);
    const float targetG = std::clamp(190.0f * std::pow(2.0f, static_cast<float>(clampedEv) / 3.0f),
                                     35.0f, 520.0f);
    float curG = std::max(meanG, 1.0f);
    float ratio = targetG / curG;
    if (ratio > 0.88f && ratio < 1.14f) return;

    float step = std::clamp(1.0f + (ratio - 1.0f) * 0.45f, 0.5f, 1.8f);
    float gainLin = 512.0f / std::max(64.0f, 512.0f - static_cast<float>(mGain));
    float totalExp = static_cast<float>(mExposure) * gainLin * step;

    float newExp = std::clamp(totalExp, 10.0f, 1600.0f);
    float remGain = totalExp / newExp;
    if (remGain > 8.0f) {
        newExp = std::clamp(totalExp / 8.0f, 1600.0f, 2400.0f);
        remGain = totalExp / newExp;
    }
    remGain = std::clamp(remGain, 1.0f, 8.0f);

    mExposure = static_cast<int>(newExp + 0.5f);
    mGain = std::clamp(static_cast<int>(512.0f - 512.0f / remGain + 0.5f), 0, 448);
    applyExposureAndGain();
}

void Imx230Camera::renderToYCbCr(const uint8_t* raw, const android_ycbcr& dst, int dstW,
                                 int dstH) const {
    const int bpl = (kRawW * 3) / 2;

    int cropW = kQuadW;
    int cropH = kQuadH;
    if (dstW * kQuadH > dstH * kQuadW) {
        cropH = (kQuadW * dstH) / dstW;
    } else {
        cropW = (kQuadH * dstW) / dstH;
    }
    const int offX = (kQuadW - cropW) / 2;
    const int offY = (kQuadH - cropH) / 2;

    const int rGainQ8 = static_cast<int>(mRGain * 256.0f + 0.5f);
    const int bGainQ8 = static_cast<int>(mBGain * 256.0f + 0.5f);

    uint8_t* yBase = static_cast<uint8_t*>(dst.y);
    uint8_t* cbBase = static_cast<uint8_t*>(dst.cb);
    uint8_t* crBase = static_cast<uint8_t*>(dst.cr);
    const size_t yStride = dst.ystride;
    const size_t cStride = dst.cstride;
    const size_t cStep = dst.chroma_step;

    // Precompute source X byte offset table (qx * 3).
    std::vector<int> srcXOff(dstW);
    for (int x = 0; x < dstW; x++) {
        srcXOff[x] = (offX + (x * cropW) / dstW) * 3;
    }
    const int* xOff = srcXOff.data();
    const uint8_t* gammaLut = mGammaLut;

    parallelForRows(dstH, [&](int yStart, int yEnd) {
        for (int y = yStart; y < yEnd; y++) {
            const int qy = offY + (y * cropH) / dstH;
            const uint8_t* row0 = raw + (qy * 2) * bpl;
            const uint8_t* row1 = row0 + bpl;
            uint8_t* yOut = yBase + y * yStride;
            const bool writeChroma = ((y & 1) == 0);
            uint8_t* cbOut = writeChroma ? (cbBase + (y >> 1) * cStride) : nullptr;
            uint8_t* crOut = writeChroma ? (crBase + (y >> 1) * cStride) : nullptr;

            for (int x = 0; x < dstW; x++) {
                const int off = xOff[x];
                const uint8_t* p0 = row0 + off;
                const uint8_t* p1 = row1 + off;

                const int r = (static_cast<int>(p0[0]) << 4) | (p0[2] & 0x0F);
                const int gr = (static_cast<int>(p0[1]) << 4) | (p0[2] >> 4);
                const int gb = (static_cast<int>(p1[0]) << 4) | (p1[2] & 0x0F);
                const int b = (static_cast<int>(p1[1]) << 4) | (p1[2] >> 4);
                const int g = (gr + gb) >> 1;

                uint8_t R, G, B;
                processRgb(r, g, b, rGainQ8, bGainQ8, gammaLut, R, G, B);

                yOut[x] = clampU8((77 * R + 150 * G + 29 * B + 128) >> 8);
                if (writeChroma && ((x & 1) == 0)) {
                    const size_t ci = static_cast<size_t>(x >> 1) * cStep;
                    cbOut[ci] = clampU8(((-43 * R - 85 * G + 128 * B + 128) >> 8) + 128);
                    crOut[ci] = clampU8(((128 * R - 107 * G - 21 * B + 128) >> 8) + 128);
                }
            }
        }
    });
}

size_t Imx230Camera::renderToJpeg(const uint8_t* raw, int dstW, int dstH, int quality,
                                  int orientationDeg, uint8_t* dst, size_t maxDstBytes) const {
    const int bpl = (kRawW * 3) / 2;
    const int rGainQ8 = static_cast<int>(mRGain * 256.0f + 0.5f);
    const int bGainQ8 = static_cast<int>(mBGain * 256.0f + 0.5f);
    const uint8_t* gammaLut = mGammaLut;

    std::vector<uint8_t> rgb(static_cast<size_t>(dstW) * dstH * 3);

    if (dstW <= kQuadW && dstH <= kQuadH) {
        int cropW = kQuadW, cropH = kQuadH;
        if (dstW * kQuadH > dstH * kQuadW) {
            cropH = (kQuadW * dstH) / dstW;
        } else {
            cropW = (kQuadH * dstW) / dstH;
        }
        const int offX = (kQuadW - cropW) / 2;
        const int offY = (kQuadH - cropH) / 2;
        parallelForRows(dstH, [&](int yStart, int yEnd) {
            for (int y = yStart; y < yEnd; y++) {
                const int qy = offY + (y * cropH) / dstH;
                uint8_t* out = rgb.data() + static_cast<size_t>(y) * dstW * 3;
                for (int x = 0; x < dstW; x++) {
                    const int qx = offX + (x * cropW) / dstW;
                    int r, g, b;
                    readQuad(raw, bpl, qx, qy, r, g, b);
                    processRgb(r, g, b, rGainQ8, bGainQ8, gammaLut,
                               out[x * 3 + 0], out[x * 3 + 1], out[x * 3 + 2]);
                }
            }
        });
    } else {
        int cropW = kRawW, cropH = kRawH;
        if (dstW * kRawH > dstH * kRawW) {
            cropH = (kRawW * dstH) / dstW;
        } else {
            cropW = (kRawH * dstW) / dstH;
        }
        const int offX = ((kRawW - cropW) / 2) & ~1;
        const int offY = ((kRawH - cropH) / 2) & ~1;
        parallelForRows(dstH, [&](int yStart, int yEnd) {
            for (int y = yStart; y < yEnd; y++) {
                const int sy = std::clamp(offY + (y * cropH) / dstH, 1, kRawH - 2);
                const uint8_t* rPrev = raw + (sy - 1) * bpl;
                const uint8_t* rCurr = raw + sy * bpl;
                const uint8_t* rNext = raw + (sy + 1) * bpl;
                uint8_t* out = rgb.data() + static_cast<size_t>(y) * dstW * 3;
                for (int x = 0; x < dstW; x++) {
                    const int sx = std::clamp(offX + (x * cropW) / dstW, 1, kRawW - 2);
                    int r = 0, g = 0, b = 0;
                    const int phase = ((sy & 1) << 1) | (sx & 1);
                    if (phase == 0) {
                        r = unpackRaw12(rCurr, sx);
                        g = (unpackRaw12(rCurr, sx - 1) + unpackRaw12(rCurr, sx + 1) +
                             unpackRaw12(rPrev, sx) + unpackRaw12(rNext, sx)) >> 2;
                        b = (unpackRaw12(rPrev, sx - 1) + unpackRaw12(rPrev, sx + 1) +
                             unpackRaw12(rNext, sx - 1) + unpackRaw12(rNext, sx + 1)) >> 2;
                    } else if (phase == 1) {
                        g = unpackRaw12(rCurr, sx);
                        r = (unpackRaw12(rCurr, sx - 1) + unpackRaw12(rCurr, sx + 1)) >> 1;
                        b = (unpackRaw12(rPrev, sx) + unpackRaw12(rNext, sx)) >> 1;
                    } else if (phase == 2) {
                        g = unpackRaw12(rCurr, sx);
                        b = (unpackRaw12(rCurr, sx - 1) + unpackRaw12(rCurr, sx + 1)) >> 1;
                        r = (unpackRaw12(rPrev, sx) + unpackRaw12(rNext, sx)) >> 1;
                    } else {
                        b = unpackRaw12(rCurr, sx);
                        g = (unpackRaw12(rCurr, sx - 1) + unpackRaw12(rCurr, sx + 1) +
                             unpackRaw12(rPrev, sx) + unpackRaw12(rNext, sx)) >> 2;
                        r = (unpackRaw12(rPrev, sx - 1) + unpackRaw12(rPrev, sx + 1) +
                             unpackRaw12(rNext, sx - 1) + unpackRaw12(rNext, sx + 1)) >> 2;
                    }
                    processRgb(r, g, b, rGainQ8, bGainQ8, gammaLut,
                               out[x * 3 + 0], out[x * 3 + 1], out[x * 3 + 2]);
                }
            }
        });
    }

    const int deg = ((orientationDeg % 360) + 360) % 360;
    int encW = dstW;
    int encH = dstH;
    std::vector<uint8_t> rot;
    const uint8_t* srcRgb = rgb.data();
    if (deg == 90 || deg == 270) {
        encW = dstH;
        encH = dstW;
        rot.resize(rgb.size());
        for (int y = 0; y < dstH; y++) {
            for (int x = 0; x < dstW; x++) {
                int nx = (deg == 90) ? (dstH - 1 - y) : y;
                int ny = (deg == 90) ? x : (dstW - 1 - x);
                memcpy(&rot[(static_cast<size_t>(ny) * encW + nx) * 3],
                       &rgb[(static_cast<size_t>(y) * dstW + x) * 3], 3);
            }
        }
        srcRgb = rot.data();
    } else if (deg == 180) {
        rot.resize(rgb.size());
        for (int y = 0; y < dstH; y++) {
            for (int x = 0; x < dstW; x++) {
                memcpy(&rot[(static_cast<size_t>(dstH - 1 - y) * dstW + (dstW - 1 - x)) * 3],
                       &rgb[(static_cast<size_t>(y) * dstW + x) * 3], 3);
            }
        }
        srcRgb = rot.data();
    }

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

    while (cinfo.next_scanline < cinfo.image_height) {
        JSAMPROW row = const_cast<JSAMPROW>(
                srcRgb + static_cast<size_t>(cinfo.next_scanline) * encW * 3);
        jpeg_write_scanlines(&cinfo, &row, 1);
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
