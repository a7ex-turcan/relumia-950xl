/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "cityman-radio"

#include "CitymanRadio.h"

#include <aidl/android/hardware/radio/RadioConst.h>
#include <aidl/android/hardware/radio/RadioError.h>
#include <aidl/android/hardware/radio/RadioIndicationType.h>
#include <aidl/android/hardware/radio/config/MultipleEnabledProfilesMode.h>
#include <android-base/logging.h>
#include <android-base/properties.h>
#include <libminradio/network/structs.h>
#include <libminradio/response.h>
#include <sys/system_properties.h>

#include <chrono>
#include <cstdio>

namespace android::hardware::radio::cityman {

using ::aidl::android::hardware::radio::AccessNetwork;
using ::aidl::android::hardware::radio::RadioConst;
using ::aidl::android::hardware::radio::RadioError;
using ::aidl::android::hardware::radio::RadioIndicationType;
using ::aidl::android::hardware::radio::RadioTechnology;
using ::android::hardware::radio::minimal::errorResponse;
using ::android::hardware::radio::minimal::noError;
using ::android::hardware::radio::minimal::notSupported;
using ::ndk::ScopedAStatus;

namespace aidlConfig = ::aidl::android::hardware::radio::config;
namespace aidlData = ::aidl::android::hardware::radio::data;
namespace aidlModem = ::aidl::android::hardware::radio::modem;
namespace aidlNet = ::aidl::android::hardware::radio::network;
namespace aidlSim = ::aidl::android::hardware::radio::sim;

namespace {

constexpr const char* kModemReadyProp = "vendor.cityman.modem.ready";

aidlSim::CardStatus buildCardStatus(const UimSlotInfo& slot) {
    aidlSim::CardStatus cs{};
    if (slot.cardState == 1) {
        cs.cardState = aidlSim::CardStatus::STATE_PRESENT;
    } else if (slot.cardState == 2 && !slot.apps.empty()) {
        cs.cardState = aidlSim::CardStatus::STATE_ERROR;
    } else {
        // Qualcomm UIM reports cardState=2 (NO_ATR_RECEIVED / power-down) on an empty SIM tray;
        // expose STATE_ABSENT consistently with getSimSlotsStatus().
        cs.cardState = aidlSim::CardStatus::STATE_ABSENT;
    }
    cs.universalPinState = aidlSim::PinState::UNKNOWN;
    cs.gsmUmtsSubscriptionAppIndex = -1;
    cs.cdmaSubscriptionAppIndex = -1;
    cs.imsSubscriptionAppIndex = -1;
    cs.slotMap.physicalSlotId = 0;
    cs.slotMap.portId = 0;
    cs.supportedMepMode = aidlConfig::MultipleEnabledProfilesMode::NONE;

    for (size_t i = 0; i < slot.apps.size(); i++) {
        const auto& a = slot.apps[i];
        aidlSim::AppStatus app{};
        switch (a.appType) {
            case 1: app.appType = aidlSim::AppStatus::APP_TYPE_SIM; break;
            case 2: app.appType = aidlSim::AppStatus::APP_TYPE_USIM; break;
            case 3: app.appType = aidlSim::AppStatus::APP_TYPE_RUIM; break;
            case 4: app.appType = aidlSim::AppStatus::APP_TYPE_CSIM; break;
            case 5: app.appType = aidlSim::AppStatus::APP_TYPE_ISIM; break;
            default: app.appType = aidlSim::AppStatus::APP_TYPE_UNKNOWN; break;
        }
        switch (a.appState) {
            case 1: app.appState = aidlSim::AppStatus::APP_STATE_DETECTED; break;
            case 2: app.appState = aidlSim::AppStatus::APP_STATE_PIN; break;
            case 3: app.appState = aidlSim::AppStatus::APP_STATE_PUK; break;
            case 4: app.appState = aidlSim::AppStatus::APP_STATE_SUBSCRIPTION_PERSO; break;
            case 7: app.appState = aidlSim::AppStatus::APP_STATE_READY; break;
            default: app.appState = aidlSim::AppStatus::APP_STATE_UNKNOWN; break;
        }
        switch (a.pin1State) {
            case 1: app.pin1 = aidlSim::PinState::ENABLED_NOT_VERIFIED; break;
            case 2: app.pin1 = aidlSim::PinState::ENABLED_VERIFIED; break;
            case 3: app.pin1 = aidlSim::PinState::DISABLED; break;
            case 4: app.pin1 = aidlSim::PinState::ENABLED_BLOCKED; break;
            case 5: app.pin1 = aidlSim::PinState::ENABLED_PERM_BLOCKED; break;
            default: app.pin1 = aidlSim::PinState::UNKNOWN; break;
        }
        app.persoSubstate = aidlSim::PersoSubstate::UNKNOWN;
        if (cs.gsmUmtsSubscriptionAppIndex < 0 && (a.appType == 1 || a.appType == 2)) {
            cs.gsmUmtsSubscriptionAppIndex = static_cast<int32_t>(i);
        }
        cs.applications.push_back(app);
    }
    return cs;
}

RadioTechnology mapQmiRat(uint8_t rat) {
    switch (rat) {
        case 4: return RadioTechnology::GSM;
        case 5: return RadioTechnology::UMTS;
        case 8: return RadioTechnology::LTE;
        case 9: return RadioTechnology::TD_SCDMA;
        default: return RadioTechnology::UNKNOWN;
    }
}

aidlNet::RegState mapQmiRegState(uint8_t st) {
    switch (st) {
        case 1: return aidlNet::RegState::REG_HOME;
        case 2: return aidlNet::RegState::NOT_REG_MT_SEARCHING_OP;
        case 3: return aidlNet::RegState::REG_DENIED;
        case 4: return aidlNet::RegState::UNKNOWN;
        default: return aidlNet::RegState::NOT_REG_MT_NOT_SEARCHING_OP;
    }
}

}  // namespace

// --- ModemController ---

ModemController::ModemController() = default;

ModemController::~ModemController() {
    stopWatcher();
}

void ModemController::attachHals(std::weak_ptr<CitymanRadioConfig> config,
                                 std::weak_ptr<CitymanRadioModem> modem,
                                 std::weak_ptr<CitymanRadioSim> sim) {
    std::lock_guard<std::mutex> l(mLock);
    mConfigHal = std::move(config);
    mModemHal = std::move(modem);
    mSimHal = std::move(sim);
}

void ModemController::startWatcher() {
    mStop.store(false);
    // Sync initial state before starting the zero-wakeup futex watcher.
    const bool readyNow = (android::base::GetProperty(kModemReadyProp, "0") == "1");
    syncModemState(readyNow);
    mWatcher = std::thread(&ModemController::watcherLoop, this);
}

void ModemController::stopWatcher() {
    mStop.store(true);
    if (mWatcher.joinable()) mWatcher.detach();
    mQmi.disconnect();
}

void ModemController::watcherLoop() {
    // Zero-wakeup wait on property changes via Bionic's __system_property_wait futex.
    uint32_t lastGlobalSerial = __system_property_area_serial();
    while (!mStop.load()) {
        const prop_info* pi = __system_property_find(kModemReadyProp);
        if (pi) {
            uint32_t serial = __system_property_serial(pi);
            uint32_t newSerial = serial;
            __system_property_wait(pi, serial, &newSerial, nullptr);
        } else {
            uint32_t newGlobal = lastGlobalSerial;
            __system_property_wait(nullptr, lastGlobalSerial, &newGlobal, nullptr);
            lastGlobalSerial = newGlobal;
        }
        if (mStop.load()) break;
        const bool readyNow = (android::base::GetProperty(kModemReadyProp, "0") == "1");
        syncModemState(readyNow);
    }
}

void ModemController::syncModemState(bool readyProp) {
    aidlModem::RadioState newState = aidlModem::RadioState::UNAVAILABLE;
    bool stateChanged = false;
    bool becameActive = false;

    {
        std::lock_guard<std::mutex> l(mLock);
        if (!readyProp) {
            if (mActive || mRadioState != aidlModem::RadioState::UNAVAILABLE) {
                LOG(INFO) << "cityman-radio: modem stopped -> disconnecting /dev/wwan0qmi0 (UNAVAILABLE)";
                mQmi.disconnect();
                mActive = false;
                mBaseband.clear();
                mImei.clear();
                mSvn.clear();
                mLastSlot = UimSlotInfo{};
                mRadioState = aidlModem::RadioState::UNAVAILABLE;
                newState = mRadioState;
                stateChanged = true;
            }
        } else if (!mActive) {
            // Wait briefly if /dev/wwan0qmi0 is still settling its ueventd permissions.
            bool opened = false;
            for (int tries = 0; tries < 6 && !opened; tries++) {
                opened = mQmi.connect("/dev/wwan0qmi0");
                if (!opened) std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
            if (opened) {
                std::string rev, imei, svn;
                mQmi.getBasebandRevision(rev);
                // Privacy: keep IMEI/SVN strictly in memory, NEVER log!
                const bool hasImei = mQmi.getImei(imei, svn);
                uint8_t opMode = QmiQmuxClient::kOpModeLowPower;
                mQmi.getOperatingMode(opMode);
                UimSlotInfo slot;
                mQmi.getUimCardStatus(slot);

                mActive = true;
                mBaseband = rev;
                mImei = imei;
                mSvn = svn;
                mLastSlot = slot;
                mRadioState = (opMode == QmiQmuxClient::kOpModeOnline)
                                      ? aidlModem::RadioState::ON
                                      : aidlModem::RadioState::OFF;
                newState = mRadioState;
                stateChanged = true;
                becameActive = true;

                const char* cardStr =
                        (slot.cardState == 1) ? "PRESENT"
                                              : ((slot.cardState == 2 && !slot.apps.empty()) ? "ERROR"
                                                                                             : "ABSENT");
                LOG(INFO) << "cityman-radio: QMUX connected: baseband='" << mBaseband
                          << "' imeiPresent=" << (hasImei ? "yes" : "no")
                          << " opMode=" << static_cast<int>(opMode)
                          << " sim=" << cardStr << " apps=" << slot.apps.size();
            } else {
                LOG(WARNING) << "cityman-radio: vendor.cityman.modem.ready=1 but /dev/wwan0qmi0 unavailable";
            }
        }
    }

    if (stateChanged) {
        notifyRadioState(newState);
        if (becameActive) notifySimChanged();
    }
}

void ModemController::notifyRadioState(aidlModem::RadioState state) {
    std::shared_ptr<CitymanRadioModem> modem;
    {
        std::lock_guard<std::mutex> l(mLock);
        modem = mModemHal.lock();
    }
    if (modem) modem->notifyRadioStateChanged(state);
}

void ModemController::notifySimChanged() {
    std::shared_ptr<CitymanRadioSim> sim;
    std::shared_ptr<CitymanRadioConfig> cfg;
    {
        std::lock_guard<std::mutex> l(mLock);
        sim = mSimHal.lock();
        cfg = mConfigHal.lock();
    }
    if (sim) sim->notifySimStatusChanged();
    if (cfg) cfg->notifySimSlotsStatusChanged();
}

bool ModemController::isModemActive() const {
    std::lock_guard<std::mutex> l(mLock);
    return mActive;
}

aidlModem::RadioState ModemController::radioState() const {
    std::lock_guard<std::mutex> l(mLock);
    return mRadioState;
}

bool ModemController::getBaseband(std::string& outRev) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    if (mBaseband.empty()) mQmi.getBasebandRevision(mBaseband);
    outRev = mBaseband;
    return !outRev.empty();
}

bool ModemController::getImei(std::string& outImei, std::string& outSvn) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    if (mImei.empty()) mQmi.getImei(mImei, mSvn);
    outImei = mImei;
    outSvn = mSvn;
    return !outImei.empty();
}

