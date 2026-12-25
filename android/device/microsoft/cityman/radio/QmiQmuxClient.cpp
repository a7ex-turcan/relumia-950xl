/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "cityman-radio"

#include "QmiQmuxClient.h"

#include <android-base/logging.h>
#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

namespace android::hardware::radio::cityman {

namespace {

inline void put16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>(v >> 8);
}

inline void put32(uint8_t* p, uint32_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>((v >> 8) & 0xFF);
    p[2] = static_cast<uint8_t>((v >> 16) & 0xFF);
    p[3] = static_cast<uint8_t>((v >> 24) & 0xFF);
}

inline uint16_t get16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

inline int16_t getS16(const uint8_t* p) {
    return static_cast<int16_t>(get16(p));
}

inline uint32_t get32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) | (static_cast<uint32_t>(p[3]) << 24);
}

inline void appendTlv(std::vector<uint8_t>& buf, uint8_t type, const uint8_t* data, uint16_t len) {
    buf.push_back(type);
    buf.push_back(static_cast<uint8_t>(len & 0xFF));
    buf.push_back(static_cast<uint8_t>(len >> 8));
    if (len > 0 && data) {
        buf.insert(buf.end(), data, data + len);
    }
}

std::string formatIpv4Le(uint32_t ip) {
    char buf[32];
    snprintf(buf, sizeof(buf), "%u.%u.%u.%u", (ip >> 24) & 0xFF, (ip >> 16) & 0xFF,
             (ip >> 8) & 0xFF, ip & 0xFF);
    return buf;
}

}  // namespace

QmiQmuxClient::~QmiQmuxClient() {
    disconnect();
}

void QmiQmuxClient::setIndicationCallback(IndCallback cb) {
    std::lock_guard<std::mutex> l(mIndLock);
    mIndCb = std::move(cb);
}

void QmiQmuxClient::stopReaderLocked() {
    mReaderStop.store(true);
    if (mWakePipe[1] >= 0) {
        char b = 1;
        (void)write(mWakePipe[1], &b, 1);
    }
    if (mReader.joinable()) {
        mReader.join();
    }
    if (mWakePipe[0] >= 0) {
        close(mWakePipe[0]);
        mWakePipe[0] = -1;
    }
    if (mWakePipe[1] >= 0) {
        close(mWakePipe[1]);
        mWakePipe[1] = -1;
    }
    {
        std::lock_guard<std::mutex> rl(mRxLock);
        mWaitActive = false;
        mWaitDone = false;
        mWaitSdu.clear();
    }
    mRxCv.notify_all();
}

void QmiQmuxClient::readerLoop() {
    uint8_t buf[4096];
    while (!mReaderStop.load()) {
        struct pollfd pfds[2] {};
        pfds[0].fd = mFd;
        pfds[0].events = POLLIN;
        pfds[1].fd = mWakePipe[0];
        pfds[1].events = POLLIN;

        int pr = poll(pfds, 2, -1);
        if (pr <= 0) {
            if (pr < 0 && errno == EINTR) continue;
            break;
        }
        if (pfds[1].revents & POLLIN) {
            char tmp[16];
            (void)read(mWakePipe[0], tmp, sizeof(tmp));
            if (mReaderStop.load()) break;
        }
        if (pfds[0].revents & (POLLERR | POLLHUP | POLLNVAL)) {
            mRxCv.notify_all();
            break;
        }
        if (!(pfds[0].revents & POLLIN)) continue;

        ssize_t n = read(mFd, buf, sizeof(buf));
        if (n < 6 || buf[0] != 0x01) continue;
        const size_t qmuxLen = get16(buf + 1);
        if (qmuxLen < 5 || qmuxLen + 1 > static_cast<size_t>(n)) continue;

        const uint8_t svc = buf[4];
        const uint8_t cid = buf[5];
        const uint8_t* sdu = buf + 6;
        const size_t slen = qmuxLen - 5;

        // Unsolicited QMI service indication (flags == 0x04)
        if (svc != kSvcCtl && slen >= 7 && sdu[0] == 0x04) {
            const uint16_t msgId = get16(sdu + 3);
            const size_t tlvLen = std::min<size_t>(get16(sdu + 5), slen - 7);
            IndCallback cb;
            {
                std::lock_guard<std::mutex> il(mIndLock);
                cb = mIndCb;
            }
            if (cb) {
                cb(svc, msgId, sdu + 7, tlvLen);
            }
            continue;
        }

        // Synchronous response match for askLocked() / ensureClientIdLocked()
        bool matched = false;
        {
            std::lock_guard<std::mutex> rl(mRxLock);
            if (mWaitActive && svc == mWaitSvc && (svc == kSvcCtl || cid == mWaitCid)) {
                if (svc == kSvcCtl) {
                    matched = (slen >= 6 && sdu[0] == 0x01 && sdu[1] == (mWaitTxn & 0xFF));
                } else {
                    matched = (slen >= 7 && sdu[0] == 0x02 &&
                               get16(sdu + 1) == (mWaitTxn & 0xFFFF));
                }
                if (matched) {
                    mWaitSdu.assign(sdu, sdu + slen);
                    mWaitDone = true;
                    mWaitActive = false;
                }
            }
        }
        if (matched) mRxCv.notify_one();
    }
}

bool QmiQmuxClient::connect(const char* devPath) {
    std::lock_guard<std::mutex> l(mLock);
    if (mFd >= 0) return true;

    int fd = open(devPath, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        PLOG(WARNING) << "QmiQmuxClient: open(" << devPath << ") failed";
        return false;
    }
    if (pipe2(mWakePipe, O_CLOEXEC | O_NONBLOCK) != 0) {
        PLOG(WARNING) << "QmiQmuxClient: pipe2 failed";
        close(fd);
        return false;
    }
    mFd = fd;
    memset(mClientIds, 0, sizeof(mClientIds));
    mReaderStop.store(false);
    mReader = std::thread(&QmiQmuxClient::readerLoop, this);

    // Verify CTL responds by allocating DMS client ID upfront.
    if (ensureClientIdLocked(kSvcDms) < 0) {
        LOG(WARNING) << "QmiQmuxClient: failed to allocate DMS CID on " << devPath;
        stopReaderLocked();
        close(mFd);
        mFd = -1;
        memset(mClientIds, 0, sizeof(mClientIds));
        return false;
    }
    return true;
}

