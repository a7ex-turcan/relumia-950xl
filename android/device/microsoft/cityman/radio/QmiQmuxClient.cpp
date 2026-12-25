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

#include <cstring>

namespace android::hardware::radio::cityman {

namespace {

inline void put16(uint8_t* p, uint16_t v) {
    p[0] = static_cast<uint8_t>(v & 0xFF);
    p[1] = static_cast<uint8_t>(v >> 8);
}

inline uint16_t get16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

}  // namespace

QmiQmuxClient::~QmiQmuxClient() {
    disconnect();
}

bool QmiQmuxClient::connect(const char* devPath) {
    std::lock_guard<std::mutex> l(mLock);
    if (mFd >= 0) return true;

    int fd = open(devPath, O_RDWR | O_CLOEXEC);
    if (fd < 0) {
        PLOG(WARNING) << "QmiQmuxClient: open(" << devPath << ") failed";
        return false;
    }
    mFd = fd;
    memset(mClientIds, 0, sizeof(mClientIds));

    // Verify CTL responds by allocating DMS client ID upfront.
    if (ensureClientIdLocked(kSvcDms) < 0) {
        LOG(WARNING) << "QmiQmuxClient: failed to allocate DMS CID on " << devPath;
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

int QmiQmuxClient::recvQmuxLocked(uint8_t service, uint8_t cid, unsigned int txnId, uint8_t* ans,
                                  size_t ansCap, int timeoutMs) {
    if (mFd < 0) return -1;
    uint8_t buf[4096];
    for (int attempts = 0; attempts < 32; attempts++) {
        struct pollfd pfd {};
        pfd.fd = mFd;
        pfd.events = POLLIN;
        int pr = poll(&pfd, 1, timeoutMs);
        if (pr <= 0) return -1;
        if (pfd.revents & (POLLERR | POLLHUP | POLLNVAL)) return -1;

        ssize_t n = read(mFd, buf, sizeof(buf));
        if (n < 6 || buf[0] != 0x01) continue;
        const size_t qmuxLen = get16(buf + 1);
        if (qmuxLen < 5 || qmuxLen + 1 > static_cast<size_t>(n)) continue;
        if (buf[4] != service || (service != kSvcCtl && buf[5] != cid)) continue;

        const uint8_t* sdu = buf + 6;
        const size_t slen = qmuxLen - 5;
        if (service == kSvcCtl) {
            if (slen < 6 || sdu[0] != 0x01 || sdu[1] != (txnId & 0xFF)) continue;
        } else {
            if (slen < 7 || sdu[0] != 0x02 || get16(sdu + 1) != (txnId & 0xFFFF)) continue;
        }
        if (slen > ansCap) return -1;
        memcpy(ans, sdu, slen);
        return static_cast<int>(slen);
    }
    return -1;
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

    if (!sendQmuxLocked(kSvcCtl, 0, sdu, sizeof(sdu))) return -1;
    uint8_t ans[256];
    int n = recvQmuxLocked(kSvcCtl, 0, t, ans, sizeof(ans));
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
        if (sendQmuxLocked(kSvcCtl, 0, sdu, sizeof(sdu))) {
            uint8_t ans[256];
            recvQmuxLocked(kSvcCtl, 0, t, ans, sizeof(ans), 500);
        }
        mClientIds[s] = 0;
    }
}

int QmiQmuxClient::askLocked(uint8_t service, uint16_t msgId, const uint8_t* tlv, size_t tlvLen,
                             uint8_t* outTlvs, size_t outCap) {
    if (mFd < 0 || tlvLen > 240) return -1;
    int cid = ensureClientIdLocked(service);
    if (cid < 0) return -1;

    uint8_t req[256];
    const uint16_t t = (mTxn == 0) ? ++mTxn : mTxn++;
    if (mTxn == 0) mTxn = 1;
    req[0] = 0x00;  // QMI request
    put16(req + 1, t);
    put16(req + 3, msgId);
    put16(req + 5, static_cast<uint16_t>(tlvLen));
    if (tlvLen > 0 && tlv) memcpy(req + 7, tlv, tlvLen);

    if (!sendQmuxLocked(service, static_cast<uint8_t>(cid), req, 7 + tlvLen)) return -1;
    uint8_t ans[4096];
    int n = recvQmuxLocked(service, static_cast<uint8_t>(cid), t, ans, sizeof(ans));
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
    // Keep only the clean single-line firmware ID before any embedded newline or bracketed
    // build metadata so Android's gsm.version.baseband property stays crisp and <= 91 chars.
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
        ai.pin1State = v[7 + aidLen + 1];
        outSlot.apps.push_back(ai);
        v += 7 + aidLen + 7;
    }
    return true;
}

bool QmiQmuxClient::getServingSystem(NasServingInfo& outInfo) {
    std::lock_guard<std::mutex> l(mLock);
    outInfo = NasServingInfo{};
    uint8_t tlvs[1024];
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

    n = askLocked(kSvcNas, 0x0020, nullptr, 0, tlvs, sizeof(tlvs));
    if (n >= 0 && checkResultOk(tlvs, static_cast<size_t>(n))) {
        v = findTlv(tlvs, static_cast<size_t>(n), 0x01, &len);
        if (v && len >= 2) {
            outInfo.signalDbm = static_cast<int8_t>(v[0]);
            outInfo.hasSignal = true;
            if (outInfo.rat == 0) outInfo.rat = v[1];
        }
    }
    return true;
}

}  // namespace android::hardware::radio::cityman