bool ModemController::setRadioPower(bool powerOn, aidlModem::RadioState& outState) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) {
        outState = aidlModem::RadioState::UNAVAILABLE;
        return false;
    }
    const uint8_t targetMode =
            powerOn ? QmiQmuxClient::kOpModeOnline : QmiQmuxClient::kOpModeLowPower;
    if (!mQmi.setOperatingMode(targetMode)) {
        outState = mRadioState;
        return false;
    }
    mRadioState = powerOn ? aidlModem::RadioState::ON : aidlModem::RadioState::OFF;
    outState = mRadioState;
    LOG(INFO) << "cityman-radio: setRadioPower(" << (powerOn ? "ON" : "OFF")
              << ") -> DMS mode " << static_cast<int>(targetMode);
    return true;
}

bool ModemController::getUimSlotStatus(UimSlotInfo& outSlot) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    if (mQmi.getUimCardStatus(mLastSlot)) {
        outSlot = mLastSlot;
        return true;
    }
    outSlot = mLastSlot;
    return true;
}

bool ModemController::getServingSystem(NasServingInfo& outInfo) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.getServingSystem(outInfo);
}

// --- CitymanRadioConfig ---

CitymanRadioConfig::CitymanRadioConfig(std::shared_ptr<ModemController> controller)
    : mController(std::move(controller)) {}