void QmiQmuxClient::disconnect() {
    std::lock_guard<std::mutex> l(mLock);
    if (mFd < 0) return;
    releaseAllClientIdsLocked();
    stopReaderLocked();
    close(mFd);
    mFd = -1;
    memset(mClientIds, 0, sizeof(mClientIds));
}

bool QmiQmuxClient::isConnected() const {
    std::lock_guard<std::mutex> l(mLock);
    return mFd >= 0;
}

bool QmiQmuxClient::sendQmuxLocked(uint8_t service, uint8_t cid, const uint8_t* sdu, size_t len) {
    if (mFd < 0 || len + 6 > 1024) return false;
    uint8_t buf[1024];
    buf[0] = 0x01;  // QMUX I/F marker
    put16(buf + 1, static_cast<uint16_t>(len + 5));
    buf[3] = 0x00;  // control point -> modem
    buf[4] = service;
    buf[5] = cid;
    memcpy(buf + 6, sdu, len);
    const ssize_t n = write(mFd, buf, len + 6);
    if (n != static_cast<ssize_t>(len + 6)) {
        if (errno != ENODEV && errno != EPIPE) {
            PLOG(WARNING) << "QmiQmuxClient: write(svc=" << static_cast<int>(service) << ") failed";
        }
        return false;
    }
    return true;
}

const uint8_t* QmiQmuxClient::findTlv(const uint8_t* buf, size_t len, uint8_t type,
                                      size_t* outLen) {
    size_t i = 0;
    while (i + 3 <= len) {
        const size_t l = get16(buf + i + 1);
        if (i + 3 + l > len) break;
        if (buf[i] == type) {
            if (outLen) *outLen = l;
            return buf + i + 3;
        }
        i += 3 + l;
    }
    return nullptr;
}

bool QmiQmuxClient::checkResultOk(const uint8_t* buf, size_t len, uint16_t* outErr) {
    size_t l = 0;
    const uint8_t* r = findTlv(buf, len, 0x02, &l);
    if (!r || l < 4) return false;
    const uint16_t res = get16(r);
    const uint16_t err = get16(r + 2);
    if (outErr) *outErr = err;
    return res == 0;
}

int QmiQmuxClient::sendAndWaitLocked(uint8_t service, uint8_t cid, unsigned int txnId,
                                     const uint8_t* sdu, size_t sduLen, uint8_t* ans,
                                     size_t ansCap, int timeoutMs) {
    if (mFd < 0) return -1;
    {
        std::lock_guard<std::mutex> rl(mRxLock);
        mWaitActive = true;
        mWaitDone = false;
        mWaitSvc = service;
        mWaitCid = cid;
        mWaitTxn = txnId;
        mWaitSdu.clear();
    }
    if (!sendQmuxLocked(service, cid, sdu, sduLen)) {
        std::lock_guard<std::mutex> rl(mRxLock);
        mWaitActive = false;
        return -1;
    }
    std::unique_lock<std::mutex> rl(mRxLock);
    bool ok = mRxCv.wait_for(rl, std::chrono::milliseconds(timeoutMs),
                             [this] { return mWaitDone || mReaderStop.load(); });
    mWaitActive = false;
    if (!ok || !mWaitDone || mWaitSdu.size() > ansCap) {
        mWaitSdu.clear();
        return -1;
    }
    const size_t n = mWaitSdu.size();
    memcpy(ans, mWaitSdu.data(), n);
    mWaitSdu.clear();
    return static_cast<int>(n);
}

int QmiQmuxClient::ensureClientIdLocked(uint8_t service) {
    if (service == kSvcCtl || service >= sizeof(mClientIds)) return -1;
    if (mClientIds[service] != 0) return mClientIds[service];

    uint8_t sdu[10];
    const uint8_t t = (mCtlTxn == 0) ? ++mCtlTxn : mCtlTxn++;
    if (mCtlTxn == 0) mCtlTxn = 1;
    sdu[0] = 0x00;  // CTL request
    sdu[1] = t;
    put16(sdu + 2, 0x0022);  // CTL Get Client ID
    put16(sdu + 4, 4);
    sdu[6] = 0x01;
    put16(sdu + 7, 1);
    sdu[9] = service;

    uint8_t ans[256];
    int n = sendAndWaitLocked(kSvcCtl, 0, t, sdu, sizeof(sdu), ans, sizeof(ans));
    if (n < 6) return -1;
    if (!checkResultOk(ans + 6, static_cast<size_t>(n - 6))) return -1;
    size_t l = 0;
    const uint8_t* v = findTlv(ans + 6, static_cast<size_t>(n - 6), 0x01, &l);
    if (!v || l < 2 || v[0] != service || v[1] == 0) return -1;
    mClientIds[service] = v[1];
    return v[1];
}

void QmiQmuxClient::releaseAllClientIdsLocked() {
    for (uint8_t s = 1; s < sizeof(mClientIds); s++) {
        if (mClientIds[s] == 0) continue;
        uint8_t sdu[11];
        const uint8_t t = (mCtlTxn == 0) ? ++mCtlTxn : mCtlTxn++;
        if (mCtlTxn == 0) mCtlTxn = 1;
        sdu[0] = 0x00;
        sdu[1] = t;
        put16(sdu + 2, 0x0023);  // CTL Release Client ID
        put16(sdu + 4, 5);
        sdu[6] = 0x01;
        put16(sdu + 7, 2);
        sdu[9] = s;
        sdu[10] = mClientIds[s];
        uint8_t ans[256];
        (void)sendAndWaitLocked(kSvcCtl, 0, t, sdu, sizeof(sdu), ans, sizeof(ans), 500);
        mClientIds[s] = 0;
    }
}

int QmiQmuxClient::askLocked(uint8_t service, uint16_t msgId, const uint8_t* tlv, size_t tlvLen,
                             uint8_t* outTlvs, size_t outCap) {
    if (mFd < 0 || tlvLen > 512) return -1;
    int cid = ensureClientIdLocked(service);
    if (cid < 0) return -1;

    uint8_t req[528];
    const uint16_t t = (mTxn == 0) ? ++mTxn : mTxn++;
    if (mTxn == 0) mTxn = 1;
    req[0] = 0x00;  // QMI request
    put16(req + 1, t);
    put16(req + 3, msgId);
    put16(req + 5, static_cast<uint16_t>(tlvLen));
    if (tlvLen > 0 && tlv) memcpy(req + 7, tlv, tlvLen);

    uint8_t ans[4096];
    int n = sendAndWaitLocked(service, static_cast<uint8_t>(cid), t, req, 7 + tlvLen, ans,
                              sizeof(ans));
    if (n < 7) return -1;
    const size_t respTlvLen = get16(ans + 5);
    if (respTlvLen > static_cast<size_t>(n - 7) || respTlvLen > outCap) return -1;
    memcpy(outTlvs, ans + 7, respTlvLen);
    return static_cast<int>(respTlvLen);
}

