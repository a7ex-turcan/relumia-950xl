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
#include <aidl/android/hardware/radio/data/DataCallFailCause.h>
#include <aidl/android/hardware/radio/data/PdpProtocolType.h>
#include <aidl/android/hardware/radio/network/CellIdentityGsm.h>
#include <aidl/android/hardware/radio/network/CellIdentityLte.h>
#include <aidl/android/hardware/radio/network/CellIdentityWcdma.h>
#include <android-base/logging.h>
#include <android-base/properties.h>
#include <libminradio/network/structs.h>
#include <libminradio/response.h>
#include <arpa/inet.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/system_properties.h>
#include <unistd.h>

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <cstring>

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

std::string bytesToHex(const std::vector<uint8_t>& bytes) {
    static constexpr char kHex[] = "0123456789ABCDEF";
    std::string out;
    out.reserve(bytes.size() * 2);
    for (uint8_t b : bytes) {
        out.push_back(kHex[b >> 4]);
        out.push_back(kHex[b & 0x0F]);
    }
    return out;
}

std::vector<uint8_t> hexToBytes(const std::string& hex) {
    std::vector<uint8_t> out;
    auto nib = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        int hi = nib(hex[i]);
        int lo = nib(hex[i + 1]);
        if (hi < 0 || lo < 0) break;
        out.push_back(static_cast<uint8_t>((hi << 4) | lo));
    }
    return out;
}

std::string findRmnetInterface() {
    struct stat st {};
    if (stat("/sys/class/net/rmnet_ipa0", &st) == 0) return "rmnet_ipa0";
    if (stat("/sys/class/net/rmnet0", &st) == 0) return "rmnet0";
    return "";
}

aidlSim::CardStatus buildCardStatus(const UimSlotInfo& slot) {
    aidlSim::CardStatus cs{};
    if (slot.cardState == 1) {
        cs.cardState = aidlSim::CardStatus::STATE_PRESENT;
    } else if (slot.cardState == 2 && !slot.apps.empty()) {
        cs.cardState = aidlSim::CardStatus::STATE_ERROR;
    } else {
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
        if (!a.aid.empty()) app.aidPtr = bytesToHex(a.aid);
        app.persoSubstate = aidlSim::PersoSubstate::UNKNOWN;
        if (cs.gsmUmtsSubscriptionAppIndex < 0 && (a.appType == 1 || a.appType == 2)) {
            cs.gsmUmtsSubscriptionAppIndex = static_cast<int32_t>(i);
        }
        cs.applications.push_back(std::move(app));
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

aidlNet::CellIdentity buildCellIdentity(const NasServingInfo& nas) {
    aidlNet::CellIdentity id{};
    if (!nas.hasCellLocation && nas.mcc == 0) return id;

    char mccStr[8] = "";
    char mncStr[8] = "";
    if (nas.mcc > 0) {
        snprintf(mccStr, sizeof(mccStr), "%03u", nas.mcc);
        if (nas.mncDigits == 3) {
            snprintf(mncStr, sizeof(mncStr), "%03u", nas.mnc);
        } else {
            snprintf(mncStr, sizeof(mncStr), "%02u", nas.mnc);
        }
    }
    aidlNet::OperatorInfo op{};
    op.alphaLong = nas.opDesc;
    op.alphaShort = nas.opDesc;
    op.operatorNumeric = std::string(mccStr) + mncStr;

    if (nas.rat == 8) {
        aidlNet::CellIdentityLte lte{};
        lte.mcc = mccStr;
        lte.mnc = mncStr;
        lte.ci = static_cast<int32_t>(nas.cellId);
        lte.pci = static_cast<int32_t>(nas.pciOrPsc);
        lte.tac = static_cast<int32_t>(nas.lacOrTac);
        lte.earfcn = static_cast<int32_t>(nas.arfcn);
        lte.operatorNames = std::move(op);
        id.set<aidlNet::CellIdentity::lte>(std::move(lte));
    } else if (nas.rat == 5) {
        aidlNet::CellIdentityWcdma wcdma{};
        wcdma.mcc = mccStr;
        wcdma.mnc = mncStr;
        wcdma.lac = static_cast<int32_t>(nas.lacOrTac);
        wcdma.cid = static_cast<int32_t>(nas.cellId);
        wcdma.psc = static_cast<int32_t>(nas.pciOrPsc);
        wcdma.uarfcn = static_cast<int32_t>(nas.arfcn);
        wcdma.operatorNames = std::move(op);
        id.set<aidlNet::CellIdentity::wcdma>(std::move(wcdma));
    } else if (nas.rat == 4) {
        aidlNet::CellIdentityGsm gsm{};
        gsm.mcc = mccStr;
        gsm.mnc = mncStr;
        gsm.lac = static_cast<int32_t>(nas.lacOrTac);
        gsm.cid = static_cast<int32_t>(nas.cellId);
        gsm.arfcn = static_cast<int32_t>(nas.arfcn);
        gsm.operatorNames = std::move(op);
        id.set<aidlNet::CellIdentity::gsm>(std::move(gsm));
    }
    return id;
}

}  // namespace

// --- ModemController ---

ModemController::ModemController() = default;

ModemController::~ModemController() {
    stopWatcher();
}

void ModemController::attachHals(std::weak_ptr<CitymanRadioConfig> config,
                                 std::weak_ptr<CitymanRadioModem> modem,
                                 std::weak_ptr<CitymanRadioSim> sim,
                                 std::weak_ptr<CitymanRadioVoice> voice,
                                 std::weak_ptr<CitymanRadioMessaging> messaging) {
    std::lock_guard<std::mutex> l(mLock);
    mConfigHal = std::move(config);
    mModemHal = std::move(modem);
    mSimHal = std::move(sim);
    mVoiceHal = std::move(voice);
    mMessagingHal = std::move(messaging);
    mQmi.setIndicationCallback([this](uint8_t svc, uint16_t msgId, const uint8_t* tlvs,
                                      size_t tlvLen) {
        onQmiIndication(svc, msgId, tlvs, tlvLen);
    });
}

void ModemController::startWatcher() {
    mStop.store(false);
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

                // If a valid SIM/USIM app is present, automatically attach GW primary provisioning.
                if (slot.cardState == 1) {
                    for (const auto& app : slot.apps) {
                        if ((app.appType == 1 || app.appType == 2) && !app.aid.empty()) {
                            mQmi.changeProvisioningSession(/*GW primary*/ 0, true, 0, app.aid);
                            break;
                        }
                    }
                }

                // Stage-3: register VOICE indications & WMS MT SMS transfer routing
                const bool voiceOk = mQmi.voiceRegisterIndications();
                const bool wmsOk = mQmi.wmsEnableMtRouting();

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
                          << " sim=" << cardStr << " apps=" << slot.apps.size()
                          << " voice=" << (voiceOk ? "ok" : "off")
                          << " wms=" << (wmsOk ? "ok" : "off");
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

bool ModemController::getImsiPrivate(std::string& outImsi) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive || mLastSlot.cardState != 1) return false;
    return mQmi.readImsiPrivate(outImsi);
}