void CitymanRadioConfig::notifySimSlotsStatusChanged() {
    UimSlotInfo slot;
    const bool active = mController->getUimSlotStatus(slot);
    aidlConfig::SimSlotStatus st{};
    st.cardState = (active && slot.cardState == 1) ? aidlSim::CardStatus::STATE_PRESENT
                                                   : aidlSim::CardStatus::STATE_ABSENT;
    aidlConfig::SimPortInfo port{};
    port.logicalSlotId = 0;
    port.portActive = true;
    st.portInfo = {port};
    indicate()->simSlotsStatusChanged(RadioIndicationType::UNSOLICITED, {st});
}

ScopedAStatus CitymanRadioConfig::getSimSlotsStatus(int32_t serial) {
    UimSlotInfo slot;
    const bool active = mController->getUimSlotStatus(slot);
    aidlConfig::SimSlotStatus st{};
    st.cardState = (active && slot.cardState == 1) ? aidlSim::CardStatus::STATE_PRESENT
                                                   : aidlSim::CardStatus::STATE_ABSENT;
    aidlConfig::SimPortInfo port{};
    port.logicalSlotId = 0;
    port.portActive = true;
    st.portInfo = {port};
    respond()->getSimSlotsStatusResponse(noError(serial), {st});
    return ScopedAStatus::ok();
}

