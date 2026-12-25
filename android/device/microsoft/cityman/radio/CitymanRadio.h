/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Stage-2 AIDL IRadio V4 HAL for Microsoft Lumia 950 XL (MSM8994, #18),
 * built on AOSP libminradio and QmiQmuxClient over /dev/wwan0qmi0.
 */
#pragma once

#include "QmiQmuxClient.h"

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

class ModemController {
  public:
    ModemController();
    ~ModemController();

    void attachHals(std::weak_ptr<CitymanRadioConfig> config,
                    std::weak_ptr<CitymanRadioModem> modem,
                    std::weak_ptr<CitymanRadioSim> sim);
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

  private:
    void watcherLoop();
    void syncModemState(bool readyProp);
    void notifyRadioState(aidl::android::hardware::radio::modem::RadioState state);
    void notifySimChanged();

    mutable std::mutex mLock;
    QmiQmuxClient mQmi;
    bool mActive = false;
    aidl::android::hardware::radio::modem::RadioState mRadioState =
            aidl::android::hardware::radio::modem::RadioState::UNAVAILABLE;
    std::string mBaseband;
    std::string mImei;  // private, never logged
    std::string mSvn;
    UimSlotInfo mLastSlot;

    std::weak_ptr<CitymanRadioConfig> mConfigHal;
    std::weak_ptr<CitymanRadioModem> mModemHal;
    std::weak_ptr<CitymanRadioSim> mSimHal;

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

}  // namespace android::hardware::radio::cityman
