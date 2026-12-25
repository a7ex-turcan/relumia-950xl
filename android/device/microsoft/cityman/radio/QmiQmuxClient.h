/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Thread-safe QMI QMUX client over /dev/wwan0qmi0 (DATA5_CNTL)
 * for Microsoft Lumia 950 XL (MSM8994, Stage-2 Cellular/RIL #18).
 *
 * Covers CTL (0), WDS (1), DMS (2), NAS (3), UIM (11), and WDA (26).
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
    std::vector<uint8_t> aid;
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
    uint8_t mncDigits = 2;
    std::string opDesc;
    int8_t signalDbm = -125;
    bool hasSignal = false;

    // Stage-2 detailed signal info (QMI_NAS_GET_SIGNAL_INFO 0x004F)
    bool hasLteSignal = false;
    int8_t lteRssiDbm = -125;
    int8_t lteRsrqDb = -20;
    int16_t lteRsrpDbm = -140;
    int16_t lteSnrTenthDb = 0;

    bool hasWcdmaSignal = false;
    int8_t wcdmaRssiDbm = -125;
    int16_t wcdmaEcio = 0;

    bool hasGsmSignal = false;
    int8_t gsmRssiDbm = -125;

    // Stage-2 cell identity (QMI_NAS_GET_CELL_LOCATION_INFO 0x0043)
    bool hasCellLocation = false;
    uint32_t cellId = 0;
    uint16_t lacOrTac = 0;
    uint16_t pciOrPsc = 0;
    uint32_t arfcn = 0;
};

struct WdsRuntimeSettings {
    std::string ipv4Addr;
    std::string ipv4Subnet;
    std::string ipv4Gateway;
    std::string dns1;
    std::string dns2;
    uint32_t mtu = 1500;
};

class QmiQmuxClient {
  public:
    static constexpr uint8_t kSvcCtl = 0;
    static constexpr uint8_t kSvcWds = 1;
    static constexpr uint8_t kSvcDms = 2;
    static constexpr uint8_t kSvcNas = 3;
    static constexpr uint8_t kSvcUim = 11;
    static constexpr uint8_t kSvcWda = 26;  // 0x1A

    static constexpr uint8_t kOpModeOnline = 0;
    static constexpr uint8_t kOpModeLowPower = 1;

    QmiQmuxClient() = default;
    ~QmiQmuxClient();

    bool connect(const char* devPath = "/dev/wwan0qmi0");
    void disconnect();
    bool isConnected() const;

    // DMS
    bool getBasebandRevision(std::string& outRev);
    // Privacy: callers must NEVER log outImei or outSvn.
    bool getImei(std::string& outImei, std::string& outSvn);
    bool getOperatingMode(uint8_t& outMode);
    bool setOperatingMode(uint8_t mode);

    // UIM (Stage 1 + Stage 2 provisioning & private EF reads)
    bool getUimCardStatus(UimSlotInfo& outSlot);
    bool changeProvisioningSession(uint8_t sessionType, bool activate, uint8_t slot,
                                   const std::vector<uint8_t>& aid);
    bool readTransparentEf(uint8_t sessionType, uint16_t fileId,
                           const std::vector<uint8_t>& filePath, uint16_t offset,
                           uint16_t length, std::vector<uint8_t>& outData,
                           uint8_t& outSw1, uint8_t& outSw2);
    // Privacy: callers must NEVER log outImsi or outIccid.
    bool readImsiPrivate(std::string& outImsi);
    bool readIccidPrivate(std::string& outIccid);

    // NAS (Stage 1 + Stage 2 CellLocation + SignalInfo + AutoReg)
    bool getServingSystem(NasServingInfo& outInfo);
    bool setNetworkSelectionAutomatic();

    // WDA / WDS (Stage-2 packet data plumbing)
    bool setWdaRawIp();
    bool startWdsDataCall(const std::string& apn, uint8_t ipFamily, uint32_t& outPacketHandle);
    bool stopWdsDataCall(uint32_t packetHandle);
    bool getWdsRuntimeSettings(WdsRuntimeSettings& out);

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