bool ModemController::getIccidPrivate(std::string& outIccid) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive || mLastSlot.cardState != 1) return false;
    return mQmi.readIccidPrivate(outIccid);
}

bool ModemController::setUiccSubscription(int32_t appIndex, bool activate) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    std::vector<uint8_t> aid;
    if (appIndex >= 0 && static_cast<size_t>(appIndex) < mLastSlot.apps.size()) {
        aid = mLastSlot.apps[appIndex].aid;
    }
    return mQmi.changeProvisioningSession(/*GW primary*/ 0, activate, 0, aid);
}

bool ModemController::readTransparentEf(uint16_t fileId, const std::vector<uint8_t>& path,
                                        uint16_t offset, uint16_t length,
                                        std::vector<uint8_t>& outData,
                                        uint8_t& outSw1, uint8_t& outSw2) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive || mLastSlot.cardState != 1) return false;
    const uint8_t sess = (fileId == 0x2FE2) ? 6 : 0;  // Card-on-slot1 for MF EF_ICCID, else GW primary
    return mQmi.readTransparentEf(sess, fileId, path, offset, length, outData, outSw1, outSw2);
}

bool ModemController::getServingSystem(NasServingInfo& outInfo) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.getServingSystem(outInfo);
}

bool ModemController::setNetworkSelectionAutomatic() {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.setNetworkSelectionAutomatic();
}

bool ModemController::startDataCall(const std::string& apn, uint8_t ipFamily, uint32_t& outHandle,
                                    WdsRuntimeSettings& outSettings) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive || mLastSlot.cardState != 1) return false;
    // Configure QMAP v1 raw-IP + bind WDS mux_id=1 on embedded IPA port (4, 0).
    mQmi.setWdaQmap(/*epType=*/4, /*ifaceId=*/0, /*maxDatagrams=*/1, /*maxSize=*/2048);
    mQmi.bindWdsMuxDataPort(/*epType=*/4, /*ifaceId=*/0, /*muxId=*/1);
    if (!mQmi.startWdsDataCall(apn, ipFamily, outHandle)) return false;
    mQmi.getWdsRuntimeSettings(outSettings);
    return true;
}