bool QmiQmuxClient::getBasebandRevision(std::string& outRev) {
    std::lock_guard<std::mutex> l(mLock);
    uint8_t tlvs[512];
    int n = askLocked(kSvcDms, 0x0023, nullptr, 0, tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;
    size_t len = 0;
    const uint8_t* v = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len);
    if (!v || len == 0) return false;
    outRev.assign(reinterpret_cast<const char*>(v), len);
    const size_t cut = outRev.find_first_of("\r\n[");
    if (cut != std::string::npos) outRev.resize(cut);
    while (!outRev.empty() && (outRev.back() == '\0' || outRev.back() == ' ' || outRev.back() == '\t')) {
        outRev.pop_back();
    }
    return !outRev.empty();
}

bool QmiQmuxClient::getImei(std::string& outImei, std::string& outSvn) {
    std::lock_guard<std::mutex> l(mLock);
    uint8_t tlvs[512];
    // QMI_DMS_GET_DEVICE_IDS (0x0025): TLV 0x11 = IMEI, TLV 0x14 = IMEI SV.
    int n = askLocked(kSvcDms, 0x0025, nullptr, 0, tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;
    size_t imeiLen = 0;
    const uint8_t* imei = findTlv(tlvs, static_cast<size_t>(n), 0x11, &imeiLen);
    if (!imei || imeiLen == 0) return false;
    outImei.assign(reinterpret_cast<const char*>(imei), imeiLen);
    while (!outImei.empty() && outImei.back() == '\0') outImei.pop_back();

    size_t svnLen = 0;
    const uint8_t* svn = findTlv(tlvs, static_cast<size_t>(n), 0x14, &svnLen);
    if (svn && svnLen > 0) {
        outSvn.assign(reinterpret_cast<const char*>(svn), svnLen);
        while (!outSvn.empty() && outSvn.back() == '\0') outSvn.pop_back();
    } else {
        outSvn = "00";
    }
    return !outImei.empty();
}

bool QmiQmuxClient::getOperatingMode(uint8_t& outMode) {
    std::lock_guard<std::mutex> l(mLock);
    uint8_t tlvs[256];
    int n = askLocked(kSvcDms, 0x002d, nullptr, 0, tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;
    size_t len = 0;
    const uint8_t* v = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len);
    if (!v || len < 1) return false;
    outMode = v[0];
    return true;
}

bool QmiQmuxClient::setOperatingMode(uint8_t mode) {
    std::lock_guard<std::mutex> l(mLock);
    const uint8_t reqTlv[4] = {0x01, 1, 0, mode};
    uint8_t tlvs[256];
    int n = askLocked(kSvcDms, 0x002e, reqTlv, sizeof(reqTlv), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::getUimCardStatus(UimSlotInfo& outSlot) {
    std::lock_guard<std::mutex> l(mLock);
    outSlot = UimSlotInfo{};
    uint8_t tlvs[1024];
    int n = askLocked(kSvcUim, 0x002f, nullptr, 0, tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;

    size_t len = 0;
    const uint8_t* v = findTlv(tlvs, static_cast<size_t>(n), 0x10, &len);
    if (!v || len < 9) return false;
    const uint8_t* end = v + len;
    const uint8_t numSlots = v[8];
    v += 9;
    if (numSlots < 1 || v + 6 > end) return false;

    // Slot 0 (single-SIM Lumia 950 XL)
    outSlot.cardState = v[0];
    outSlot.errorCode = v[4];
    const uint8_t numApps = v[5];
    v += 6;
    for (uint8_t a = 0; a < numApps && v + 7 <= end; a++) {
        const uint8_t aidLen = v[6];
        if (v + 7 + aidLen + 7 > end) break;
        UimAppInfo ai;
        ai.appType = v[0];
        ai.appState = v[1];
        if (aidLen > 0) ai.aid.assign(v + 7, v + 7 + aidLen);
        ai.pin1State = v[7 + aidLen + 1];
        outSlot.apps.push_back(std::move(ai));
        v += 7 + aidLen + 7;
    }
    return true;
}

bool QmiQmuxClient::changeProvisioningSession(uint8_t sessionType, bool activate, uint8_t slot,
                                              const std::vector<uint8_t>& aid) {
    std::lock_guard<std::mutex> l(mLock);
    std::vector<uint8_t> req;
    const uint8_t sess[2] = {sessionType, static_cast<uint8_t>(activate ? 1 : 0)};
    appendTlv(req, 0x01, sess, sizeof(sess));
    if (activate && !aid.empty() && aid.size() <= 32) {
        std::vector<uint8_t> app;
        app.push_back(static_cast<uint8_t>(slot + 1));  // 1-based UIM slot
        app.push_back(static_cast<uint8_t>(aid.size()));
        app.insert(app.end(), aid.begin(), aid.end());
        appendTlv(req, 0x10, app.data(), static_cast<uint16_t>(app.size()));
    }
    uint8_t tlvs[256];
    int n = askLocked(kSvcUim, 0x0038, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::readTransparentEf(uint8_t sessionType, uint16_t fileId,
                                      const std::vector<uint8_t>& filePath, uint16_t offset,
                                      uint16_t length, std::vector<uint8_t>& outData,
                                      uint8_t& outSw1, uint8_t& outSw2) {
    std::lock_guard<std::mutex> l(mLock);
    outData.clear();
    outSw1 = 0x6F;
    outSw2 = 0x00;

    std::vector<uint8_t> req;
    // TLV 0x01: Session Information (session_type, aid_len=0)
    const uint8_t sess[2] = {sessionType, 0x00};
    appendTlv(req, 0x01, sess, sizeof(sess));

    // TLV 0x02: File ID (u16 LE) + path_len (u8) + path bytes
    std::vector<uint8_t> fid;
    fid.push_back(static_cast<uint8_t>(fileId & 0xFF));
    fid.push_back(static_cast<uint8_t>(fileId >> 8));
    fid.push_back(static_cast<uint8_t>(filePath.size()));
    fid.insert(fid.end(), filePath.begin(), filePath.end());
    appendTlv(req, 0x02, fid.data(), static_cast<uint16_t>(fid.size()));

    // TLV 0x03: Read Transparent (offset u16 LE, length u16 LE)
    uint8_t rd[4];
    put16(rd, offset);
    put16(rd + 2, length);
    appendTlv(req, 0x03, rd, sizeof(rd));

    uint8_t tlvs[1024];
    int n = askLocked(kSvcUim, 0x0020, req.data(), req.size(), tlvs, sizeof(tlvs));
    if (n < 0) return false;

    size_t len = 0;
    const uint8_t* sw = findTlv(tlvs, static_cast<size_t>(n), 0x10, &len);
    if (sw && len >= 2) {
        outSw1 = sw[0];
        outSw2 = sw[1];
    }
    if (!checkResultOk(tlvs, static_cast<size_t>(n))) return false;

    const uint8_t* content = findTlv(tlvs, static_cast<size_t>(n), 0x11, &len);
    if (!content || len < 2) return false;
    const size_t contentLen = get16(content);
    if (2 + contentLen > len) return false;
    outData.assign(content + 2, content + 2 + contentLen);
    return true;
}

bool QmiQmuxClient::readImsiPrivate(std::string& outImsi) {
    outImsi.clear();
    std::vector<uint8_t> raw;
    uint8_t sw1 = 0, sw2 = 0;
    // EF_IMSI (0x6F07) under USIM ADF (3F00 7FFF) using primary GW provisioning session (0).
    const std::vector<uint8_t> usimPath = {0x3F, 0x00, 0x7F, 0xFF};
    if (!readTransparentEf(/*sessionType=*/0, 0x6F07, usimPath, 0, 9, raw, sw1, sw2)) {
        const std::vector<uint8_t> gsmPath = {0x3F, 0x00, 0x7F, 0x20};
        if (!readTransparentEf(/*sessionType=*/0, 0x6F07, gsmPath, 0, 9, raw, sw1, sw2)) {
            return false;
        }
    }
    if (raw.size() < 2) return false;
    const size_t nBytes = std::min<size_t>(raw[0], raw.size() - 1);
    if (nBytes < 1) return false;
    // 3GPP TS 31.102: byte 1 high nibble is first digit, then low/high nibbles of bytes 2..nBytes.
    uint8_t first = (raw[1] >> 4) & 0x0F;
    if (first <= 9) outImsi.push_back(static_cast<char>('0' + first));
    for (size_t i = 2; i <= nBytes; i++) {
        uint8_t lo = raw[i] & 0x0F;
        uint8_t hi = (raw[i] >> 4) & 0x0F;
        if (lo <= 9) outImsi.push_back(static_cast<char>('0' + lo));
        if (hi <= 9) outImsi.push_back(static_cast<char>('0' + hi));
    }
    return !outImsi.empty();
}

bool QmiQmuxClient::readIccidPrivate(std::string& outIccid) {
    outIccid.clear();
    std::vector<uint8_t> raw;
    uint8_t sw1 = 0, sw2 = 0;
    // EF_ICCID (0x2FE2) under MF (3F00), card-level session on slot 1 (session_type=6).
    const std::vector<uint8_t> mfPath = {0x3F, 0x00};
    if (!readTransparentEf(/*sessionType=*/6, 0x2FE2, mfPath, 0, 10, raw, sw1, sw2)) {
        return false;
    }
    for (uint8_t b : raw) {
        uint8_t lo = b & 0x0F;
        uint8_t hi = (b >> 4) & 0x0F;
        if (lo <= 9) outIccid.push_back(static_cast<char>('0' + lo));
        if (hi <= 9) outIccid.push_back(static_cast<char>('0' + hi));
    }
    return !outIccid.empty();
}

bool QmiQmuxClient::getServingSystem(NasServingInfo& outInfo) {
    std::lock_guard<std::mutex> l(mLock);
    outInfo = NasServingInfo{};
    uint8_t tlvs[1536];
    int n = askLocked(kSvcNas, 0x0024, nullptr, 0, tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;

    size_t len = 0;
    const uint8_t* v = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len);
    if (v && len >= 5) {
        outInfo.regState = v[0];
        if (v[4] >= 1 && len >= 6) outInfo.rat = v[5];
    }
    v = findTlv(tlvs, static_cast<size_t>(n), 0x12, &len);
    if (v && len >= 5) {
        outInfo.mcc = get16(v);
        outInfo.mnc = get16(v + 2);
        const size_t descLen = std::min<size_t>(v[4], len - 5);
        outInfo.opDesc.assign(reinterpret_cast<const char*>(v + 5), descLen);
    }
    // Optional TLV 0x20: 3-digit MNC indicator
    v = findTlv(tlvs, static_cast<size_t>(n), 0x20, &len);
    if (v && len >= 3 && v[2] != 0) {
        outInfo.mncDigits = 3;
    }

    // QMI_NAS_GET_SIGNAL_INFO (0x004F): rich per-RAT RSRP/RSRQ/SNR/RSSI
    n = askLocked(kSvcNas, 0x004F, nullptr, 0, tlvs, sizeof(tlvs));
    if (n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n))) {
        v = findTlv(tlvs, static_cast<size_t>(n), 0x14, &len);  // LTE signal info
        if (v && len >= 6) {
            outInfo.hasLteSignal = true;
            outInfo.lteRssiDbm = static_cast<int8_t>(v[0]);
            outInfo.lteRsrqDb = static_cast<int8_t>(v[1]);
            outInfo.lteRsrpDbm = getS16(v + 2);
            outInfo.lteSnrTenthDb = getS16(v + 4);
            outInfo.hasSignal = true;
            outInfo.signalDbm = static_cast<int8_t>(std::clamp<int>(outInfo.lteRsrpDbm, -125, -44));
        }
        v = findTlv(tlvs, static_cast<size_t>(n), 0x13, &len);  // WCDMA signal info
        if (v && len >= 3) {
            outInfo.hasWcdmaSignal = true;
            outInfo.wcdmaRssiDbm = static_cast<int8_t>(v[0]);
            outInfo.wcdmaEcio = getS16(v + 1);
            if (!outInfo.hasSignal) {
                outInfo.hasSignal = true;
                outInfo.signalDbm = outInfo.wcdmaRssiDbm;
            }
        }
        v = findTlv(tlvs, static_cast<size_t>(n), 0x12, &len);  // GSM signal info
        if (v && len >= 1) {
            outInfo.hasGsmSignal = true;
            outInfo.gsmRssiDbm = static_cast<int8_t>(v[0]);
            if (!outInfo.hasSignal) {
                outInfo.hasSignal = true;
                outInfo.signalDbm = outInfo.gsmRssiDbm;
            }
        }
    }

    // Legacy fallback QMI_NAS_GET_SIGNAL_STRENGTH (0x0020)
    if (!outInfo.hasSignal) {
        n = askLocked(kSvcNas, 0x0020, nullptr, 0, tlvs, sizeof(tlvs));
        if (n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n))) {
            v = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len);
            if (v && len >= 2) {
                outInfo.signalDbm = static_cast<int8_t>(v[0]);
                outInfo.hasSignal = true;
                if (outInfo.rat == 0) outInfo.rat = v[1];
            }
        }
    }

    // QMI_NAS_GET_CELL_LOCATION_INFO (0x0043): LTE/UMTS/GERAN serving cell identity
    n = askLocked(kSvcNas, 0x0043, nullptr, 0, tlvs, sizeof(tlvs));
    if (n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n))) {
        if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x13, &len)) && len >= 15) {
            // LTE intra-freq: [0]=ue_in_idle, [1..3]=plmn, [4..5]=tac, [6..9]=global_cell_id,
            // [10..11]=earfcn, [12..13]=serving_cell_id (PCI)
            outInfo.hasCellLocation = true;
            outInfo.lacOrTac = get16(v + 4);
            outInfo.cellId = get32(v + 6);
            outInfo.arfcn = get16(v + 10);
            outInfo.pciOrPsc = get16(v + 12);
        } else if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x11, &len)) && len >= 13) {
            // UMTS info: [0..1]=cell_id, [2..4]=plmn, [5..6]=lac, [7..8]=uarfcn, [9..10]=psc
            outInfo.hasCellLocation = true;
            outInfo.cellId = get16(v + 0);
            outInfo.lacOrTac = get16(v + 5);
            outInfo.arfcn = get16(v + 7);
            outInfo.pciOrPsc = get16(v + 9);
        } else if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x10, &len)) && len >= 12) {
            // GERAN info: [0..3]=cell_id, [4..6]=plmn, [7..8]=lac, [9..10]=arfcn
            outInfo.hasCellLocation = true;
            outInfo.cellId = get32(v + 0);
            outInfo.lacOrTac = get16(v + 7);
            outInfo.arfcn = get16(v + 9);
        }
    }
    return true;
}