// --- CitymanRadioModem ---

CitymanRadioModem::CitymanRadioModem(std::shared_ptr<minimal::SlotContext> context,
                                     std::shared_ptr<ModemController> controller)
    : minimal::RadioModem(std::move(context),
                          {RadioTechnology::LTE, RadioTechnology::UMTS, RadioTechnology::GSM}),
      mController(std::move(controller)) {}

void CitymanRadioModem::notifyRadioStateChanged(aidlModem::RadioState state) {
    indicate()->radioStateChanged(RadioIndicationType::UNSOLICITED, state);
}

void CitymanRadioModem::onUpdatedResponseFunctions() {
    indicate()->rilConnected(RadioIndicationType::UNSOLICITED);
    indicate()->radioStateChanged(RadioIndicationType::UNSOLICITED, mController->radioState());
}

ScopedAStatus CitymanRadioModem::getBasebandVersion(int32_t serial) {
    std::string rev;
    if (!mController->getBaseband(rev)) {
        respond()->getBasebandVersionResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), "");
        return ScopedAStatus::ok();
    }
    respond()->getBasebandVersionResponse(noError(serial), rev);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioModem::getImei(int32_t serial) {
    std::string imei, svn;
    if (!mController->getImei(imei, svn)) {
        respond()->getImeiResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), {});
        return ScopedAStatus::ok();
    }
    aidlModem::ImeiInfo info{};
    info.type = aidlModem::ImeiInfo::ImeiType::PRIMARY;
    info.imei = imei;
    info.svn = svn;
    respond()->getImeiResponse(noError(serial), info);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioModem::getModemStackStatus(int32_t serial) {
    respond()->getModemStackStatusResponse(noError(serial), mController->isModemActive());
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioModem::setRadioPower(int32_t serial, bool powerOn, bool /*forEmergency*/,
                                               bool /*preferredForEmergency*/) {
    aidlModem::RadioState newState = aidlModem::RadioState::UNAVAILABLE;
    if (!mController->setRadioPower(powerOn, newState)) {
        respond()->setRadioPowerResponse(
                errorResponse(serial, mController->isModemActive()
                                              ? RadioError::GENERIC_FAILURE
                                              : RadioError::RADIO_NOT_AVAILABLE));
        indicate()->radioStateChanged(RadioIndicationType::UNSOLICITED, newState);
        return ScopedAStatus::ok();
    }
    respond()->setRadioPowerResponse(noError(serial));
    indicate()->radioStateChanged(RadioIndicationType::UNSOLICITED, newState);
    return ScopedAStatus::ok();
}

// --- CitymanRadioSim ---

CitymanRadioSim::CitymanRadioSim(std::shared_ptr<minimal::SlotContext> context,
                                 std::shared_ptr<ModemController> controller)
    : minimal::RadioSim(std::move(context)), mController(std::move(controller)) {}

void CitymanRadioSim::notifySimStatusChanged() {
    indicate()->simStatusChanged(RadioIndicationType::UNSOLICITED);
}

ScopedAStatus CitymanRadioSim::getIccCardStatus(int32_t serial) {
    UimSlotInfo slot;
    if (!mController->getUimSlotStatus(slot)) {
        respond()->getIccCardStatusResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), {});
        return ScopedAStatus::ok();
    }
    respond()->getIccCardStatusResponse(noError(serial), buildCardStatus(slot));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioSim::getImsiForApp(int32_t serial, const std::string& /*aid*/) {
    const auto err = mController->isModemActive() ? RadioError::SIM_ABSENT
                                                  : RadioError::RADIO_NOT_AVAILABLE;
    respond()->getImsiForAppResponse(errorResponse(serial, err), "");
    return ScopedAStatus::ok();
}

