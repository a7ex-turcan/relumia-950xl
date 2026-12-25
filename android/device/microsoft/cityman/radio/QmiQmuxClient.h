/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Thread-safe QMI QMUX client over /dev/wwan0qmi0 (DATA5_CNTL)
 * for Microsoft Lumia 950 XL (MSM8994, Stage-3 Cellular/RIL #18).
 *
 * Covers CTL (0), WDS (1), DMS (2), NAS (3), WMS (5), VOICE (9), UIM (11), and WDA (26),
 * with a dedicated reader thread (only active while connected on modem=1) that demuxes
 * synchronous QMI responses and unsolicited QMI indications (VOICE 0x002E, WMS 0x0001).
 */
#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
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

struct QmiVoiceCall {
    uint8_t callId = 0;
    uint8_t callState = 0;   // 1=ORIG,2=INCOMING,3=ACTIVE,4=CC_IN_PROG,5=ALERT,6=HOLD,7=WAIT,8=DISC,9=END,10=SETUP
    uint8_t callType = 0;    // 0=VOICE, 9=EMERGENCY
    uint8_t direction = 1;   // 1=MO, 2=MT
    uint8_t mode = 2;        // 2=GSM, 3=UMTS, 4=LTE
    bool isMpty = false;
    uint8_t numberPi = 1;    // 1=ALLOWED, 2=RESTRICTED, 3=UNAVAILABLE, 4=PAYPHONE
    std::string number;      // private: NEVER log!
    uint8_t namePi = 3;
    std::string name;        // private: NEVER log!
    uint16_t endReason = 0;
};

struct QmiWmsSendResult {
    int32_t messageRef = 0;
    int32_t errorCode = -1;
    std::string ackPduHex;
};

struct QmiWmsMtInd {
    bool isStoredOnSim = false;
    uint32_t simIndex = 0;
    bool ackRequired = false;
    uint32_t transactionId = 0;
    uint8_t format = 0x06;
    std::vector<uint8_t> rawPdu;  // private: NEVER log!
};

class QmiQmuxClient {
  public:
    static constexpr uint8_t kSvcCtl = 0;
    static constexpr uint8_t kSvcWds = 1;
    static constexpr uint8_t kSvcDms = 2;
    static constexpr uint8_t kSvcNas = 3;
    static constexpr uint8_t kSvcWms = 5;
    static constexpr uint8_t kSvcVoice = 9;
    static constexpr uint8_t kSvcUim = 11;
    static constexpr uint8_t kSvcWda = 26;  // 0x1A

    static constexpr uint8_t kOpModeOnline = 0;
    static constexpr uint8_t kOpModeLowPower = 1;

    using IndCallback = std::function<void(uint8_t service, uint16_t msgId,
                                           const uint8_t* tlvs, size_t tlvLen)>;

    QmiQmuxClient() = default;
    ~QmiQmuxClient();

    void setIndicationCallback(IndCallback cb);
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

    // WDA / WDS (Stage-4 QMAP v1 + IPA v2.0 packet data plumbing)
    bool setWdaQmap(uint32_t epType = 4, uint32_t ifaceId = 0, uint32_t maxDatagrams = 1,
                    uint32_t maxSize = 2048);
    bool bindWdsMuxDataPort(uint32_t epType = 4, uint32_t ifaceId = 0, uint8_t muxId = 1);
    bool startWdsDataCall(const std::string& apn, uint8_t ipFamily, uint32_t& outPacketHandle);
    bool stopWdsDataCall(uint32_t packetHandle);
    bool getWdsRuntimeSettings(WdsRuntimeSettings& out);

    // VOICE (0x09, Stage-3 — decoded from qcdsp28994.mbn IDL)
    bool voiceRegisterIndications();
    bool voiceDial(const std::string& number, bool emergency, uint8_t clir, uint8_t emergCat,
                   uint8_t& outCallId);
    bool voiceEndCall(uint8_t callId);
    bool voiceAnswerCall(uint8_t callId);
    bool voiceGetAllCallInfo(std::vector<QmiVoiceCall>& outCalls, uint16_t* outLastEndReason = nullptr);
    bool voiceManageCalls(uint8_t supsType, uint8_t callId = 0);
    bool voiceBurstDtmf(uint8_t callId, const std::string& digits, uint8_t onCode, uint8_t offCode);
    bool voiceStartContDtmf(uint8_t callId, char digit);
    bool voiceStopContDtmf(uint8_t callId);
    static void parseVoiceCallsTlvs(const uint8_t* tlvs, size_t tlvLen, bool isIndication,
                                    std::vector<QmiVoiceCall>& outCalls,
                                    uint16_t* outLastEndReason = nullptr);

    // WMS (0x05, Stage-3 — decoded from qcdsp28994.mbn IDL)
    bool wmsEnableMtRouting();
    bool wmsRawSend(const std::vector<uint8_t>& rawPdu, bool expectMore, QmiWmsSendResult& out);
    bool wmsSendAck(uint32_t transactionId, bool success, uint8_t rpCause, uint8_t tpCause);
    bool wmsGetSmscAddress(std::string& outSmsc);
    bool wmsSetSmscAddress(const std::string& digits, const std::string& type);
    bool wmsWriteSim(const std::vector<uint8_t>& rawPdu, uint32_t& outIndex);
    bool wmsDeleteSim(uint32_t index);
    static bool parseWmsEventInd(const uint8_t* tlvs, size_t tlvLen, QmiWmsMtInd& out);

  private:
    void readerLoop();
    void stopReaderLocked();
    bool sendQmuxLocked(uint8_t service, uint8_t cid, const uint8_t* sdu, size_t len);
    int sendAndWaitLocked(uint8_t service, uint8_t cid, unsigned int txnId, const uint8_t* sdu,
                          size_t sduLen, uint8_t* ans, size_t ansCap, int timeoutMs = 2500);
    int ensureClientIdLocked(uint8_t service);
    void releaseAllClientIdsLocked();
    int askLocked(uint8_t service, uint16_t msgId, const uint8_t* tlv, size_t tlvLen,
                  uint8_t* outTlvs, size_t outCap);
    static const uint8_t* findTlv(const uint8_t* buf, size_t len, uint8_t type, size_t* outLen);
    static bool checkResultOk(const uint8_t* buf, size_t len, uint16_t* outErr = nullptr);

    mutable std::mutex mLock;
    int mFd = -1;
    int mWakePipe[2] = {-1, -1};
    uint8_t mClientIds[64] = {0};
    uint16_t mTxn = 1;
    uint8_t mCtlTxn = 1;

    // Reader thread + response waiter (synchronized with mRxLock)
    std::atomic<bool> mReaderStop{false};
    std::thread mReader;
    std::mutex mRxLock;
    std::condition_variable mRxCv;
    bool mWaitActive = false;
    bool mWaitDone = false;
    uint8_t mWaitSvc = 0;
    uint8_t mWaitCid = 0;
    unsigned int mWaitTxn = 0;
    std::vector<uint8_t> mWaitSdu;

    std::mutex mIndLock;
    IndCallback mIndCb;
};

}  // namespace android::hardware::radio::cityman