bool QmiQmuxClient::setNetworkSelectionAutomatic() {
    std::lock_guard<std::mutex> l(mLock);
    // QMI_NAS_INITIATE_NETWORK_REGISTER (0x0022), TLV 0x01 = register_action (1 = automatic)
    const uint8_t req[4] = {0x01, 1, 0, 0x01};
    uint8_t tlvs[256];
    int n = askLocked(kSvcNas, 0x0022, req, sizeof(req), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::setWdaQmap(uint32_t epType, uint32_t ifaceId, uint32_t maxDatagrams,
                               uint32_t maxSize) {
    std::lock_guard<std::mutex> l(mLock);
    // QMI_WDA_SET_DATA_FORMAT (0x0020): Raw-IP (2) + QMAP v1 (5) + 1 datagram/2048 B + ep_info
    std::vector<uint8_t> req;
    const uint8_t qosOff = 0;
    appendTlv(req, 0x10, &qosOff, 1);
    uint8_t u32[4];
    put32(u32, 2);  // Raw-IP
    appendTlv(req, 0x11, u32, sizeof(u32));
    put32(u32, 5);  // UL QMAP v1 (4-byte header, no UL checksum offload)
    appendTlv(req, 0x12, u32, sizeof(u32));
    put32(u32, 5);  // DL QMAP v1 (4-byte header, no DL checksum offload)
    appendTlv(req, 0x13, u32, sizeof(u32));
    put32(u32, maxDatagrams);
    appendTlv(req, 0x15, u32, sizeof(u32));
    put32(u32, maxSize);
    appendTlv(req, 0x16, u32, sizeof(u32));
    uint8_t ep[8];
    put32(ep, epType);
    put32(ep + 4, ifaceId);
    appendTlv(req, 0x17, ep, sizeof(ep));

    uint8_t tlvs[256];
    int n = askLocked(kSvcWda, 0x0020, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::bindWdsMuxDataPort(uint32_t epType, uint32_t ifaceId, uint8_t muxId) {
    std::lock_guard<std::mutex> l(mLock);
    // QMI_WDS_BIND_MUX_DATA_PORT (0x00A2): TLV 0x10 ep_info, TLV 0x11 mux_id
    std::vector<uint8_t> req;
    uint8_t ep[8];
    put32(ep, epType);
    put32(ep + 4, ifaceId);
    appendTlv(req, 0x10, ep, sizeof(ep));
    appendTlv(req, 0x11, &muxId, 1);

    uint8_t tlvs[256];
    int n = askLocked(kSvcWds, 0x00A2, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::startWdsDataCall(const std::string& apn, uint8_t ipFamily,
                                     uint32_t& outPacketHandle) {
    std::lock_guard<std::mutex> l(mLock);
    outPacketHandle = 0;
    std::vector<uint8_t> req;
    if (!apn.empty()) {
        appendTlv(req, 0x14, reinterpret_cast<const uint8_t*>(apn.data()),
                  static_cast<uint16_t>(std::min<size_t>(apn.size(), 100)));
    }
    appendTlv(req, 0x19, &ipFamily, 1);

    uint8_t tlvs[512];
    int n = askLocked(kSvcWds, 0x0020, req.data(), req.size(), tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;
    size_t len = 0;
    const uint8_t* h = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len);
    if (!h || len < 4) return false;
    outPacketHandle = get32(h);
    return outPacketHandle != 0;
}

bool QmiQmuxClient::stopWdsDataCall(uint32_t packetHandle) {
    std::lock_guard<std::mutex> l(mLock);
    std::vector<uint8_t> req;
    uint8_t h[4];
    put32(h, packetHandle);
    appendTlv(req, 0x01, h, sizeof(h));
    uint8_t tlvs[256];
    int n = askLocked(kSvcWds, 0x0021, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::getWdsRuntimeSettings(WdsRuntimeSettings& out) {
    std::lock_guard<std::mutex> l(mLock);
    out = WdsRuntimeSettings{};
    std::vector<uint8_t> req;
    uint8_t mask[4];
    // Requested settings: DNS (0x08) | IPv4 addr (0x100) | GW (0x200) | Subnet (0x400) | MTU (0x2000)
    put32(mask, 0x00002708u);
    appendTlv(req, 0x10, mask, sizeof(mask));

    uint8_t tlvs[1024];
    int n = askLocked(kSvcWds, 0x002D, req.data(), req.size(), tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;

    size_t len = 0;
    const uint8_t* v = nullptr;
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x1E, &len)) && len >= 4) {
        out.ipv4Addr = formatIpv4Le(get32(v));
    }
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x20, &len)) && len >= 4) {
        out.ipv4Gateway = formatIpv4Le(get32(v));
    }
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x21, &len)) && len >= 4) {
        out.ipv4Subnet = formatIpv4Le(get32(v));
    }
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x15, &len)) && len >= 4) {
        out.dns1 = formatIpv4Le(get32(v));
    }
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x16, &len)) && len >= 4) {
        out.dns2 = formatIpv4Le(get32(v));
    }
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x29, &len)) && len >= 4) {
        uint32_t m = get32(v);
        if (m >= 1280 && m <= 9000) out.mtu = m;
    }
    return !out.ipv4Addr.empty();
}