// --- CitymanRadioNetwork ---

CitymanRadioNetwork::CitymanRadioNetwork(std::shared_ptr<minimal::SlotContext> context,
                                         std::shared_ptr<ModemController> controller)
    : minimal::RadioNetwork(std::move(context)), mController(std::move(controller)) {}

ScopedAStatus CitymanRadioNetwork::getDataRegistrationState(int32_t serial) {
    NasServingInfo nas;
    if (!mController->getServingSystem(nas)) {
        respond()->getDataRegistrationStateResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), {});
        return ScopedAStatus::ok();
    }
    aidlNet::RegStateResult res{};
    res.regState = mapQmiRegState(nas.regState);
    res.rat = mapQmiRat(nas.rat);
    res.reasonForDenial = aidlNet::RegistrationFailCause::NONE;
    respond()->getDataRegistrationStateResponse(noError(serial), res);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioNetwork::getVoiceRegistrationState(int32_t serial) {
    NasServingInfo nas;
    if (!mController->getServingSystem(nas)) {
        respond()->getVoiceRegistrationStateResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), {});
        return ScopedAStatus::ok();
    }
    aidlNet::RegStateResult res{};
    res.regState = mapQmiRegState(nas.regState);
    res.rat = mapQmiRat(nas.rat);
    res.reasonForDenial = aidlNet::RegistrationFailCause::NONE;
    respond()->getVoiceRegistrationStateResponse(noError(serial), res);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioNetwork::getSignalStrength(int32_t serial) {
    NasServingInfo nas;
    if (!mController->getServingSystem(nas)) {
        respond()->getSignalStrengthResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), {});
        return ScopedAStatus::ok();
    }
    auto sig = minimal::structs::makeSignalStrength();
    if (nas.hasSignal && nas.signalDbm > -125 && nas.signalDbm < 0) {
        if (nas.rat == 8) {
            sig.lte.rsrp = static_cast<int32_t>(-nas.signalDbm);
        } else {
            sig.gsm.signalStrength =
                    std::clamp<int32_t>((static_cast<int32_t>(nas.signalDbm) + 113) / 2, 0, 31);
        }
    }
    respond()->getSignalStrengthResponse(noError(serial), sig);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioNetwork::getOperator(int32_t serial) {
    NasServingInfo nas;
    if (!mController->getServingSystem(nas)) {
        respond()->getOperatorResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), "",
                                       "", "");
        return ScopedAStatus::ok();
    }
    char numeric[16] = "";
    if (nas.mcc > 0) snprintf(numeric, sizeof(numeric), "%03u%02u", nas.mcc, nas.mnc);
    respond()->getOperatorResponse(noError(serial), nas.opDesc, nas.opDesc, numeric);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioNetwork::getNetworkSelectionMode(int32_t serial) {
    if (!mController->isModemActive()) {
        respond()->getNetworkSelectionModeResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), false);
        return ScopedAStatus::ok();
    }
    respond()->getNetworkSelectionModeResponse(noError(serial), mManualSelection);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioNetwork::setNetworkSelectionModeAutomatic(int32_t serial) {
    if (!mController->isModemActive()) {
        respond()->setNetworkSelectionModeAutomaticResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE));
        return ScopedAStatus::ok();
    }
    mManualSelection = false;
    respond()->setNetworkSelectionModeAutomaticResponse(noError(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioNetwork::setNetworkSelectionModeManual(int32_t serial,
                                                                 const std::string& /*opNumeric*/,
                                                                 AccessNetwork /*ran*/) {
    if (!mController->isModemActive()) {
        respond()->setNetworkSelectionModeManualResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE));
        return ScopedAStatus::ok();
    }
    mManualSelection = true;
    respond()->setNetworkSelectionModeManualResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

// --- CitymanRadioData ---

CitymanRadioData::CitymanRadioData(std::shared_ptr<minimal::SlotContext> context,
                                   std::shared_ptr<ModemController> controller)
    : minimal::RadioData(std::move(context)), mController(std::move(controller)) {}

ScopedAStatus CitymanRadioData::setupDataCall(
        int32_t serial, AccessNetwork /*accessNetwork*/,
        const aidlData::DataProfileInfo& /*dataProfileInfo*/, bool /*roamingAllowed*/,
        aidlData::DataRequestReason /*reason*/,
        const std::vector<aidlData::LinkAddress>& /*addresses*/,
        const std::vector<std::string>& /*dnses*/, int32_t /*pduSessionId*/,
        const std::optional<aidlData::SliceInfo>& /*sliceInfo*/, bool /*matchAllRuleAllowed*/) {
    const auto err = mController->isModemActive() ? RadioError::REQUEST_NOT_SUPPORTED
                                                  : RadioError::RADIO_NOT_AVAILABLE;
    respond()->setupDataCallResponse(errorResponse(serial, err), {});
    return ScopedAStatus::ok();
}

}  // namespace android::hardware::radio::cityman