bool ModemController::stopDataCall(uint32_t handle) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.stopWdsDataCall(handle);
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
    if (st.cardState == aidlSim::CardStatus::STATE_PRESENT) {
        std::string iccid;
        if (mController->getIccidPrivate(iccid)) port.iccId = std::move(iccid);
    }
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
    if (st.cardState == aidlSim::CardStatus::STATE_PRESENT) {
        std::string iccid;
        if (mController->getIccidPrivate(iccid)) port.iccId = std::move(iccid);
    }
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
    if (!mController->isModemActive()) {
        respond()->getImsiForAppResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), "");
        return ScopedAStatus::ok();
    }
    std::string imsi;
    if (!mController->getImsiPrivate(imsi)) {
        respond()->getImsiForAppResponse(errorResponse(serial, RadioError::SIM_ABSENT), "");
        return ScopedAStatus::ok();
    }
    // Privacy: NEVER log IMSI!
    respond()->getImsiForAppResponse(noError(serial), imsi);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioSim::iccIoForApp(int32_t serial, const aidlSim::IccIo& iccIo) {
    if (!mController->isModemActive()) {
        respond()->iccIoForAppResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), {});
        return ScopedAStatus::ok();
    }
    // Support READ BINARY (0xB0) transparent EF reads over QMI_UIM 0x0020.
    if (iccIo.command != 0xB0) {
        respond()->iccIoForAppResponse(errorResponse(serial, RadioError::REQUEST_NOT_SUPPORTED), {});
        return ScopedAStatus::ok();
    }
    std::vector<uint8_t> path = hexToBytes(iccIo.path);
    const uint16_t offset = static_cast<uint16_t>(((iccIo.p1 & 0xFF) << 8) | (iccIo.p2 & 0xFF));
    const uint16_t len = static_cast<uint16_t>(std::clamp(iccIo.p3, 0, 255));
    std::vector<uint8_t> data;
    uint8_t sw1 = 0x6F, sw2 = 0x00;
    if (!mController->readTransparentEf(static_cast<uint16_t>(iccIo.fileId), path, offset, len,
                                        data, sw1, sw2)) {
        respond()->iccIoForAppResponse(errorResponse(serial, RadioError::SIM_ABSENT), {});
        return ScopedAStatus::ok();
    }
    aidlSim::IccIoResult res{};
    res.sw1 = sw1;
    res.sw2 = sw2;
    res.simResponse = bytesToHex(data);
    respond()->iccIoForAppResponse(noError(serial), res);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioSim::setUiccSubscription(int32_t serial,
                                                   const aidlSim::SelectUiccSub& uiccSub) {
    if (!mController->isModemActive()) {
        respond()->setUiccSubscriptionResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE));
        return ScopedAStatus::ok();
    }
    const bool activate = (uiccSub.actStatus == aidlSim::SelectUiccSub::ACT_STATUS_ACTIVATE);
    const bool ok = mController->setUiccSubscription(uiccSub.appIndex, activate);
    respond()->setUiccSubscriptionResponse(ok ? noError(serial)
                                              : errorResponse(serial, RadioError::GENERIC_FAILURE));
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
    res.cellIdentity = buildCellIdentity(nas);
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
    res.cellIdentity = buildCellIdentity(nas);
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
    if (nas.hasLteSignal) {
        sig.lte.signalStrength =
                std::clamp<int32_t>((static_cast<int32_t>(nas.lteRssiDbm) + 113) / 2, 0, 31);
        sig.lte.rsrp = std::clamp<int32_t>(-static_cast<int32_t>(nas.lteRsrpDbm), 44, 140);
        sig.lte.rsrq = std::clamp<int32_t>(-static_cast<int32_t>(nas.lteRsrqDb), 3, 20);
        sig.lte.rssnr = std::clamp<int32_t>(nas.lteSnrTenthDb, -200, 300);
    }
    if (nas.hasWcdmaSignal) {
        sig.wcdma.signalStrength =
                std::clamp<int32_t>((static_cast<int32_t>(nas.wcdmaRssiDbm) + 113) / 2, 0, 31);
        sig.wcdma.rscp = std::clamp<int32_t>(static_cast<int32_t>(nas.wcdmaRssiDbm) + 120, 0, 96);
    }
    if (nas.hasGsmSignal) {
        sig.gsm.signalStrength =
                std::clamp<int32_t>((static_cast<int32_t>(nas.gsmRssiDbm) + 113) / 2, 0, 31);
    } else if (!nas.hasLteSignal && !nas.hasWcdmaSignal && nas.hasSignal &&
               nas.signalDbm > -125 && nas.signalDbm < 0) {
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
    if (nas.mcc > 0) {
        if (nas.mncDigits == 3) {
            snprintf(numeric, sizeof(numeric), "%03u%03u", nas.mcc, nas.mnc);
        } else {
            snprintf(numeric, sizeof(numeric), "%03u%02u", nas.mcc, nas.mnc);
        }
    }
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
    mController->setNetworkSelectionAutomatic();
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

namespace {

int subnetMaskToPrefixLen(const std::string& mask) {
    if (mask.empty()) return 32;
    struct in_addr a{};
    if (inet_pton(AF_INET, mask.c_str(), &a) != 1) return 32;
    uint32_t m = ntohl(a.s_addr);
    if (m == 0) return 32;
    // Verify contiguous leading ones
    uint32_t inv = ~m;
    if ((inv & (inv + 1)) != 0) return 32;
    return __builtin_popcount(m);
}

bool configureRmnetIpv4(const std::string& ifname, const WdsRuntimeSettings& cfg, int prefixLen) {
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0) return false;

    struct ifreq ifr{};
    std::strncpy(ifr.ifr_name, ifname.c_str(), IFNAMSIZ - 1);

    ifr.ifr_mtu = std::clamp<int>(static_cast<int>(cfg.mtu ? cfg.mtu : 1500), 1280, 1500);
    if (ioctl(s, SIOCSIFMTU, &ifr) < 0) {
        LOG(WARNING) << "cityman-radio: SIOCSIFMTU(" << ifname << ") failed: errno=" << errno;
    }

    if (!cfg.ipv4Addr.empty()) {
        struct sockaddr_in* sin = reinterpret_cast<struct sockaddr_in*>(&ifr.ifr_addr);
        std::memset(sin, 0, sizeof(*sin));
        sin->sin_family = AF_INET;
        if (inet_pton(AF_INET, cfg.ipv4Addr.c_str(), &sin->sin_addr) == 1) {
            if (ioctl(s, SIOCSIFADDR, &ifr) < 0) {
                LOG(WARNING) << "cityman-radio: SIOCSIFADDR(" << ifname
                             << ") failed: errno=" << errno;
            }
        }
        std::memset(sin, 0, sizeof(*sin));
        sin->sin_family = AF_INET;
        const std::string& mask = cfg.ipv4Subnet.empty() ? std::string("255.255.255.255")
                                                         : cfg.ipv4Subnet;
        if (inet_pton(AF_INET, mask.c_str(), &sin->sin_addr) == 1) {
            ioctl(s, SIOCSIFNETMASK, &ifr);
        }
    }

    bool upOk = false;
    if (ioctl(s, SIOCGIFFLAGS, &ifr) == 0) {
        ifr.ifr_flags |= IFF_UP;
        upOk = (ioctl(s, SIOCSIFFLAGS, &ifr) == 0);
        if (!upOk) {
            LOG(WARNING) << "cityman-radio: SIOCSIFFLAGS UP(" << ifname
                         << ") failed: errno=" << errno;
        }
    }
    close(s);
    LOG(INFO) << "cityman-radio: configured " << ifname << " mtu=" << cfg.mtu
              << " prefix=/" << prefixLen << " up=" << (upOk ? "ok" : "fail");
    return upOk;
}

void teardownRmnetIpv4(const std::string& ifname) {
    if (ifname.empty()) return;
    int s = socket(AF_INET, SOCK_DGRAM | SOCK_CLOEXEC, 0);
    if (s < 0) return;
    struct ifreq ifr{};
    std::strncpy(ifr.ifr_name, ifname.c_str(), IFNAMSIZ - 1);
    if (ioctl(s, SIOCGIFFLAGS, &ifr) == 0) {
        ifr.ifr_flags &= ~IFF_UP;
        ioctl(s, SIOCSIFFLAGS, &ifr);
    }
    struct sockaddr_in* sin = reinterpret_cast<struct sockaddr_in*>(&ifr.ifr_addr);
    std::memset(sin, 0, sizeof(*sin));
    sin->sin_family = AF_INET;
    ioctl(s, SIOCSIFADDR, &ifr);
    close(s);
}

}  // namespace