// --- QMI_VOICE (0x09, IDL v2 decoded from Lumia 950 XL qcdsp28994.mbn) ---

void QmiQmuxClient::parseVoiceCallsTlvs(const uint8_t* tlvs, size_t tlvLen, bool isIndication,
                                        std::vector<QmiVoiceCall>& outCalls,
                                        uint16_t* outLastEndReason) {
    outCalls.clear();
    const uint8_t tagCalls = isIndication ? 0x01 : 0x10;
    const uint8_t tagNum = isIndication ? 0x10 : 0x11;
    const uint8_t tagName = isIndication ? 0x11 : 0x12;
    const uint8_t tagEnd = isIndication ? 0x14 : 0x18;

    size_t len = 0;
    const uint8_t* v = findTlv(tlvs, tlvLen, tagCalls, &len);
    if (v && len >= 1) {
        uint8_t cnt = v[0];
        size_t off = 1;
        for (uint8_t i = 0; i < cnt && off + 7 <= len; i++, off += 7) {
            QmiVoiceCall c{};
            c.callId = v[off];
            c.callState = v[off + 1];
            c.callType = v[off + 2];
            c.direction = v[off + 3];
            c.mode = v[off + 4];
            c.isMpty = (v[off + 5] != 0);
            outCalls.push_back(std::move(c));
        }
    }

    if ((v = findTlv(tlvs, tlvLen, tagNum, &len)) && len >= 1) {
        uint8_t cnt = v[0];
        size_t off = 1;
        for (uint8_t i = 0; i < cnt && off + 3 <= len; i++) {
            uint8_t cid = v[off];
            uint8_t pi = v[off + 1];
            uint8_t nlen = v[off + 2];
            off += 3;
            if (off + nlen > len) break;
            for (auto& c : outCalls) {
                if (c.callId == cid) {
                    c.numberPi = pi;
                    c.number.assign(reinterpret_cast<const char*>(v + off), nlen);
                    break;
                }
            }
            off += nlen;
        }
    }

    if ((v = findTlv(tlvs, tlvLen, tagName, &len)) && len >= 1) {
        uint8_t cnt = v[0];
        size_t off = 1;
        for (uint8_t i = 0; i < cnt && off + 4 <= len; i++) {
            uint8_t cid = v[off];
            uint8_t pi = v[off + 1];
            // v[off + 2] is coding_scheme
            uint8_t nlen = v[off + 3];
            off += 4;
            if (off + nlen > len) break;
            for (auto& c : outCalls) {
                if (c.callId == cid) {
                    c.namePi = pi;
                    c.name.assign(reinterpret_cast<const char*>(v + off), nlen);
                    break;
                }
            }
            off += nlen;
        }
    }

    if ((v = findTlv(tlvs, tlvLen, tagEnd, &len)) && len >= 1) {
        uint8_t cnt = v[0];
        size_t off = 1;
        for (uint8_t i = 0; i < cnt && off + 3 <= len; i++, off += 3) {
            uint8_t cid = v[off];
            uint16_t reason = get16(v + off + 1);
            if (outLastEndReason && reason != 0) *outLastEndReason = reason;
            for (auto& c : outCalls) {
                if (c.callId == cid) {
                    c.endReason = reason;
                    break;
                }
            }
        }
    }
}

