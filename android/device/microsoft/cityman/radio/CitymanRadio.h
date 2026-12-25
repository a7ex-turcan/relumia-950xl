/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Stage-3 AIDL IRadio V4 HAL for Microsoft Lumia 950 XL (MSM8994, #18),
 * built on AOSP libminradio and QmiQmuxClient over /dev/wwan0qmi0.
 */
#pragma once

#include "QmiQmuxClient.h"

#include <aidl/android/hardware/radio/messaging/BnRadioMessaging.h>
#include <aidl/android/hardware/radio/voice/BnRadioVoice.h>
#include <libminradio/GuaranteedCallback.h>
#include <libminradio/RadioSlotBase.h>
#include <libminradio/SlotContext.h>
#include <libminradio/config/RadioConfig.h>
#include <libminradio/data/RadioData.h>
#include <libminradio/modem/RadioModem.h>
#include <libminradio/network/RadioNetwork.h>
#include <libminradio/sim/RadioSim.h>

#include <atomic>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace android::hardware::radio::cityman {

class CitymanRadioConfig;
class CitymanRadioModem;
class CitymanRadioSim;
class CitymanRadioVoice;
class CitymanRadioMessaging;

class ModemController {
  public:
    ModemController();
    ~ModemController();

    void attachHals(std::weak_ptr<CitymanRadioConfig> config,
                    std::weak_ptr<CitymanRadioModem> modem,
                    std::weak_ptr<CitymanRadioSim> sim,
                    std::weak_ptr<CitymanRadioVoice> voice = {},
                    std::weak_ptr<CitymanRadioMessaging> messaging = {});
    void startWatcher();
    void stopWatcher();

    bool isModemActive() const;
    aidl::android::hardware::radio::modem::RadioState radioState() const;
    bool getBaseband(std::string& outRev);
    // Privacy: never log outImei, outSvn, outImsi, or outIccid.
    bool getImei(std::string& outImei, std::string& outSvn);
    bool setRadioPower(bool powerOn, aidl::android::hardware::radio::modem::RadioState& outState);
    bool getUimSlotStatus(UimSlotInfo& outSlot);
    bool getImsiPrivate(std::string& outImsi);
    bool getIccidPrivate(std::string& outIccid);
    bool setUiccSubscription(int32_t appIndex, bool activate);
    bool readTransparentEf(uint16_t fileId, const std::vector<uint8_t>& path, uint16_t offset,
                           uint16_t length, std::vector<uint8_t>& outData,
                           uint8_t& outSw1, uint8_t& outSw2);
    bool getServingSystem(NasServingInfo& outInfo);
    bool setNetworkSelectionAutomatic();
    bool startDataCall(const std::string& apn, uint8_t ipFamily, uint32_t& outHandle,
                       WdsRuntimeSettings& outSettings);
    bool stopDataCall(uint32_t handle);

    // Stage-3 Voice & SMS (QMI_VOICE 0x09 / QMI_WMS 0x05)
    bool voiceDial(const std::string& number, bool emergency, uint8_t clir, uint8_t emergCat);
    bool voiceEndCall(uint8_t callId);
    bool voiceAnswerCall();
    bool voiceGetCurrentCalls(std::vector<QmiVoiceCall>& outCalls);
    bool voiceManageCalls(uint8_t supsType, uint8_t callId = 0);
    bool voiceBurstDtmf(const std::string& digits, int32_t onMs, int32_t offMs);
    bool voiceStartDtmf(char digit);
    bool voiceStopDtmf();
    uint16_t lastCallEndReason() const;

    bool wmsSendSms(const std::string& smscPduHex, const std::string& pduHex, bool expectMore,
                    QmiWmsSendResult& out);
    bool wmsAckLastMtSms(bool success, uint8_t rpCause, uint8_t tpCause);
    bool wmsGetSmsc(std::string& outSmsc);
    bool wmsSetSmsc(const std::string& smsc);
    bool wmsWriteSim(const std::string& smscHex, const std::string& pduHex, uint32_t& outIndex);
    bool wmsDeleteSim(uint32_t index);

  private:
    void watcherLoop();
    void syncModemState(bool readyProp);
    void onQmiIndication(uint8_t service, uint16_t msgId, const uint8_t* tlvs, size_t tlvLen);
    void notifyRadioState(aidl::android::hardware::radio::modem::RadioState state);
    void notifySimChanged();
    uint8_t findActiveOrIncomingCallIdLocked(bool preferIncoming) const;

    mutable std::mutex mLock;
    QmiQmuxClient mQmi;
    bool mActive = false;
    aidl::android::hardware::radio::modem::RadioState mRadioState =
            aidl::android::hardware::radio::modem::RadioState::UNAVAILABLE;
    std::string mBaseband;
    std::string mImei;  // private, never logged
    std::string mSvn;
    UimSlotInfo mLastSlot;

    mutable std::mutex mVoiceWmsLock;
    std::vector<QmiVoiceCall> mCachedCalls;
    uint16_t mLastCallEndReason = 0;
    uint32_t mLastMtSmsTxnId = 0;
    bool mHasPendingMtSmsAck = false;

    std::weak_ptr<CitymanRadioConfig> mConfigHal;
    std::weak_ptr<CitymanRadioModem> mModemHal;
    std::weak_ptr<CitymanRadioSim> mSimHal;
    std::weak_ptr<CitymanRadioVoice> mVoiceHal;
    std::weak_ptr<CitymanRadioMessaging> mMessagingHal;

    std::atomic<bool> mStop{false};
    std::thread mWatcher;
};

class CitymanRadioConfig : public minimal::RadioConfig {
  public:
    explicit CitymanRadioConfig(std::shared_ptr<ModemController> controller);
    void notifySimSlotsStatusChanged();

  protected:
    ::ndk::ScopedAStatus getSimSlotsStatus(int32_t serial) override;

  private:
    std::shared_ptr<ModemController> mController;
};

class CitymanRadioModem : public minimal::RadioModem {
  public:
    CitymanRadioModem(std::shared_ptr<minimal::SlotContext> context,
                      std::shared_ptr<ModemController> controller);
    void notifyRadioStateChanged(aidl::android::hardware::radio::modem::RadioState state);

  protected:
    void onUpdatedResponseFunctions() override;
    ::ndk::ScopedAStatus getBasebandVersion(int32_t serial) override;
    ::ndk::ScopedAStatus getImei(int32_t serial) override;
    ::ndk::ScopedAStatus getModemStackStatus(int32_t serial) override;
    ::ndk::ScopedAStatus setRadioPower(int32_t serial, bool powerOn, bool forEmergencyCall,
                                       bool preferredForEmergencyCall) override;

  private:
    std::shared_ptr<ModemController> mController;
};

class CitymanRadioSim : public minimal::RadioSim {
  public:
    CitymanRadioSim(std::shared_ptr<minimal::SlotContext> context,
                    std::shared_ptr<ModemController> controller);
    void notifySimStatusChanged();

  protected:
    ::ndk::ScopedAStatus getIccCardStatus(int32_t serial) override;
    ::ndk::ScopedAStatus getImsiForApp(int32_t serial, const std::string& aid) override;
    ::ndk::ScopedAStatus iccIoForApp(
            int32_t serial, const ::aidl::android::hardware::radio::sim::IccIo& iccIo) override;
    ::ndk::ScopedAStatus setUiccSubscription(
            int32_t serial,
            const ::aidl::android::hardware::radio::sim::SelectUiccSub& uiccSub) override;

  private:
    std::shared_ptr<ModemController> mController;
};

class CitymanRadioNetwork : public minimal::RadioNetwork {
  public:
    CitymanRadioNetwork(std::shared_ptr<minimal::SlotContext> context,
                        std::shared_ptr<ModemController> controller);

  protected:
    ::ndk::ScopedAStatus getDataRegistrationState(int32_t serial) override;
    ::ndk::ScopedAStatus getVoiceRegistrationState(int32_t serial) override;
    ::ndk::ScopedAStatus getSignalStrength(int32_t serial) override;
    ::ndk::ScopedAStatus getOperator(int32_t serial) override;
    ::ndk::ScopedAStatus getNetworkSelectionMode(int32_t serial) override;
    ::ndk::ScopedAStatus setNetworkSelectionModeAutomatic(int32_t serial) override;
    ::ndk::ScopedAStatus setNetworkSelectionModeManual(
            int32_t serial, const std::string& opNumeric,
            aidl::android::hardware::radio::AccessNetwork ran) override;

  private:
    std::shared_ptr<ModemController> mController;
    bool mManualSelection = false;
};

class CitymanRadioData : public minimal::RadioData {
  public:
    CitymanRadioData(std::shared_ptr<minimal::SlotContext> context,
                     std::shared_ptr<ModemController> controller);

  protected:
    ::ndk::ScopedAStatus setupDataCall(
            int32_t serial, aidl::android::hardware::radio::AccessNetwork accessNetwork,
            const aidl::android::hardware::radio::data::DataProfileInfo& dataProfileInfo,
            bool roamingAllowed, aidl::android::hardware::radio::data::DataRequestReason reason,
            const std::vector<aidl::android::hardware::radio::data::LinkAddress>& addresses,
            const std::vector<std::string>& dnses, int32_t pduSessionId,
            const std::optional<aidl::android::hardware::radio::data::SliceInfo>& sliceInfo,
            bool matchAllRuleAllowed) override;
    ::ndk::ScopedAStatus deactivateDataCall(
            int32_t serial, int32_t cid,
            ::aidl::android::hardware::radio::data::DataRequestReason reason) override;

  private:
    std::shared_ptr<ModemController> mController;
    std::mutex mCallsLock;
    std::map<int32_t, uint32_t> mCidToWdsHandle;
};

class CitymanRadioVoice
    : public minimal::RadioSlotBase,
      public aidl::android::hardware::radio::voice::BnRadioVoice {
  public:
    CitymanRadioVoice(std::shared_ptr<minimal::SlotContext> context,
                      std::shared_ptr<ModemController> controller);
    void notifyCallStateChanged(bool ringing);

  protected:
    ::ndk::ScopedAStatus acceptCall(int32_t serial) override;
    ::ndk::ScopedAStatus cancelPendingUssd(int32_t serial) override;
    ::ndk::ScopedAStatus conference(int32_t serial) override;
    ::ndk::ScopedAStatus dial(int32_t serial,
                              const aidl::android::hardware::radio::voice::Dial& dialInfo) override;
    ::ndk::ScopedAStatus emergencyDial(
            int32_t serial, const aidl::android::hardware::radio::voice::Dial& dialInfo,
            int32_t categories, const std::vector<std::string>& urns,
            aidl::android::hardware::radio::voice::EmergencyCallRouting routing,
            bool hasKnownUserIntentEmergency, bool isTesting) override;
    ::ndk::ScopedAStatus exitEmergencyCallbackMode(int32_t serial) override;
    ::ndk::ScopedAStatus explicitCallTransfer(int32_t serial) override;
    ::ndk::ScopedAStatus getCallForwardStatus(
            int32_t serial,
            const aidl::android::hardware::radio::voice::CallForwardInfo& callInfo) override;
    ::ndk::ScopedAStatus getCallWaiting(int32_t serial, int32_t serviceClass) override;
    ::ndk::ScopedAStatus getClip(int32_t serial) override;
    ::ndk::ScopedAStatus getClir(int32_t serial) override;
    ::ndk::ScopedAStatus getCurrentCalls(int32_t serial) override;
    ::ndk::ScopedAStatus getLastCallFailCause(int32_t serial) override;
    ::ndk::ScopedAStatus getMute(int32_t serial) override;
    ::ndk::ScopedAStatus getPreferredVoicePrivacy(int32_t serial) override;
    ::ndk::ScopedAStatus getTtyMode(int32_t serial) override;
    ::ndk::ScopedAStatus handleStkCallSetupRequestFromSim(int32_t serial, bool accept) override;
    ::ndk::ScopedAStatus hangup(int32_t serial, int32_t gsmIndex) override;
    ::ndk::ScopedAStatus hangupForegroundResumeBackground(int32_t serial) override;
    ::ndk::ScopedAStatus hangupWaitingOrBackground(int32_t serial) override;
    ::ndk::ScopedAStatus isVoNrEnabled(int32_t serial) override;
    ::ndk::ScopedAStatus rejectCall(int32_t serial) override;
    ::ndk::ScopedAStatus responseAcknowledgement() override;
    ::ndk::ScopedAStatus sendBurstDtmf(int32_t serial, const std::string& dtmf, int32_t on,
                                       int32_t off) override;
    ::ndk::ScopedAStatus sendCdmaFeatureCode(int32_t serial,
                                             const std::string& featureCode) override;
    ::ndk::ScopedAStatus sendDtmf(int32_t serial, const std::string& s) override;
    ::ndk::ScopedAStatus sendUssd(int32_t serial, const std::string& ussd) override;
    ::ndk::ScopedAStatus separateConnection(int32_t serial, int32_t gsmIndex) override;
    ::ndk::ScopedAStatus setCallForward(
            int32_t serial,
            const aidl::android::hardware::radio::voice::CallForwardInfo& callInfo) override;
    ::ndk::ScopedAStatus setCallWaiting(int32_t serial, bool enable,
                                        int32_t serviceClass) override;
    ::ndk::ScopedAStatus setClir(int32_t serial, int32_t status) override;
    ::ndk::ScopedAStatus setMute(int32_t serial, bool enable) override;
    ::ndk::ScopedAStatus setPreferredVoicePrivacy(int32_t serial, bool enable) override;
    ::ndk::ScopedAStatus setResponseFunctions(
            const std::shared_ptr<aidl::android::hardware::radio::voice::IRadioVoiceResponse>&
                    radioVoiceResponse,
            const std::shared_ptr<aidl::android::hardware::radio::voice::IRadioVoiceIndication>&
                    radioVoiceIndication) override;
    ::ndk::ScopedAStatus setTtyMode(
            int32_t serial, aidl::android::hardware::radio::voice::TtyMode mode) override;
    ::ndk::ScopedAStatus setVoNrEnabled(int32_t serial, bool enable) override;
    ::ndk::ScopedAStatus startDtmf(int32_t serial, const std::string& s) override;
    ::ndk::ScopedAStatus stopDtmf(int32_t serial) override;
    ::ndk::ScopedAStatus switchWaitingOrHoldingAndActive(int32_t serial) override;

  private:
    minimal::GuaranteedCallback<aidl::android::hardware::radio::voice::IRadioVoiceIndication,
                                aidl::android::hardware::radio::voice::IRadioVoiceIndicationDefault,
                                true>
            indicate;
    minimal::GuaranteedCallback<aidl::android::hardware::radio::voice::IRadioVoiceResponse,
                                aidl::android::hardware::radio::voice::IRadioVoiceResponseDefault>
            respond;
    std::shared_ptr<ModemController> mController;
    std::atomic<bool> mMuted{false};
};

class CitymanRadioMessaging
    : public minimal::RadioSlotBase,
      public aidl::android::hardware::radio::messaging::BnRadioMessaging {
  public:
    CitymanRadioMessaging(std::shared_ptr<minimal::SlotContext> context,
                          std::shared_ptr<ModemController> controller);
    void notifyNewGsmSms(const std::vector<uint8_t>& pdu);
    void notifyNewSmsOnSim(int32_t index);

  protected:
    ::ndk::ScopedAStatus acknowledgeIncomingGsmSmsWithPdu(int32_t serial, bool success,
                                                          const std::string& ackPdu) override;
    ::ndk::ScopedAStatus acknowledgeLastIncomingCdmaSms(
            int32_t serial,
            const aidl::android::hardware::radio::messaging::CdmaSmsAck& smsAck) override;
    ::ndk::ScopedAStatus acknowledgeLastIncomingGsmSms(
            int32_t serial, bool success,
            aidl::android::hardware::radio::messaging::SmsAcknowledgeFailCause cause) override;
    ::ndk::ScopedAStatus deleteSmsOnRuim(int32_t serial, int32_t index) override;
    ::ndk::ScopedAStatus deleteSmsOnSim(int32_t serial, int32_t index) override;
    ::ndk::ScopedAStatus getCdmaBroadcastConfig(int32_t serial) override;
    ::ndk::ScopedAStatus getGsmBroadcastConfig(int32_t serial) override;
    ::ndk::ScopedAStatus getSmscAddress(int32_t serial) override;
    ::ndk::ScopedAStatus reportSmsMemoryStatus(int32_t serial, bool available) override;
    ::ndk::ScopedAStatus responseAcknowledgement() override;
    ::ndk::ScopedAStatus sendCdmaSms(
            int32_t serial,
            const aidl::android::hardware::radio::messaging::CdmaSmsMessage& sms) override;
    ::ndk::ScopedAStatus sendCdmaSmsExpectMore(
            int32_t serial,
            const aidl::android::hardware::radio::messaging::CdmaSmsMessage& sms) override;
    ::ndk::ScopedAStatus sendImsSms(
            int32_t serial,
            const aidl::android::hardware::radio::messaging::ImsSmsMessage& message) override;
    ::ndk::ScopedAStatus sendSms(
            int32_t serial,
            const aidl::android::hardware::radio::messaging::GsmSmsMessage& message) override;
    ::ndk::ScopedAStatus sendSmsExpectMore(
            int32_t serial,
            const aidl::android::hardware::radio::messaging::GsmSmsMessage& message) override;
    ::ndk::ScopedAStatus setCdmaBroadcastActivation(int32_t serial, bool activate) override;
    ::ndk::ScopedAStatus setCdmaBroadcastConfig(
            int32_t serial,
            const std::vector<
                    aidl::android::hardware::radio::messaging::CdmaBroadcastSmsConfigInfo>&
                    configInfo) override;
    ::ndk::ScopedAStatus setGsmBroadcastActivation(int32_t serial, bool activate) override;
    ::ndk::ScopedAStatus setGsmBroadcastConfig(
            int32_t serial,
            const std::vector<
                    aidl::android::hardware::radio::messaging::GsmBroadcastSmsConfigInfo>&
                    configInfo) override;
    ::ndk::ScopedAStatus setResponseFunctions(
            const std::shared_ptr<
                    aidl::android::hardware::radio::messaging::IRadioMessagingResponse>&
                    radioMessagingResponse,
            const std::shared_ptr<
                    aidl::android::hardware::radio::messaging::IRadioMessagingIndication>&
                    radioMessagingIndication) override;
    ::ndk::ScopedAStatus setSmscAddress(int32_t serial, const std::string& smsc) override;
    ::ndk::ScopedAStatus writeSmsToRuim(
            int32_t serial,
            const aidl::android::hardware::radio::messaging::CdmaSmsWriteArgs& cdmaSms) override;
    ::ndk::ScopedAStatus writeSmsToSim(
            int32_t serial,
            const aidl::android::hardware::radio::messaging::SmsWriteArgs& smsWriteArgs) override;

  private:
    minimal::GuaranteedCallback<
            aidl::android::hardware::radio::messaging::IRadioMessagingIndication,
            aidl::android::hardware::radio::messaging::IRadioMessagingIndicationDefault, true>
            indicate;
    minimal::GuaranteedCallback<
            aidl::android::hardware::radio::messaging::IRadioMessagingResponse,
            aidl::android::hardware::radio::messaging::IRadioMessagingResponseDefault>
            respond;
    std::shared_ptr<ModemController> mController;
};

}  // namespace android::hardware::radio::cityman