CitymanRadioData::CitymanRadioData(std::shared_ptr<minimal::SlotContext> context,
                                   std::shared_ptr<ModemController> controller)
    : minimal::RadioData(std::move(context)), mController(std::move(controller)) {}

ScopedAStatus CitymanRadioData::setupDataCall(
        int32_t serial, AccessNetwork /*accessNetwork*/,
        const aidlData::DataProfileInfo& dataProfileInfo, bool /*roamingAllowed*/,
        aidlData::DataRequestReason /*reason*/,
        const std::vector<aidlData::LinkAddress>& /*addresses*/,
        const std::vector<std::string>& /*dnses*/, int32_t /*pduSessionId*/,
        const std::optional<aidlData::SliceInfo>& /*sliceInfo*/, bool /*matchAllRuleAllowed*/) {
    if (!mController->isModemActive()) {
        respond()->setupDataCallResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), {});
        return ScopedAStatus::ok();
    }
    const std::string ifname = findRmnetInterface();
    if (ifname.empty()) {
        aidlData::SetupDataCallResult fail{};
        fail.cause = aidlData::DataCallFailCause::SERVICE_OPTION_NOT_SUBSCRIBED;
        fail.suggestedRetryTime = -1;
        fail.cid = -1;
        fail.active = aidlData::SetupDataCallResult::DATA_CONNECTION_STATUS_INACTIVE;
        respond()->setupDataCallResponse(noError(serial), fail);
        return ScopedAStatus::ok();
    }

    uint32_t wdsHandle = 0;
    WdsRuntimeSettings cfg{};
    const uint8_t ipFam = (dataProfileInfo.protocol == aidlData::PdpProtocolType::IPV6) ? 6 : 4;
    if (!mController->startDataCall(dataProfileInfo.apn, ipFam, wdsHandle, cfg)) {
        aidlData::SetupDataCallResult fail{};
        fail.cause = aidlData::DataCallFailCause::ERROR_UNSPECIFIED;
        fail.suggestedRetryTime = -1;
        fail.cid = -1;
        fail.active = aidlData::SetupDataCallResult::DATA_CONNECTION_STATUS_INACTIVE;
        respond()->setupDataCallResponse(noError(serial), fail);
        return ScopedAStatus::ok();
    }

    const int prefixLen = subnetMaskToPrefixLen(cfg.ipv4Subnet);
    configureRmnetIpv4(ifname, cfg, prefixLen);

    const int32_t cid = setupDataCallCid();
    {
        std::lock_guard<std::mutex> l(mCallsLock);
        mCidToWdsHandle[cid] = wdsHandle;
    }

    aidlData::SetupDataCallResult res{};
    res.cause = aidlData::DataCallFailCause::NONE;
    res.suggestedRetryTime = -1;
    res.cid = cid;
    res.active = aidlData::SetupDataCallResult::DATA_CONNECTION_STATUS_ACTIVE;
    res.type = aidlData::PdpProtocolType::IP;
    res.ifname = ifname;
    if (!cfg.ipv4Addr.empty()) {
        aidlData::LinkAddress la{};
        la.address = cfg.ipv4Addr + "/" + std::to_string(prefixLen);
        res.addresses.push_back(std::move(la));
    }
    if (!cfg.dns1.empty()) res.dnses.push_back(cfg.dns1);
    if (!cfg.dns2.empty()) res.dnses.push_back(cfg.dns2);
    if (!cfg.ipv4Gateway.empty()) res.gateways.push_back(cfg.ipv4Gateway);
    res.mtuV4 = static_cast<int32_t>(cfg.mtu ? cfg.mtu : 1500);

    setupDataCallBase(res);
    respond()->setupDataCallResponse(noError(serial), res);
    indicate()->dataCallListChanged(RadioIndicationType::UNSOLICITED, getDataCallListBase());
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioData::deactivateDataCall(int32_t serial, int32_t cid,
                                                   aidlData::DataRequestReason /*reason*/) {
    if (!mController->isModemActive()) {
        respond()->deactivateDataCallResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE));
        return ScopedAStatus::ok();
    }
    uint32_t handle = 0;
    bool noneLeft = false;
    {
        std::lock_guard<std::mutex> l(mCallsLock);
        auto it = mCidToWdsHandle.find(cid);
        if (it != mCidToWdsHandle.end()) {
            handle = it->second;
            mCidToWdsHandle.erase(it);
        }
        noneLeft = mCidToWdsHandle.empty();
    }
    if (handle != 0) mController->stopDataCall(handle);
    if (noneLeft) teardownRmnetIpv4(findRmnetInterface());
    deactivateDataCallBase(cid);
    respond()->deactivateDataCallResponse(noError(serial));
    indicate()->dataCallListChanged(RadioIndicationType::UNSOLICITED, getDataCallListBase());
    return ScopedAStatus::ok();
}

}  // namespace android::hardware::radio::cityman
