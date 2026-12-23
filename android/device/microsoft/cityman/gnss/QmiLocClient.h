/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Raw AF_QIPCRTR client for Qualcomm QMI_LOC v2 (service 16) on MSM8994 (#18).
 * Wire protocol & TLV IDs verified from libqmi qmi-service-loc.json and W10M
 * qcipcrouter8994.sys / qcmbb8994.sys.
 */
#pragma once

#include <aidl/android/hardware/gnss/GnssLocation.h>
#include <aidl/android/hardware/gnss/IGnssCallback.h>

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <set>
#include <string>
#include <thread>
#include <vector>

namespace aidl::android::hardware::gnss::implementation {

class QmiLocClient {
  public:
    struct Callbacks {
        std::function<void(const GnssLocation&)> onLocation;
        std::function<void(const std::vector<IGnssCallback::GnssSvInfo>&)> onSvStatus;
        std::function<void(int64_t, const std::string&)> onNmea;
        std::function<void(IGnssCallback::GnssStatusValue)> onStatus;
        std::function<void()> onRequestTime;
    };

    QmiLocClient();
    ~QmiLocClient();

    void startClient(Callbacks cbs);
    void stopClient();

    bool isConnected() const { return mConnected.load(); }

    void setPositionMode(uint32_t recurrence, uint32_t accuracyLevel, uint32_t minIntervalMs);
    bool startSession();
    bool stopSession();
    void setSvStatusEnabled(bool enable);
    void setNmeaEnabled(bool enable);
    bool injectUtcTime(int64_t utcMs, uint32_t uncertaintyMs, int32_t timeSource = 2);
    bool injectPosition(double lat, double lon, float horUncM, bool hasAlt, float altEllipM,
                        int64_t utcMs);
    bool deleteAidingData(int32_t aidingDataFlags);

  private:
    static constexpr uint32_t kServiceLoc = 16;
    static constexpr uint8_t kSessionId = 1;

    // Event mask: POS(0) | SV(1) | NMEA(2) | INJECT_TIME_REQ(4) | ENGINE(7) | FIX_SESSION(8)
    static constexpr uint64_t kEventMask = 0x0000000000000197ULL;

    bool openQrtrSocket();
    void sendLookup();
    void readerLoop();
    void onServiceUp(uint32_t node, uint32_t port);
    void onServiceDown();
    bool sendQmiReq(uint16_t msgId, const std::vector<uint8_t>& tlvs);
    void handleQmiPacket(const uint8_t* data, size_t len);
    void handlePositionReport(const uint8_t* tlvs, size_t len);
    void handleSvInfo(const uint8_t* tlvs, size_t len);
    void handleNmea(const uint8_t* tlvs, size_t len);
    void handleEngineState(const uint8_t* tlvs, size_t len);
    void handleFixSessionState(const uint8_t* tlvs, size_t len);

    int mSock = -1;
    uint32_t mLocalNode = 0;
    std::atomic<bool> mRunning{false};
    std::atomic<bool> mConnected{false};
    std::thread mReader;

    mutable std::mutex mLock;
    Callbacks mCbs;
    uint32_t mLocNode = 0;
    uint32_t mLocPort = 0;
    uint16_t mNextTxn = 1;

    // Session & reporting preferences
    bool mWantSession = false;
    bool mSvEnabled = false;
    bool mNmeaEnabled = false;
    uint32_t mRecurrence = 1;       // 1 = PERIODIC, 2 = SINGLE
    uint32_t mAccuracyLevel = 3;    // 1 = LOW, 2 = MED, 3 = HIGH
    uint32_t mMinIntervalMs = 1000;

    // Cached raw Qualcomm SV IDs from latest 0x0024 TLV 0x2C (used to set USED_IN_FIX)
    std::set<uint16_t> mUsedSvIds;
    int mSvLogThrottle = 0;
};

}  // namespace aidl::android::hardware::gnss::implementation
