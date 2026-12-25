/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Minimal thread-safe QMI QMUX client over /dev/wwan0qmi0 (DATA5_CNTL)
 * for Microsoft Lumia 950 XL (MSM8994, Stage-1 Cellular/RIL #18).
 */
#pragma once

#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace android::hardware::radio::cityman {

struct UimAppInfo {
    uint8_t appType = 0;   // 1=SIM, 2=USIM, 3=RUIM, 4=CSIM, 5=ISIM
    uint8_t appState = 0;  // 1=detected, 2=PIN1, 3=PUK1, 7=ready
    uint8_t pin1State = 0; // 1=en_not_ver, 2=en_ver, 3=disabled, 4=blocked
};

struct UimSlotInfo {
    uint8_t cardState = 0;  // 0=absent, 1=present, 2=error
    uint8_t errorCode = 0;
    std::vector<UimAppInfo> apps;
};

struct NasServingInfo {
    uint8_t regState = 0;  // 0=not reg not searching, 1=registered, 2=searching, 3=denied
    uint8_t rat = 0;       // 4=GSM, 5=UMTS, 8=LTE
    uint16_t mcc = 0;
    uint16_t mnc = 0;
    std::string opDesc;
    int8_t signalDbm = -125;
    bool hasSignal = false;
};

class QmiQmuxClient {
  public:
    static constexpr uint8_t kSvcCtl = 0;
    static constexpr uint8_t kSvcDms = 2;
    static constexpr uint8_t kSvcNas = 3;
    static constexpr uint8_t kSvcUim = 11;

    static constexpr uint8_t kOpModeOnline = 0;
    static constexpr uint8_t kOpModeLowPower = 1;

    QmiQmuxClient() = default;
    ~QmiQmuxClient();

    bool connect(const char* devPath = "/dev/wwan0qmi0");
    void disconnect();
    bool isConnected() const;

    bool getBasebandRevision(std::string& outRev);
    // Privacy: callers must NEVER log outImei or outSvn.
    bool getImei(std::string& outImei, std::string& outSvn);
    bool getOperatingMode(uint8_t& outMode);
    bool setOperatingMode(uint8_t mode);
    bool getUimCardStatus(UimSlotInfo& outSlot);
    bool getServingSystem(NasServingInfo& outInfo);

  private:
    bool sendQmuxLocked(uint8_t service, uint8_t cid, const uint8_t* sdu, size_t len);
    int recvQmuxLocked(uint8_t service, uint8_t cid, unsigned int txnId, uint8_t* ans,
                       size_t ansCap, int timeoutMs = 2500);
    int ensureClientIdLocked(uint8_t service);
    void releaseAllClientIdsLocked();
    int askLocked(uint8_t service, uint16_t msgId, const uint8_t* tlv, size_t tlvLen,
                  uint8_t* outTlvs, size_t outCap);
    static const uint8_t* findTlv(const uint8_t* buf, size_t len, uint8_t type, size_t* outLen);
    static bool checkResultOk(const uint8_t* buf, size_t len, uint16_t* outErr = nullptr);

    mutable std::mutex mLock;
    int mFd = -1;
    uint8_t mClientIds[32] = {0};
    uint16_t mTxn = 1;
    uint8_t mCtlTxn = 1;
};

}  // namespace android::hardware::radio::cityman
