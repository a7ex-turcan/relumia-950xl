/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "cityman-gnss"

#include "QmiLocClient.h"

#include <android-base/logging.h>
#include <arpa/inet.h>
#include <errno.h>
#include <linux/qrtr.h>
#include <poll.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

#include <algorithm>
#include <cmath>
#include <cstring>

namespace aidl::android::hardware::gnss::implementation {
namespace {

constexpr uint8_t kQmiFlagRequest = 0x00;
constexpr uint8_t kQmiFlagResponse = 0x02;
constexpr uint8_t kQmiFlagIndication = 0x04;

// QMI_LOC v2 message IDs
constexpr uint16_t kMsgRegEvents = 0x0021;
constexpr uint16_t kMsgStart = 0x0022;
constexpr uint16_t kMsgStop = 0x0023;
constexpr uint16_t kMsgEventPositionReport = 0x0024;
constexpr uint16_t kMsgEventGnssSvInfo = 0x0025;
constexpr uint16_t kMsgEventNmea = 0x0026;
constexpr uint16_t kMsgEventInjectTimeReq = 0x0028;
constexpr uint16_t kMsgEventEngineState = 0x002B;
constexpr uint16_t kMsgEventFixSessionState = 0x002C;
constexpr uint16_t kMsgInjectUtcTime = 0x0038;
constexpr uint16_t kMsgInjectPosition = 0x0039;
constexpr uint16_t kMsgSetEngineLock = 0x003A;
constexpr uint16_t kMsgDeleteAssistData = 0x0044;
constexpr uint16_t kMsgSetOperationMode = 0x004A;

int64_t nowRealtimeMs() {
    struct timespec ts {};
    clock_gettime(CLOCK_REALTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000LL + ts.tv_nsec / 1000000LL;
}

int64_t nowBoottimeNs() {
    struct timespec ts {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000000000LL + ts.tv_nsec;
}

void appendTlv(std::vector<uint8_t>& out, uint8_t type, const void* val, uint16_t len) {
    out.push_back(type);
    out.push_back(static_cast<uint8_t>(len & 0xFF));
    out.push_back(static_cast<uint8_t>((len >> 8) & 0xFF));
    const auto* p = static_cast<const uint8_t*>(val);
    out.insert(out.end(), p, p + len);
}

template <typename T>
void appendTlvPod(std::vector<uint8_t>& out, uint8_t type, const T& val) {
    appendTlv(out, type, &val, static_cast<uint16_t>(sizeof(T)));
}

const uint8_t* findTlv(const uint8_t* buf, size_t len, uint8_t type, uint16_t* outLen) {
    size_t i = 0;
    while (i + 3 <= len) {
        uint8_t t = buf[i];
        uint16_t l = static_cast<uint16_t>(buf[i + 1]) | (static_cast<uint16_t>(buf[i + 2]) << 8);
        if (i + 3 + l > len) break;
        if (t == type) {
            if (outLen) *outLen = l;
            return buf + i + 3;
        }
        i += 3 + l;
    }
    return nullptr;
}

template <typename T>
bool readTlvPod(const uint8_t* buf, size_t len, uint8_t type, T* out) {
    uint16_t l = 0;
    const uint8_t* p = findTlv(buf, len, type, &l);
    if (!p || l < sizeof(T)) return false;
    std::memcpy(out, p, sizeof(T));
    return true;
}

struct __attribute__((packed)) QmiLocSvInfoWire {
    uint32_t validMask;
    uint32_t system;
    uint16_t gnssSvId;
    uint8_t health;
    uint32_t svStatus;
    uint8_t svInfoMask;
    float elevation;
    float azimuth;
    float snr;
};
static_assert(sizeof(QmiLocSvInfoWire) == 28, "qmiLocSvInfoStructT_v02 must be 28 bytes");

}  // namespace

QmiLocClient::QmiLocClient() = default;

QmiLocClient::~QmiLocClient() {
    stopClient();
}

void QmiLocClient::startClient(Callbacks cbs) {
    stopClient();
    {
        std::lock_guard<std::mutex> l(mLock);
        mCbs = std::move(cbs);
    }
    mRunning.store(true);
    mReader = std::thread(&QmiLocClient::readerLoop, this);
}

void QmiLocClient::stopClient() {
    mRunning.store(false);
    if (mSock >= 0) {
        shutdown(mSock, SHUT_RDWR);
        close(mSock);
        mSock = -1;
    }
    if (mReader.joinable()) {
        mReader.join();
    }
    mConnected.store(false);
}

bool QmiLocClient::openQrtrSocket() {
    int fd = socket(AF_QIPCRTR, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (fd < 0) {
        return false;
    }
    struct sockaddr_qrtr sq {};
    socklen_t sl = sizeof(sq);
    if (getsockname(fd, reinterpret_cast<struct sockaddr*>(&sq), &sl) == 0) {
        mLocalNode = sq.sq_node;
    } else {
        mLocalNode = 1;
    }
    mSock = fd;
    return true;
}

void QmiLocClient::sendLookup() {
    if (mSock < 0) return;
    struct qrtr_ctrl_pkt pkt {};
    pkt.cmd = htole32(QRTR_TYPE_NEW_LOOKUP);
    pkt.server.service = htole32(kServiceLoc);
    pkt.server.instance = 0;

    struct sockaddr_qrtr dst {};
    dst.sq_family = AF_QIPCRTR;
    dst.sq_node = mLocalNode;
    dst.sq_port = QRTR_PORT_CTRL;

    if (sendto(mSock, &pkt, sizeof(pkt), 0, reinterpret_cast<struct sockaddr*>(&dst), sizeof(dst)) <
        0) {
        PLOG(WARNING) << "QRTR NEW_LOOKUP for QMI_LOC failed";
    }
}

void QmiLocClient::readerLoop() {
    std::vector<uint8_t> buf(4096);
    while (mRunning.load()) {
        if (mSock < 0) {
            if (!openQrtrSocket()) {
                // qrtr kernel module may not be loaded yet during early boot; retry quietly.
                std::this_thread::sleep_for(std::chrono::seconds(2));
                continue;
            }
            LOG(INFO) << "AF_QIPCRTR socket open (localNode=" << mLocalNode
                      << "), subscribing to QMI_LOC (service " << kServiceLoc << ")";
            sendLookup();
        }

        struct pollfd pfd {};
        pfd.fd = mSock;
        pfd.events = POLLIN;
        int pr = poll(&pfd, 1, 2000);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) {
            // QRTR_TYPE_NEW_LOOKUP is a persistent subscription in net/qrtr/ns.c;
            // never re-send on timeout or the kernel hits QRTR_MAX_LOOKUPS spam.
            continue;
        }

        struct sockaddr_qrtr src {};
        socklen_t sl = sizeof(src);
        ssize_t n = recvfrom(mSock, buf.data(), buf.size(), 0,
                             reinterpret_cast<struct sockaddr*>(&src), &sl);
        if (n <= 0) {
            if (n < 0 && errno == EINTR) continue;
            if (!mRunning.load()) break;
            onServiceDown();
            close(mSock);
            mSock = -1;
            std::this_thread::sleep_for(std::chrono::seconds(1));
            continue;
        }

        if (src.sq_port == QRTR_PORT_CTRL) {
            if (static_cast<size_t>(n) < sizeof(struct qrtr_ctrl_pkt)) continue;
            struct qrtr_ctrl_pkt pkt {};
            std::memcpy(&pkt, buf.data(), sizeof(pkt));
            uint32_t cmd = le32toh(pkt.cmd);
            uint32_t svc = le32toh(pkt.server.service);
            uint32_t node = le32toh(pkt.server.node);
            uint32_t port = le32toh(pkt.server.port);
            if (cmd == QRTR_TYPE_NEW_SERVER && svc == kServiceLoc && port != 0) {
                onServiceUp(node, port);
            } else if (cmd == QRTR_TYPE_DEL_SERVER && svc == kServiceLoc) {
                onServiceDown();
            }
            continue;
        }

        handleQmiPacket(buf.data(), static_cast<size_t>(n));
    }
}

void QmiLocClient::onServiceUp(uint32_t node, uint32_t port) {
    bool wantStart = false;
    {
        std::lock_guard<std::mutex> l(mLock);
        if (mConnected.load() && mLocNode == node && mLocPort == port) return;
        mLocNode = node;
        mLocPort = port;
        mConnected.store(true);
        wantStart = mWantSession;
    }
    LOG(INFO) << "QMI_LOC v2 service online at QRTR node=" << node << " port=" << port;

    // 1. Register for position, SV, NMEA, inject-time-request, engine & session events.
    std::vector<uint8_t> regTlv;
    uint64_t mask = kEventMask;
    appendTlvPod(regTlv, 0x01, mask);
    sendQmiReq(kMsgRegEvents, regTlv);

    // 2. Ensure GNSS engine is unlocked (1 = NONE).
    std::vector<uint8_t> lockTlv;
    uint32_t lockNone = 1;
    appendTlvPod(lockTlv, 0x01, lockNone);
    sendQmiReq(kMsgSetEngineLock, lockTlv);

    // 3. Set STANDALONE operation mode (4 = STANDALONE in QMI_LOC v2, NOT 1!).
    std::vector<uint8_t> modeTlv;
    uint32_t opStandalone = 4;
    appendTlvPod(modeTlv, 0x01, opStandalone);
    sendQmiReq(kMsgSetOperationMode, modeTlv);

    // 4. Inject system UTC time if valid (>= 2024-01-01) to speed up cold-start TTFF.
    int64_t nowMs = nowRealtimeMs();
    if (nowMs > 1704067200000LL) {
        injectUtcTime(nowMs, 2000, 1);
    }

    if (wantStart) {
        startSession();
    }
}

void QmiLocClient::onServiceDown() {
    if (!mConnected.exchange(false)) return;
    LOG(WARNING) << "QMI_LOC v2 service went offline";
    Callbacks cbs;
    {
        std::lock_guard<std::mutex> l(mLock);
        mUsedSvIds.clear();
        cbs = mCbs;
    }
    if (cbs.onStatus) {
        cbs.onStatus(IGnssCallback::GnssStatusValue::ENGINE_OFF);
    }
}

bool QmiLocClient::sendQmiReq(uint16_t msgId, const std::vector<uint8_t>& tlvs) {
    if (!mConnected.load() || mSock < 0) return false;
    uint32_t node = 0, port = 0;
    uint16_t txn = 1;
    {
        std::lock_guard<std::mutex> l(mLock);
        node = mLocNode;
        port = mLocPort;
        txn = mNextTxn++;
        if (mNextTxn == 0) mNextTxn = 1;
    }

    std::vector<uint8_t> pkt(7 + tlvs.size());
    pkt[0] = kQmiFlagRequest;
    pkt[1] = static_cast<uint8_t>(txn & 0xFF);
    pkt[2] = static_cast<uint8_t>((txn >> 8) & 0xFF);
    pkt[3] = static_cast<uint8_t>(msgId & 0xFF);
    pkt[4] = static_cast<uint8_t>((msgId >> 8) & 0xFF);
    uint16_t tlen = static_cast<uint16_t>(tlvs.size());
    pkt[5] = static_cast<uint8_t>(tlen & 0xFF);
    pkt[6] = static_cast<uint8_t>((tlen >> 8) & 0xFF);
    if (!tlvs.empty()) {
        std::memcpy(pkt.data() + 7, tlvs.data(), tlvs.size());
    }

    struct sockaddr_qrtr dst {};
    dst.sq_family = AF_QIPCRTR;
    dst.sq_node = node;
    dst.sq_port = port;
    ssize_t sent = sendto(mSock, pkt.data(), pkt.size(), 0,
                          reinterpret_cast<struct sockaddr*>(&dst), sizeof(dst));
    if (sent < 0) {
        PLOG(WARNING) << "sendQmiReq msg=0x" << std::hex << msgId << std::dec;
        return false;
    }
    return true;
}

void QmiLocClient::setPositionMode(uint32_t recurrence, uint32_t accuracyLevel,
                                   uint32_t minIntervalMs) {
    {
        std::lock_guard<std::mutex> l(mLock);
        mRecurrence = recurrence;
        mAccuracyLevel = accuracyLevel;
        mMinIntervalMs = std::max<uint32_t>(minIntervalMs, 1000U);
    }
    if (mConnected.load()) {
        std::vector<uint8_t> modeTlv;
        uint32_t opStandalone = 4;
        appendTlvPod(modeTlv, 0x01, opStandalone);
        sendQmiReq(kMsgSetOperationMode, modeTlv);
    }
}

bool QmiLocClient::startSession() {
    uint32_t rec, acc, iv;
    {
        std::lock_guard<std::mutex> l(mLock);
        mWantSession = true;
        rec = mRecurrence;
        acc = mAccuracyLevel;
        iv = mMinIntervalMs;
    }
    if (!mConnected.load()) {
        LOG(INFO) << "startSession deferred until QMI_LOC service comes online";
        return true;
    }

    int64_t nowMs = nowRealtimeMs();
    if (nowMs > 1704067200000LL) {
        injectUtcTime(nowMs, 2000, 1);
    }

    std::vector<uint8_t> tlvs;
    uint8_t sid = kSessionId;
    uint32_t interState = 2;  // 2 = DISABLE rough intermediate reports
    appendTlvPod(tlvs, 0x01, sid);
    appendTlvPod(tlvs, 0x10, rec);
    appendTlvPod(tlvs, 0x11, acc);
    appendTlvPod(tlvs, 0x12, interState);
    appendTlvPod(tlvs, 0x13, iv);
    LOG(INFO) << "QMI_LOC_START_REQ (recurrence=" << rec << ", acc=" << acc << ", interval=" << iv
              << " ms)";
    return sendQmiReq(kMsgStart, tlvs);
}

bool QmiLocClient::stopSession() {
    {
        std::lock_guard<std::mutex> l(mLock);
        mWantSession = false;
        mUsedSvIds.clear();
    }
    if (!mConnected.load()) return true;
    std::vector<uint8_t> tlvs;
    uint8_t sid = kSessionId;
    appendTlvPod(tlvs, 0x01, sid);
    LOG(INFO) << "QMI_LOC_STOP_REQ";
    return sendQmiReq(kMsgStop, tlvs);
}

void QmiLocClient::setSvStatusEnabled(bool enable) {
    std::lock_guard<std::mutex> l(mLock);
    mSvEnabled = enable;
}

void QmiLocClient::setNmeaEnabled(bool enable) {
    std::lock_guard<std::mutex> l(mLock);
    mNmeaEnabled = enable;
}

bool QmiLocClient::injectUtcTime(int64_t utcMs, uint32_t uncertaintyMs, int32_t timeSource) {
    if (!mConnected.load() || utcMs <= 0) return false;
    std::vector<uint8_t> tlvs;
    uint64_t t = static_cast<uint64_t>(utcMs);
    appendTlvPod(tlvs, 0x01, t);
    appendTlvPod(tlvs, 0x02, uncertaintyMs);
    appendTlvPod(tlvs, 0x10, timeSource);
    return sendQmiReq(kMsgInjectUtcTime, tlvs);
}

bool QmiLocClient::injectPosition(double lat, double lon, float horUncM, bool hasAlt,
                                  float altEllipM, int64_t utcMs) {
    if (!mConnected.load()) return false;
    std::vector<uint8_t> tlvs;
    appendTlvPod(tlvs, 0x10, lat);
    appendTlvPod(tlvs, 0x11, lon);
    if (horUncM > 0.0f) {
        appendTlvPod(tlvs, 0x12, horUncM);
    }
    if (hasAlt) {
        appendTlvPod(tlvs, 0x15, altEllipM);
    }
    if (utcMs > 0) {
        uint64_t t = static_cast<uint64_t>(utcMs);
        appendTlvPod(tlvs, 0x1B, t);
    }
    return sendQmiReq(kMsgInjectPosition, tlvs);
}

bool QmiLocClient::deleteAidingData(int32_t aidingDataFlags) {
    if (!mConnected.load()) return false;
    std::vector<uint8_t> tlvs;
    uint8_t delAll = (aidingDataFlags == 0xFFFF) ? 1 : 0;
    appendTlvPod(tlvs, 0x01, delAll);
    if (!delAll) {
        uint64_t gnssMask = 0;
        if (aidingDataFlags & 0x0001) gnssMask |= 0x0001ULL;  // EPHEMERIS
        if (aidingDataFlags & 0x0002) gnssMask |= 0x0002ULL;  // ALMANAC
        if (aidingDataFlags & 0x0004) gnssMask |= 0x0004ULL;  // POSITION
        if (aidingDataFlags & 0x0008) gnssMask |= 0x0008ULL;  // TIME
        if (aidingDataFlags & 0x0010) gnssMask |= 0x0010ULL;  // IONO
        if (aidingDataFlags & 0x0020) gnssMask |= 0x0020ULL;  // UTC
        if (aidingDataFlags & 0x0040) gnssMask |= 0x0040ULL;  // HEALTH
        if (gnssMask) appendTlvPod(tlvs, 0x11, gnssMask);
    }
    return sendQmiReq(kMsgDeleteAssistData, tlvs);
}

void QmiLocClient::handleQmiPacket(const uint8_t* data, size_t len) {
    if (len < 7) return;
    uint8_t flags = data[0];
    uint16_t msgId = static_cast<uint16_t>(data[3]) | (static_cast<uint16_t>(data[4]) << 8);
    uint16_t tlvLen = static_cast<uint16_t>(data[5]) | (static_cast<uint16_t>(data[6]) << 8);
    if (7 + tlvLen > len) return;
    const uint8_t* tlvs = data + 7;

    if (flags == kQmiFlagResponse) {
        uint16_t rlen = 0;
        const uint8_t* r = findTlv(tlvs, tlvLen, 0x02, &rlen);
        if (r && rlen >= 4) {
            uint16_t res = static_cast<uint16_t>(r[0]) | (static_cast<uint16_t>(r[1]) << 8);
            uint16_t err = static_cast<uint16_t>(r[2]) | (static_cast<uint16_t>(r[3]) << 8);
            if (res != 0) {
                LOG(WARNING) << "QMI_LOC RESP msg=0x" << std::hex << msgId << " err=0x" << err
                             << std::dec;
            }
        }
        return;
    }

    if (flags != kQmiFlagIndication) return;

    switch (msgId) {
        case kMsgEventPositionReport:
            handlePositionReport(tlvs, tlvLen);
            break;
        case kMsgEventGnssSvInfo:
            handleSvInfo(tlvs, tlvLen);
            break;
        case kMsgEventNmea:
            handleNmea(tlvs, tlvLen);
            break;
        case kMsgEventInjectTimeReq: {
            int64_t nowMs = nowRealtimeMs();
            if (nowMs > 1704067200000LL) {
                injectUtcTime(nowMs, 2000, 1);
            }
            Callbacks cbs;
            {
                std::lock_guard<std::mutex> l(mLock);
                cbs = mCbs;
            }
            if (cbs.onRequestTime) cbs.onRequestTime();
            break;
        }
        case kMsgEventEngineState:
            handleEngineState(tlvs, tlvLen);
            break;
        case kMsgEventFixSessionState:
            handleFixSessionState(tlvs, tlvLen);
            break;
        case kMsgSetOperationMode:
        case kMsgInjectUtcTime:
        case kMsgSetEngineLock: {
            uint32_t st = 0;
            if (readTlvPod(tlvs, tlvLen, 0x01, &st) && st != 0) {
                LOG(WARNING) << "QMI_LOC async IND msg=0x" << std::hex << msgId << " status=" << std::dec
                             << st;
            }
            break;
        }
        default:
            break;
    }
}

void QmiLocClient::handlePositionReport(const uint8_t* tlvs, size_t len) {
    uint32_t status = 99;
    if (!readTlvPod(tlvs, len, 0x01, &status)) return;

    // Always update cached gnssSvUsedList (TLV 0x2C: u8 count + u16[count]) even on intermediate.
    uint16_t ulLen = 0;
    const uint8_t* ul = findTlv(tlvs, len, 0x2C, &ulLen);
    if (ul && ulLen >= 1) {
        uint8_t cnt = ul[0];
        if (static_cast<size_t>(1 + cnt * 2) <= ulLen) {
            std::lock_guard<std::mutex> l(mLock);
            mUsedSvIds.clear();
            for (uint8_t i = 0; i < cnt; i++) {
                uint16_t sv = static_cast<uint16_t>(ul[1 + i * 2]) |
                              (static_cast<uint16_t>(ul[2 + i * 2]) << 8);
                mUsedSvIds.insert(sv);
            }
        }
    }

    // Only deliver final fixes (status == 0 SUCCESS) to Android LocationManager.
    if (status != 0) return;

    double lat = 0.0, lon = 0.0;
    if (!readTlvPod(tlvs, len, 0x10, &lat) || !readTlvPod(tlvs, len, 0x11, &lon)) return;
    if (!std::isfinite(lat) || !std::isfinite(lon)) return;

    GnssLocation loc {};
    loc.gnssLocationFlags = GnssLocation::HAS_LAT_LONG;
    loc.latitudeDegrees = lat;
    loc.longitudeDegrees = lon;

    float f = 0.0f;
    if (readTlvPod(tlvs, len, 0x12, &f) && std::isfinite(f)) {
        loc.horizontalAccuracyMeters = f;
        loc.gnssLocationFlags |= GnssLocation::HAS_HORIZONTAL_ACCURACY;
    }
    // TLV 0x1A = WGS-84 ellipsoid altitude (Android's GnssLocation specification)
    if (readTlvPod(tlvs, len, 0x1A, &f) && std::isfinite(f)) {
        loc.altitudeMeters = f;
        loc.gnssLocationFlags |= GnssLocation::HAS_ALTITUDE;
    }
    if (readTlvPod(tlvs, len, 0x1C, &f) && std::isfinite(f)) {
        loc.verticalAccuracyMeters = f;
        loc.gnssLocationFlags |= GnssLocation::HAS_VERTICAL_ACCURACY;
    }
    if (readTlvPod(tlvs, len, 0x18, &f) && std::isfinite(f)) {
        loc.speedMetersPerSec = f;
        loc.gnssLocationFlags |= GnssLocation::HAS_SPEED;
    }
    if (readTlvPod(tlvs, len, 0x19, &f) && std::isfinite(f)) {
        loc.speedAccuracyMetersPerSecond = f;
        loc.gnssLocationFlags |= GnssLocation::HAS_SPEED_ACCURACY;
    }
    if (readTlvPod(tlvs, len, 0x20, &f) && std::isfinite(f)) {
        loc.bearingDegrees = f;
        loc.gnssLocationFlags |= GnssLocation::HAS_BEARING;
    }
    if (readTlvPod(tlvs, len, 0x21, &f) && std::isfinite(f)) {
        loc.bearingAccuracyDegrees = f;
        loc.gnssLocationFlags |= GnssLocation::HAS_BEARING_ACCURACY;
    }

    uint64_t utcMs = 0;
    if (readTlvPod(tlvs, len, 0x25, &utcMs) && utcMs > 0) {
        loc.timestampMillis = static_cast<int64_t>(utcMs);
    } else {
        loc.timestampMillis = nowRealtimeMs();
    }

    loc.elapsedRealtime.flags =
            ElapsedRealtime::HAS_TIMESTAMP_NS | ElapsedRealtime::HAS_TIME_UNCERTAINTY_NS;
    loc.elapsedRealtime.timestampNs = nowBoottimeNs();
    loc.elapsedRealtime.timeUncertaintyNs = 10000000.0;

    // Never log raw coordinates (privacy rule); log only accuracy & SV count.
    Callbacks cbs;
    size_t usedCnt = 0;
    {
        std::lock_guard<std::mutex> l(mLock);
        cbs = mCbs;
        usedCnt = mUsedSvIds.size();
    }
    LOG(INFO) << "GNSS fix delivered (acc=" << loc.horizontalAccuracyMeters
              << " m, usedSvs=" << usedCnt << ")";
    if (cbs.onLocation) {
        cbs.onLocation(loc);
    }
}

void QmiLocClient::handleSvInfo(const uint8_t* tlvs, size_t len) {
    Callbacks cbs;
    bool svEnabled = false;
    std::set<uint16_t> usedCopy;
    {
        std::lock_guard<std::mutex> l(mLock);
        cbs = mCbs;
        svEnabled = mSvEnabled;
        usedCopy = mUsedSvIds;
    }

    uint16_t slLen = 0;
    const uint8_t* sl = findTlv(tlvs, len, 0x10, &slLen);
    if (!sl || slLen < 1) return;
    uint8_t cnt = sl[0];
    if (static_cast<size_t>(1 + cnt * sizeof(QmiLocSvInfoWire)) > slLen) return;

    std::vector<IGnssCallback::GnssSvInfo> out;
    out.reserve(cnt);
    float maxCn0 = 0.0f;

    for (uint8_t i = 0; i < cnt; i++) {
        QmiLocSvInfoWire w {};
        std::memcpy(&w, sl + 1 + i * sizeof(QmiLocSvInfoWire), sizeof(w));
        if ((w.validMask & 0x03U) != 0x03U) continue;  // need system + svid

        IGnssCallback::GnssSvInfo sv {};
        switch (w.system) {
            case 1:  // GPS / QZSS
                if (w.gnssSvId >= 193 && w.gnssSvId <= 197) {
                    sv.constellation = GnssConstellationType::QZSS;
                    sv.svid = w.gnssSvId;
                } else {
                    sv.constellation = GnssConstellationType::GPS;
                    sv.svid = w.gnssSvId;
                }
                sv.carrierFrequencyHz = 1575420000LL;
                break;
            case 2:  // GALILEO (301..336 -> 1..36)
                sv.constellation = GnssConstellationType::GALILEO;
                sv.svid = (w.gnssSvId >= 301) ? (w.gnssSvId - 300) : w.gnssSvId;
                sv.carrierFrequencyHz = 1575420000LL;
                break;
            case 3:  // SBAS
                sv.constellation = GnssConstellationType::SBAS;
                sv.svid = (w.gnssSvId < 120) ? (w.gnssSvId + 87) : w.gnssSvId;
                sv.carrierFrequencyHz = 1575420000LL;
                break;
            case 4:  // COMPASS / BEIDOU (201..263 -> 1..63)
                sv.constellation = GnssConstellationType::BEIDOU;
                sv.svid = (w.gnssSvId >= 201) ? (w.gnssSvId - 200) : w.gnssSvId;
                sv.carrierFrequencyHz = 1561098000LL;
                break;
            case 5:  // GLONASS (65..96 -> 1..25)
                sv.constellation = GnssConstellationType::GLONASS;
                sv.svid = (w.gnssSvId >= 65) ? (w.gnssSvId - 64) : w.gnssSvId;
                sv.carrierFrequencyHz = 1602000000LL;
                break;
            default:
                sv.constellation = GnssConstellationType::UNKNOWN;
                sv.svid = w.gnssSvId;
                sv.carrierFrequencyHz = 0;
                break;
        }

        sv.cN0Dbhz = ((w.validMask & (1U << 7)) && std::isfinite(w.snr)) ? w.snr : 0.0f;
        sv.basebandCN0DbHz = sv.cN0Dbhz;
        sv.elevationDegrees =
                ((w.validMask & (1U << 5)) && std::isfinite(w.elevation)) ? w.elevation : 0.0f;
        sv.azimuthDegrees =
                ((w.validMask & (1U << 6)) && std::isfinite(w.azimuth)) ? w.azimuth : 0.0f;

        int32_t flags = static_cast<int32_t>(IGnssCallback::GnssSvFlags::NONE);
        if (sv.carrierFrequencyHz > 0) {
            flags |= static_cast<int32_t>(IGnssCallback::GnssSvFlags::HAS_CARRIER_FREQUENCY);
        }
        if (w.validMask & (1U << 4)) {
            if (w.svInfoMask & 0x01) {
                flags |= static_cast<int32_t>(IGnssCallback::GnssSvFlags::HAS_EPHEMERIS_DATA);
            }
            if (w.svInfoMask & 0x02) {
                flags |= static_cast<int32_t>(IGnssCallback::GnssSvFlags::HAS_ALMANAC_DATA);
            }
        }
        if (usedCopy.count(w.gnssSvId) > 0) {
            flags |= static_cast<int32_t>(IGnssCallback::GnssSvFlags::USED_IN_FIX);
        }
        sv.svFlag = flags;
        if (sv.cN0Dbhz > maxCn0) maxCn0 = sv.cN0Dbhz;
        out.push_back(sv);
    }

    if ((++mSvLogThrottle % 10) == 1) {
        LOG(INFO) << "GNSS SV report: count=" << out.size() << ", maxCN0=" << maxCn0 << " dB-Hz";
    }
    if (svEnabled && cbs.onSvStatus) {
        cbs.onSvStatus(out);
    }
}

void QmiLocClient::handleNmea(const uint8_t* tlvs, size_t len) {
    Callbacks cbs;
    bool nmeaEnabled = false;
    {
        std::lock_guard<std::mutex> l(mLock);
        cbs = mCbs;
        nmeaEnabled = mNmeaEnabled;
    }
    if (!nmeaEnabled || !cbs.onNmea) return;
    uint16_t nlen = 0;
    const uint8_t* s = findTlv(tlvs, len, 0x01, &nlen);
    if (!s || nlen == 0) return;
    std::string nmea(reinterpret_cast<const char*>(s), nlen);
    cbs.onNmea(nowRealtimeMs(), nmea);
}

void QmiLocClient::handleEngineState(const uint8_t* tlvs, size_t len) {
    int32_t st = 0;
    if (!readTlvPod(tlvs, len, 0x01, &st)) return;
    Callbacks cbs;
    {
        std::lock_guard<std::mutex> l(mLock);
        cbs = mCbs;
    }
    if (!cbs.onStatus) return;
    if (st == 1) {
        cbs.onStatus(IGnssCallback::GnssStatusValue::ENGINE_ON);
    } else if (st == 2) {
        cbs.onStatus(IGnssCallback::GnssStatusValue::ENGINE_OFF);
    }
}

void QmiLocClient::handleFixSessionState(const uint8_t* tlvs, size_t len) {
    uint32_t st = 0;
    if (!readTlvPod(tlvs, len, 0x01, &st)) return;
    Callbacks cbs;
    {
        std::lock_guard<std::mutex> l(mLock);
        cbs = mCbs;
    }
    if (!cbs.onStatus) return;
    if (st == 1) {
        cbs.onStatus(IGnssCallback::GnssStatusValue::SESSION_BEGIN);
    } else if (st == 2) {
        cbs.onStatus(IGnssCallback::GnssStatusValue::SESSION_END);
    }
}

}  // namespace aidl::android::hardware::gnss::implementation
