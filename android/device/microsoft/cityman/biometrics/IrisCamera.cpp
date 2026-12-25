// SPDX-License-Identifier: Apache-2.0
// Lumia 950 XL (cityman): Siiri 850 nm NIR Iris camera + eye-safe PMI8994 IR LED controller.
#define LOG_TAG "CitymanIrisCam"

#include "IrisCamera.h"

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/media.h>
#include <linux/v4l2-subdev.h>
#include <linux/videodev2.h>
#include <log/log.h>
#include <poll.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/sysmacros.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <sstream>
#include <thread>
#if defined(__aarch64__)
#include <arm_neon.h>
#endif

namespace cityman::iris {

namespace {
constexpr int kSensorW = 1920;
constexpr int kSensorH = 1088;
constexpr int kOutW = kSensorW / 2;   // 960
constexpr int kOutH = kSensorH / 2;   // 544
constexpr uint32_t kMbusY10 = 0x200a; // MEDIA_BUS_FMT_Y10_1X10
constexpr int kNumBufs = 6;

constexpr const char* kIrLedBright = "/sys/class/leds/ir:iris/brightness";
constexpr const char* kIrLedCooldown = "/sys/class/leds/ir:iris/cooldown_ms";
constexpr const char* kIrLedFault = "/sys/class/leds/ir:iris/fault";
constexpr const char* kIndRedBright = "/sys/class/leds/red:indicator/brightness";
constexpr const char* kIndBlueBright = "/sys/class/leds/blue:indicator/brightness";

int xioctl(int fd, unsigned long req, void* arg) {
    int r;
    do {
        r = ioctl(fd, req, arg);
    } while (r == -1 && errno == EINTR);
    return r;
}

std::string findDevByMajMin(unsigned int maj, unsigned int min) {
    DIR* d = opendir("/dev");
    if (!d) return "";
    std::string found;
    while (auto* de = readdir(d)) {
        std::string p = std::string("/dev/") + de->d_name;
        struct stat st {};
        if (stat(p.c_str(), &st) == 0 && S_ISCHR(st.st_mode) &&
            major(st.st_rdev) == maj && minor(st.st_rdev) == min) {
            found = p;
            break;
        }
    }
    closedir(d);
    return found;
}

bool setSubdevFmt(const std::string& path, uint32_t pad, uint32_t w, uint32_t h, uint32_t code) {
    int fd = open(path.c_str(), O_RDWR);
    if (fd < 0) {
        ALOGE("open %s failed: %s", path.c_str(), strerror(errno));
        return false;
    }
    struct v4l2_subdev_format fmt {};
    fmt.which = V4L2_SUBDEV_FORMAT_ACTIVE;
    fmt.pad = pad;
    fmt.format.width = w;
    fmt.format.height = h;
    fmt.format.code = code;
    fmt.format.field = V4L2_FIELD_NONE;
    int r = xioctl(fd, VIDIOC_SUBDEV_S_FMT, &fmt);
    close(fd);
    if (r < 0) {
        ALOGE("VIDIOC_SUBDEV_S_FMT %s pad%u failed: %s", path.c_str(), pad, strerror(errno));
        return false;
    }
    return true;
}

bool setupLink(int mfd, uint32_t srcE, uint32_t srcP, uint32_t dstE, uint32_t dstP, bool en) {
    struct media_link_desc link {};
    link.source.entity = srcE;
    link.source.index = srcP;
    link.source.flags = MEDIA_PAD_FL_SOURCE;
    link.sink.entity = dstE;
    link.sink.index = dstP;
    link.sink.flags = MEDIA_PAD_FL_SINK;
    link.flags = en ? MEDIA_LNK_FL_ENABLED : 0;
    if (xioctl(mfd, MEDIA_IOC_SETUP_LINK, &link) < 0) {
        ALOGE("SETUP_LINK %u:%u -> %u:%u (%d) failed: %s",
              srcE, srcP, dstE, dstP, en ? 1 : 0, strerror(errno));
        return false;
    }
    return true;
}
}  // namespace

IrisCamera::IrisCamera() = default;

IrisCamera::~IrisCamera() {
    stop();
}

bool IrisCamera::writeSysfs(const std::string& path, const std::string& val) const {
    int fd = open(path.c_str(), O_WRONLY);
    if (fd < 0) return false;
    ssize_t n = write(fd, val.c_str(), val.size());
    close(fd);
    return n == static_cast<ssize_t>(val.size());
}

std::string IrisCamera::readSysfs(const std::string& path) const {
    std::ifstream ifs(path);
    if (!ifs.is_open()) return "";
    std::string s;
    std::getline(ifs, s);
    return s;
}

bool IrisCamera::probeHardware() {
    return discoverMediaPipeline();
}

bool IrisCamera::discoverMediaPipeline() {
    int mfd = open(mMediaDev.c_str(), O_RDWR);
    if (mfd < 0) {
        ALOGW("Cannot open %s: %s", mMediaDev.c_str(), strerror(errno));
        return false;
    }

    mSubdevSiiri.clear();
    mSubdevCsiphy2.clear();
    mSubdevCsid3.clear();
    mSubdevIspif3.clear();
    mSubdevVfe1Rdi0.clear();
    mVideoDev.clear();
    mEntCsiphy2 = mEntCsid3 = mEntIspif3 = mEntVfe1Rdi0 = 0;

    struct media_entity_desc ent {};
    for (uint32_t id = MEDIA_ENT_ID_FLAG_NEXT;;) {
        ent.id = id;
        if (xioctl(mfd, MEDIA_IOC_ENUM_ENTITIES, &ent) < 0) break;
        id = ent.id | MEDIA_ENT_ID_FLAG_NEXT;

        std::string name(ent.name);
        std::string dev = (ent.dev.major || ent.dev.minor)
                              ? findDevByMajMin(ent.dev.major, ent.dev.minor)
                              : "";
        if (name.rfind("siiri-ir", 0) == 0) {
            mSubdevSiiri = dev;
        } else if (name == "msm_csiphy2") {
            mSubdevCsiphy2 = dev;
            mEntCsiphy2 = ent.id;
        } else if (name == "msm_csid3") {
            mSubdevCsid3 = dev;
            mEntCsid3 = ent.id;
        } else if (name == "msm_ispif3") {
            mSubdevIspif3 = dev;
            mEntIspif3 = ent.id;
        } else if (name == "msm_vfe1_rdi0") {
            mSubdevVfe1Rdi0 = dev;
            mEntVfe1Rdi0 = ent.id;
        } else if (name == "msm_vfe1_video0") {
            mVideoDev = dev;
        }
    }
    close(mfd);

    bool ok = !mSubdevSiiri.empty() && !mSubdevCsiphy2.empty() && !mSubdevCsid3.empty() &&
              !mSubdevIspif3.empty() && !mSubdevVfe1Rdi0.empty() && !mVideoDev.empty();
    if (ok) {
        ALOGI("Discovered Iris pipeline: %s -> csiphy2(%u) -> csid3(%u) -> ispif3(%u) -> "
              "vfe1_rdi0(%u) -> %s",
              mSubdevSiiri.c_str(), mEntCsiphy2, mEntCsid3, mEntIspif3, mEntVfe1Rdi0,
              mVideoDev.c_str());
    } else {
        ALOGW("Incomplete Iris pipeline (siiri=%s video=%s)",
              mSubdevSiiri.c_str(), mVideoDev.c_str());
    }
    return ok;
}

bool IrisCamera::setupMediaLinksAndFormats() {
    int mfd = open(mMediaDev.c_str(), O_RDWR);
    if (mfd < 0) return false;
    bool ok = setupLink(mfd, mEntCsiphy2, 1, mEntCsid3, 0, true) &&
              setupLink(mfd, mEntCsid3, 1, mEntIspif3, 0, true) &&
              setupLink(mfd, mEntIspif3, 1, mEntVfe1Rdi0, 0, true);
    close(mfd);
    if (!ok) return false;

    return setSubdevFmt(mSubdevCsiphy2, 0, kSensorW, kSensorH, kMbusY10) &&
           setSubdevFmt(mSubdevCsid3, 0, kSensorW, kSensorH, kMbusY10) &&
           setSubdevFmt(mSubdevIspif3, 0, kSensorW, kSensorH, kMbusY10) &&
           setSubdevFmt(mSubdevVfe1Rdi0, 0, kSensorW, kSensorH, kMbusY10);
}

bool IrisCamera::start() {
    if (mStreaming) return true;
    if (mVideoDev.empty() && !discoverMediaPipeline()) return false;
    if (!setupMediaLinksAndFormats()) return false;

    mSiiriFd = open(mSubdevSiiri.c_str(), O_RDWR);
    setExposureGain(mExposure, mGain);

    mVideoFd = open(mVideoDev.c_str(), O_RDWR | O_NONBLOCK);
    if (mVideoFd < 0) {
        ALOGE("open %s failed: %s", mVideoDev.c_str(), strerror(errno));
        stop();
        return false;
    }

    struct v4l2_format fmt {};
    fmt.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    fmt.fmt.pix_mp.width = kSensorW;
    fmt.fmt.pix_mp.height = kSensorH;
    fmt.fmt.pix_mp.pixelformat = V4L2_PIX_FMT_Y10P;
    fmt.fmt.pix_mp.field = V4L2_FIELD_NONE;
    fmt.fmt.pix_mp.num_planes = 1;
    if (xioctl(mVideoFd, VIDIOC_S_FMT, &fmt) < 0) {
        ALOGE("VIDIOC_S_FMT Y10P failed: %s", strerror(errno));
        stop();
        return false;
    }

    struct v4l2_requestbuffers req {};
    req.count = kNumBufs;
    req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    req.memory = V4L2_MEMORY_MMAP;
    if (xioctl(mVideoFd, VIDIOC_REQBUFS, &req) < 0 || req.count < 2) {
        ALOGE("VIDIOC_REQBUFS failed: %s", strerror(errno));
        stop();
        return false;
    }

    mBufs.resize(req.count);
    for (uint32_t i = 0; i < req.count; i++) {
        struct v4l2_plane plane {};
        struct v4l2_buffer buf {};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.index = i;
        buf.length = 1;
        buf.m.planes = &plane;
        if (xioctl(mVideoFd, VIDIOC_QUERYBUF, &buf) < 0) {
            stop();
            return false;
        }
        void* p = mmap(nullptr, plane.length, PROT_READ | PROT_WRITE, MAP_SHARED,
                       mVideoFd, plane.m.mem_offset);
        if (p == MAP_FAILED) {
            stop();
            return false;
        }
        mBufs[i] = {p, plane.length};
        if (xioctl(mVideoFd, VIDIOC_QBUF, &buf) < 0) {
            stop();
            return false;
        }
    }

    enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    if (xioctl(mVideoFd, VIDIOC_STREAMON, &type) < 0) {
        ALOGE("VIDIOC_STREAMON failed: %s", strerror(errno));
        stop();
        return false;
    }

    mStreaming = true;
    return true;
}

void IrisCamera::stop() {
    setIrIlluminator(false, 0);
    setIndicatorLed(false);

    if (mVideoFd >= 0) {
        if (mStreaming) {
            enum v4l2_buf_type type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
            xioctl(mVideoFd, VIDIOC_STREAMOFF, &type);
        }
        for (auto& b : mBufs) {
            if (b.ptr && b.ptr != MAP_FAILED) munmap(b.ptr, b.len);
        }
        mBufs.clear();
        struct v4l2_requestbuffers req {};
        req.count = 0;
        req.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        req.memory = V4L2_MEMORY_MMAP;
        xioctl(mVideoFd, VIDIOC_REQBUFS, &req);
        close(mVideoFd);
        mVideoFd = -1;
    }
    if (mSiiriFd >= 0) {
        close(mSiiriFd);
        mSiiriFd = -1;
    }
    mStreaming = false;
}

void IrisCamera::setExposureGain(int exposureLines, int analogueGain) {
    int newExp = std::clamp(exposureLines, 20, 1100);
    int newGain = std::clamp(analogueGain, 56, 448);
    if (mStreaming && newExp == mExposure && newGain == mGain) return;
    mExposure = newExp;
    mGain = newGain;
    if (mSiiriFd < 0) return;

    struct v4l2_control ctrl {};
    ctrl.id = V4L2_CID_EXPOSURE;
    ctrl.value = mExposure;
    xioctl(mSiiriFd, VIDIOC_S_CTRL, &ctrl);

    ctrl.id = V4L2_CID_ANALOGUE_GAIN;
    ctrl.value = mGain;
    xioctl(mSiiriFd, VIDIOC_S_CTRL, &ctrl);
}

int IrisCamera::drainFrames(int maxDrain) {
    if (!mStreaming || mVideoFd < 0) return 0;
    int drained = 0;
    while (drained < maxDrain) {
        struct pollfd pfd {};
        pfd.fd = mVideoFd;
        pfd.events = POLLIN;
        if (poll(&pfd, 1, 0) <= 0) break;

        struct v4l2_plane plane {};
        struct v4l2_buffer buf {};
        buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
        buf.memory = V4L2_MEMORY_MMAP;
        buf.length = 1;
        buf.m.planes = &plane;
        if (xioctl(mVideoFd, VIDIOC_DQBUF, &buf) < 0) break;
        xioctl(mVideoFd, VIDIOC_QBUF, &buf);
        drained++;
    }
    return drained;
}

bool IrisCamera::grabFrame(IrFrame& out, int timeoutMs) {
    if (!mStreaming || mVideoFd < 0) return false;

    struct pollfd pfd {};
    pfd.fd = mVideoFd;
    pfd.events = POLLIN;
    int pr = poll(&pfd, 1, timeoutMs);
    if (pr <= 0) return false;

    struct v4l2_plane plane {};
    struct v4l2_buffer buf {};
    buf.type = V4L2_BUF_TYPE_VIDEO_CAPTURE_MPLANE;
    buf.memory = V4L2_MEMORY_MMAP;
    buf.length = 1;
    buf.m.planes = &plane;
    if (xioctl(mVideoFd, VIDIOC_DQBUF, &buf) < 0) return false;

    const auto* src = static_cast<const uint8_t*>(mBufs[buf.index].ptr);
    const size_t stride = kSensorW * 10 / 8; // 2400 bytes/line for Y10P

    out.width = kOutW;
    out.height = kOutH;
    out.y8.resize(static_cast<size_t>(kOutW) * kOutH);

    // Fast integer Y10P 2x2 downsample (4 pixels per 5 bytes; first 4 bytes are top 8 MSBs)
    // so VFE1 RDI0 gets its buffer back via VIDIOC_QBUF in ~2 ms with zero underruns.
    uint64_t sum = 0;
    uint64_t sumSq = 0;
    for (int y = 0; y < kOutH; y++) {
        const uint8_t* r0 = src + static_cast<size_t>(y * 2) * stride;
        const uint8_t* r1 = r0 + stride;
        uint8_t* dst = out.y8.data() + static_cast<size_t>(y) * kOutW;
        uint32_t rowSum = 0;
        uint32_t rowSumSq = 0;
        for (int gx = 0; gx < kSensorW / 4; gx++) {
            const uint8_t* p0 = r0 + gx * 5;
            const uint8_t* p1 = r1 + gx * 5;
            uint32_t v0 = (static_cast<uint32_t>(p0[0]) + p0[1] + p1[0] + p1[1] + 2u) >> 2;
            uint32_t v1 = (static_cast<uint32_t>(p0[2]) + p0[3] + p1[2] + p1[3] + 2u) >> 2;
            dst[gx * 2] = static_cast<uint8_t>(v0);
            dst[gx * 2 + 1] = static_cast<uint8_t>(v1);
            rowSum += v0 + v1;
            rowSumSq += v0 * v0 + v1 * v1;
        }
        sum += rowSum;
        sumSq += rowSumSq;
    }

    xioctl(mVideoFd, VIDIOC_QBUF, &buf);

    double n = static_cast<double>(kOutW) * kOutH;
    out.meanLuma = static_cast<float>(static_cast<double>(sum) / n);
    double var = std::max(0.0, (static_cast<double>(sumSq) / n) -
                               (static_cast<double>(out.meanLuma) * out.meanLuma));
    out.stdDev = static_cast<float>(std::sqrt(var));
    return true;
}

bool IrisCamera::setIrIlluminator(bool on, int level) {
    if (!on) {
        writeSysfs(kIrLedBright, "0");
        mIrOn = false;
        return true;
    }
    int clamped = std::clamp(level, 1, 10);
    bool ok = writeSysfs(kIrLedBright, std::to_string(clamped));
    mIrOn = ok;
    return ok;
}

int IrisCamera::getIrCooldownMs() const {
    std::string s = readSysfs(kIrLedCooldown);
    return s.empty() ? 0 : std::atoi(s.c_str());
}

bool IrisCamera::waitIrCooldown(int maxWaitMs) const {
    int waited = 0;
    while (waited < maxWaitMs) {
        int cd = getIrCooldownMs();
        if (cd <= 0) return true;
        int step = std::min(cd + 15, std::min(100, maxWaitMs - waited));
        std::this_thread::sleep_for(std::chrono::milliseconds(step));
        waited += step;
    }
    return getIrCooldownMs() <= 0;
}

std::string IrisCamera::getIrFaultHex() const {
    std::string s = readSysfs(kIrLedFault);
    return s.empty() ? "n/a" : s;
}

void IrisCamera::setIndicatorLed(bool on) {
    mIndicatorOn = on;
    // W10M CAMT lights PMI8994 RGB sink BIT(5) (blue:indicator in DT) at ~25% duty;
    // also drive red:indicator if present as fallback.
    std::string v = on ? "64" : "0";
    if (!writeSysfs(kIndBlueBright, v)) {
        writeSysfs(kIndRedBright, v);
    }
}

std::string IrisCamera::statusSummary() const {
    std::ostringstream os;
    os << "siiri=" << (mSubdevSiiri.empty() ? "missing" : mSubdevSiiri)
       << " video=" << (mVideoDev.empty() ? "missing" : mVideoDev)
       << " streaming=" << (mStreaming ? 1 : 0)
       << " ir_fault=" << getIrFaultHex()
       << " ir_cooldown_ms=" << getIrCooldownMs();
    return os.str();
}

}  // namespace cityman::iris