bool QmiQmuxClient::voiceRegisterIndications() {
    std::lock_guard<std::mutex> l(mLock);
    // QMI_VOICE_INDICATION_REGISTER (0x0003): allocates VOICE CID (also enables ALL_CALL_STATUS_IND)
    std::vector<uint8_t> req;
    const uint8_t one = 1;
    appendTlv(req, 0x10, &one, 1);  // DTMF
    appendTlv(req, 0x12, &one, 1);  // sups_notif
    appendTlv(req, 0x16, &one, 1);  // speech_codec
    uint8_t tlvs[256];
    int n = askLocked(kSvcVoice, 0x0003, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::voiceDial(const std::string& number, bool emergency, uint8_t clir,
                              uint8_t emergCat, uint8_t& outCallId) {
    std::lock_guard<std::mutex> l(mLock);
    outCallId = 0;
    if (number.empty()) return false;
    std::vector<uint8_t> req;
    const size_t nlen = std::min<size_t>(number.size(), 81);
    appendTlv(req, 0x01, reinterpret_cast<const uint8_t*>(number.data()),
              static_cast<uint16_t>(nlen));
    const uint8_t ctype = emergency ? 0x09 : 0x00;
    appendTlv(req, 0x10, &ctype, 1);
    if (clir == 1 || clir == 2) {
        // AIDL Dial: CLIR_INVOCATION=1, CLIR_SUPPRESSION=2; QMI: 1=SUPPRESSION, 2=INVOCATION
        const uint8_t qmiClir = (clir == 1) ? 0x02 : 0x01;
        appendTlv(req, 0x11, &qmiClir, 1);
    }
    if (emergency && emergCat != 0) {
        appendTlv(req, 0x14, &emergCat, 1);
    }
    uint8_t tlvs[256];
    int n = askLocked(kSvcVoice, 0x0020, req.data(), req.size(), tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;
    size_t len = 0;
    const uint8_t* v = findTlv(tlvs, static_cast<size_t>(n), 0x10, &len);
    if (v && len >= 1) outCallId = v[0];
    return true;
}

bool QmiQmuxClient::voiceEndCall(uint8_t callId) {
    std::lock_guard<std::mutex> l(mLock);
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, &callId, 1);
    uint8_t tlvs[256];
    int n = askLocked(kSvcVoice, 0x0021, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::voiceAnswerCall(uint8_t callId) {
    std::lock_guard<std::mutex> l(mLock);
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, &callId, 1);
    const uint8_t ctype = 0x00;
    appendTlv(req, 0x10, &ctype, 1);
    uint8_t tlvs[256];
    int n = askLocked(kSvcVoice, 0x0022, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::voiceGetAllCallInfo(std::vector<QmiVoiceCall>& outCalls,
                                        uint16_t* outLastEndReason) {
    std::lock_guard<std::mutex> l(mLock);
    outCalls.clear();
    uint8_t tlvs[2048];
    int n = askLocked(kSvcVoice, 0x002F, nullptr, 0, tlvs, sizeof(tlvs));
    if (n < 0) return false;
    uint16_t err = 0;
    if (!checkResultOk(tlvs, static_cast<size_t>(n), &err)) {
        // ERR_INFO_UNAVAILABLE (0x004A) or NO_EFFECT (0x001A) when zero active calls
        return (err == 0x004A || err == 0x001A);
    }
    parseVoiceCallsTlvs(tlvs, static_cast<size_t>(n), /*isIndication=*/false, outCalls,
                        outLastEndReason);
    return true;
}

bool QmiQmuxClient::voiceManageCalls(uint8_t supsType, uint8_t callId) {
    std::lock_guard<std::mutex> l(mLock);
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, &supsType, 1);
    if (callId != 0) appendTlv(req, 0x10, &callId, 1);
    uint8_t tlvs[256];
    int n = askLocked(kSvcVoice, 0x0031, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::voiceBurstDtmf(uint8_t callId, const std::string& digits, uint8_t onCode,
                                   uint8_t offCode) {
    std::lock_guard<std::mutex> l(mLock);
    if (digits.empty()) return false;
    const size_t dlen = std::min<size_t>(digits.size(), 32);
    std::vector<uint8_t> dinfo;
    dinfo.push_back(callId);
    dinfo.push_back(static_cast<uint8_t>(dlen));
    dinfo.insert(dinfo.end(), digits.begin(), digits.begin() + dlen);
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, dinfo.data(), static_cast<uint16_t>(dinfo.size()));
    const uint8_t timing[2] = {onCode, offCode};
    appendTlv(req, 0x10, timing, 2);
    uint8_t tlvs[256];
    int n = askLocked(kSvcVoice, 0x0028, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::voiceStartContDtmf(uint8_t callId, char digit) {
    std::lock_guard<std::mutex> l(mLock);
    const uint8_t d[2] = {callId, static_cast<uint8_t>(digit)};
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, d, 2);
    uint8_t tlvs[256];
    int n = askLocked(kSvcVoice, 0x0029, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::voiceStopContDtmf(uint8_t callId) {
    std::lock_guard<std::mutex> l(mLock);
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, &callId, 1);
    uint8_t tlvs[256];
    int n = askLocked(kSvcVoice, 0x002A, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

// --- QMI_WMS (0x05, IDL v1 decoded from Lumia 950 XL qcdsp28994.mbn) ---

bool QmiQmuxClient::wmsEnableMtRouting() {
    std::lock_guard<std::mutex> l(mLock);
    // 1. QMI_WMS_SET_EVENT_REPORT (0x0001): TLV 0x10 = report_mt_msg=1, TLV 0x12 = smsc_update=1
    std::vector<uint8_t> req1;
    const uint8_t one = 1;
    appendTlv(req1, 0x10, &one, 1);
    appendTlv(req1, 0x12, &one, 1);
    uint8_t tlvs[256];
    int n = askLocked(kSvcWms, 0x0001, req1.data(), req1.size(), tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;

    // 2. QMI_WMS_SET_ROUTES (0x0032): TLV 0x01 uses 2-byte LE count!
    // Route Class 0/1/3/NONE -> TRANSFER_ONLY (storage=0xFF, value=1), Class 2 -> UIM STORE_AND_NOTIFY
    struct RouteEntry {
        uint8_t msgType;
        uint8_t msgClass;
        uint8_t storage;
        uint8_t value;
    };
    const RouteEntry routes[] = {
            {0, 0, 0xFF, 1},
            {0, 1, 0xFF, 1},
            {0, 2, 0x00, 0},
            {0, 3, 0xFF, 1},
            {0, 4, 0xFF, 1},
    };
    std::vector<uint8_t> rbuf(2 + sizeof(routes));
    put16(rbuf.data(), static_cast<uint16_t>(sizeof(routes) / sizeof(routes[0])));
    memcpy(rbuf.data() + 2, routes, sizeof(routes));
    std::vector<uint8_t> req2;
    appendTlv(req2, 0x01, rbuf.data(), static_cast<uint16_t>(rbuf.size()));
    appendTlv(req2, 0x10, &one, 1);  // transfer_status_report = 1
    n = askLocked(kSvcWms, 0x0032, req2.data(), req2.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::wmsRawSend(const std::vector<uint8_t>& rawPdu, bool expectMore,
                               QmiWmsSendResult& out) {
    std::lock_guard<std::mutex> l(mLock);
    out = QmiWmsSendResult{};
    if (rawPdu.empty() || rawPdu.size() > 255) return false;
    // QMI_WMS_RAW_SEND (0x0020): TLV 0x01 = {u8 fmt=0x06 (GW_PP), u16 raw_len (LE), raw[]}
    std::vector<uint8_t> body(3 + rawPdu.size());
    body[0] = 0x06;
    put16(body.data() + 1, static_cast<uint16_t>(rawPdu.size()));
    memcpy(body.data() + 3, rawPdu.data(), rawPdu.size());
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, body.data(), static_cast<uint16_t>(body.size()));
    if (expectMore) {
        const uint8_t timerSec = 5;
        appendTlv(req, 0x13, &timerSec, 1);
    }
    const uint8_t ims = 0;
    appendTlv(req, 0x14, &ims, 1);

    uint8_t tlvs[512];
    int n = askLocked(kSvcWms, 0x0020, req.data(), req.size(), tlvs, sizeof(tlvs));
    if (n < 0) return false;
    size_t len = 0;
    const uint8_t* v = nullptr;
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x12, &len)) && len >= 3) {
        out.errorCode = static_cast<int32_t>(get16(v));
    }
    if (!checkResultOk(tlvs, static_cast<size_t>(n))) return false;
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len)) && len >= 2) {
        out.messageRef = static_cast<int32_t>(get16(v));
    }
    if ((v = findTlv(tlvs, static_cast<size_t>(n), 0x15, &len)) && len >= 1) {
        const size_t alen = std::min<size_t>(v[0], len - 1);
        static constexpr char kHex[] = "0123456789ABCDEF";
        out.ackPduHex.reserve(alen * 2);
        for (size_t i = 0; i < alen; i++) {
            out.ackPduHex.push_back(kHex[v[1 + i] >> 4]);
            out.ackPduHex.push_back(kHex[v[1 + i] & 0x0F]);
        }
    }
    out.errorCode = 0;
    return true;
}

bool QmiQmuxClient::wmsSendAck(uint32_t transactionId, bool success, uint8_t rpCause,
                               uint8_t tpCause) {
    std::lock_guard<std::mutex> l(mLock);
    // QMI_WMS_SEND_ACK (0x0037 in qcdsp28994.mbn!): TLV 0x01 = {u32 txn_id, u8 proto=1, u8 ok}
    uint8_t ack[6];
    put32(ack, transactionId);
    ack[4] = 0x01;  // WCDMA/GSM (GW)
    ack[5] = success ? 0x01 : 0x00;
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, ack, sizeof(ack));
    if (!success) {
        const uint8_t cause[2] = {rpCause, tpCause};
        appendTlv(req, 0x11, cause, 2);
    }
    const uint8_t ims = 0;
    appendTlv(req, 0x12, &ims, 1);

    uint8_t tlvs[256];
    int n = askLocked(kSvcWms, 0x0037, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::wmsGetSmscAddress(std::string& outSmsc) {
    std::lock_guard<std::mutex> l(mLock);
    outSmsc.clear();
    uint8_t tlvs[256];
    int n = askLocked(kSvcWms, 0x0034, nullptr, 0, tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;
    size_t len = 0;
    const uint8_t* v = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len);
    if (!v || len < 4) return false;
    const size_t dlen = std::min<size_t>(v[3], len - 4);
    outSmsc.assign(reinterpret_cast<const char*>(v + 4), dlen);
    return true;
}

bool QmiQmuxClient::wmsSetSmscAddress(const std::string& digits, const std::string& type) {
    std::lock_guard<std::mutex> l(mLock);
    if (digits.empty() || digits.size() > 21) return false;
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, reinterpret_cast<const uint8_t*>(digits.data()),
              static_cast<uint16_t>(digits.size()));
    if (!type.empty() && type.size() <= 3) {
        appendTlv(req, 0x10, reinterpret_cast<const uint8_t*>(type.data()),
                  static_cast<uint16_t>(type.size()));
    }
    uint8_t tlvs[256];
    int n = askLocked(kSvcWms, 0x0035, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::wmsWriteSim(const std::vector<uint8_t>& rawPdu, uint32_t& outIndex) {
    std::lock_guard<std::mutex> l(mLock);
    outIndex = 0;
    if (rawPdu.empty() || rawPdu.size() > 255) return false;
    // QMI_WMS_RAW_WRITE (0x0021): TLV 0x01 = {u8 storage=0(UIM), u8 fmt=0x06, u16 len, raw[]}
    std::vector<uint8_t> body(4 + rawPdu.size());
    body[0] = 0x00;  // UIM
    body[1] = 0x06;  // GW_PP
    put16(body.data() + 2, static_cast<uint16_t>(rawPdu.size()));
    memcpy(body.data() + 4, rawPdu.data(), rawPdu.size());
    std::vector<uint8_t> req;
    appendTlv(req, 0x01, body.data(), static_cast<uint16_t>(body.size()));
    uint8_t tlvs[256];
    int n = askLocked(kSvcWms, 0x0021, req.data(), req.size(), tlvs, sizeof(tlvs));
    if (n < 0 || !checkResultOk(tlvs, static_cast<size_t>(n))) return false;
    size_t len = 0;
    const uint8_t* v = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len);
    if (v && len >= 4) outIndex = get32(v);
    return true;
}

bool QmiQmuxClient::wmsDeleteSim(uint32_t index) {
    std::lock_guard<std::mutex> l(mLock);
    std::vector<uint8_t> req;
    const uint8_t storage = 0x00;  // UIM
    uint8_t idxBuf[4];
    put32(idxBuf, index);
    const uint8_t mode = 0x01;  // GW
    appendTlv(req, 0x01, &storage, 1);
    appendTlv(req, 0x10, idxBuf, 4);
    appendTlv(req, 0x12, &mode, 1);
    uint8_t tlvs[256];
    int n = askLocked(kSvcWms, 0x0024, req.data(), req.size(), tlvs, sizeof(tlvs));
    return n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n));
}

bool QmiQmuxClient::parseWmsEventInd(const uint8_t* tlvs, size_t tlvLen, QmiWmsMtInd& out) {
    out = QmiWmsMtInd{};
    size_t len = 0;
    const uint8_t* v = nullptr;
    if ((v = findTlv(tlvs, tlvLen, 0x11, &len)) && len >= 8) {
        out.isStoredOnSim = false;
        out.ackRequired = (v[0] == 0);
        out.transactionId = get32(v + 1);
        out.format = v[5];
        const size_t dlen = std::min<size_t>(get16(v + 6), len - 8);
        out.rawPdu.assign(v + 8, v + 8 + dlen);
        return !out.rawPdu.empty();
    }
    if ((v = findTlv(tlvs, tlvLen, 0x10, &len)) && len >= 5) {
        out.isStoredOnSim = true;
        out.simIndex = get32(v + 1);
        return true;
    }
    return false;
}

}  // namespace android::hardware::radio::cityman
