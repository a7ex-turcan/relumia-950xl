/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * The AIDL INfc service over NXP's pn8x HAL for the PN547 (#15): see Nfc.h.
 */
#define LOG_TAG "cityman-nfc"

#include "Nfc.h"

#include <android-base/logging.h>
#include <phNfcStatus.h>
#include <phNxpNciHal_Adaptation.h>

// pn8x's switch for its ALOGD_IF logging
extern bool nfc_debug_enabled;

namespace aidl::android::hardware::nfc {

namespace HidlNfc = ::android::hardware::nfc;

std::mutex Nfc::sLock;
std::shared_ptr<INfcClientCallback> Nfc::sCallback;

static ::ndk::ScopedAStatus status(int ret) {
    return ret == NFCSTATUS_SUCCESS ? ::ndk::ScopedAStatus::ok()
                                    : ::ndk::ScopedAStatus::fromServiceSpecificError(
                                              static_cast<int32_t>(NfcStatus::FAILED));
}

std::shared_ptr<INfcClientCallback> Nfc::callback() {
    std::lock_guard<std::mutex> lk(sLock);
    return sCallback;
}

// hardware/nfc.h's events (pn8x) and the AIDL ones differ from REQUEST_CONTROL on
void Nfc::eventCallback(uint8_t event, uint8_t st) {
    NfcEvent e;
    switch (event) {
        case 0: e = NfcEvent::OPEN_CPLT; break;
        case 1: e = NfcEvent::CLOSE_CPLT; break;
        case 2: e = NfcEvent::POST_INIT_CPLT; break;
        case 3: e = NfcEvent::PRE_DISCOVER_CPLT; break;
        case 6: e = NfcEvent::ERROR; break;
        default:
            // 4 and 5 (request and release control) are not in INfc V1: pn8x sends them only around
            // eSE and HCI work, none of which happens here; 7 is pn8x's own
            // HAL_NFC_ENABLE_I2C_FRAGMENTATION_EVT, for NXP's stack extensions
            LOG(INFO) << "event " << int(event) << " (status " << int(st) << ") not passed on";
            return;
    }
    auto cb = callback();
    if (cb == nullptr) return;
    if (!cb->sendEvent(e, static_cast<NfcStatus>(st)).isOk()) LOG(ERROR) << "sendEvent failed";
}

void Nfc::dataCallback(uint16_t len, uint8_t* data) {
    auto cb = callback();
    if (cb == nullptr) return;
    std::vector<uint8_t> v(data, data + len);
    if (!cb->sendData(v).isOk()) LOG(ERROR) << "sendData failed";
}

static void onDeath(void* cookie) {
    static_cast<Nfc*>(cookie)->clientDied();
}

void Nfc::clientDied() {
    std::lock_guard<std::mutex> lk(mOpenClose);
    LOG(INFO) << "the NFC service died: closing";
    phNxpNciHal_close(false);
}

::ndk::ScopedAStatus Nfc::open(const std::shared_ptr<INfcClientCallback>& clientCallback) {
    LOG(INFO) << "open";
    if (clientCallback == nullptr) return status(NFCSTATUS_FAILED);
    std::lock_guard<std::mutex> lk(mOpenClose);
    {
        std::lock_guard<std::mutex> l(sLock);
        sCallback = clientCallback;
    }
    if (mDeath == nullptr) mDeath = AIBinder_DeathRecipient_new(onDeath);
    if (AIBinder_linkToDeath(clientCallback->asBinder().get(), mDeath, this) != STATUS_OK)
        LOG(WARNING) << "linkToDeath failed";
    return status(phNxpNciHal_open(eventCallback, dataCallback));
}

::ndk::ScopedAStatus Nfc::close(NfcCloseType type) {
    LOG(INFO) << "close " << toString(type);
    std::lock_guard<std::mutex> lk(mOpenClose);
    auto cb = callback();
    if (cb == nullptr) return status(NFCSTATUS_FAILED);
    int ret = type == NfcCloseType::HOST_SWITCHED_OFF ? phNxpNciHal_configDiscShutdown()
                                                      : phNxpNciHal_close(false);
    // the callback stays: the close complete event may still be on its way
    AIBinder_unlinkToDeath(cb->asBinder().get(), mDeath, this);
    return status(ret);
}

::ndk::ScopedAStatus Nfc::coreInitialized() {
    // HIDL passed the stack's recovery state here, one byte, 0 for a normal start. pn8x needs it:
    // without it, it ends core init by replaying the last response to the stack (its recovery
    // path) instead of sending POST_INIT_CPLT, and the NFC service waits for ever (Live, 19 Dec)
    uint8_t normal = 0;
    return status(phNxpNciHal_core_initialized(1, &normal));
}

::ndk::ScopedAStatus Nfc::factoryReset() {
    phNxpNciHal_do_factory_reset();
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus Nfc::getConfig(NfcConfig* c) {
    HidlNfc::V1_2::NfcConfig h;
    phNxpNciHal_getVendorConfig_1_2(h);
    const auto& v = h.v1_1;
    const auto& p = v.nfaProprietaryCfg;

    *c = NfcConfig();
    c->nfaPollBailOutMode = v.nfaPollBailOutMode;
    c->presenceCheckAlgorithm =
            static_cast<PresenceCheckAlgorithm>(static_cast<uint8_t>(v.presenceCheckAlgorithm));
    c->nfaProprietaryCfg.protocol18092Active = static_cast<int8_t>(p.protocol18092Active);
    c->nfaProprietaryCfg.protocolBPrime = static_cast<int8_t>(p.protocolBPrime);
    c->nfaProprietaryCfg.protocolDual = static_cast<int8_t>(p.protocolDual);
    c->nfaProprietaryCfg.protocol15693 = static_cast<int8_t>(p.protocol15693);
    c->nfaProprietaryCfg.protocolKovio = static_cast<int8_t>(p.protocolKovio);
    c->nfaProprietaryCfg.protocolMifare = static_cast<int8_t>(p.protocolMifare);
    c->nfaProprietaryCfg.discoveryPollKovio = static_cast<int8_t>(p.discoveryPollKovio);
    c->nfaProprietaryCfg.discoveryPollBPrime = static_cast<int8_t>(p.discoveryPollBPrime);
    c->nfaProprietaryCfg.discoveryListenBPrime = static_cast<int8_t>(p.discoveryListenBPrime);
    c->defaultOffHostRoute = static_cast<int8_t>(v.defaultOffHostRoute);
    c->defaultOffHostRouteFelica = static_cast<int8_t>(v.defaultOffHostRouteFelica);
    c->defaultSystemCodeRoute = static_cast<int8_t>(v.defaultSystemCodeRoute);
    c->defaultSystemCodePowerState = static_cast<int8_t>(v.defaultSystemCodePowerState);
    c->defaultRoute = static_cast<int8_t>(v.defaultRoute);
    c->offHostESEPipeId = static_cast<int8_t>(v.offHostESEPipeId);
    c->offHostSIMPipeId = static_cast<int8_t>(v.offHostSIMPipeId);
    c->maxIsoDepTransceiveLength = static_cast<int32_t>(v.maxIsoDepTransceiveLength);
    c->hostAllowlist.assign(v.hostWhitelist.begin(), v.hostWhitelist.end());
    c->offHostRouteUicc.assign(h.offHostRouteUicc.begin(), h.offHostRouteUicc.end());
    c->offHostRouteEse.assign(h.offHostRouteEse.begin(), h.offHostRouteEse.end());
    c->defaultIsoDepRoute = static_cast<int8_t>(h.defaultIsoDepRoute);
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus Nfc::powerCycle() {
    return status(phNxpNciHal_power_cycle());
}

::ndk::ScopedAStatus Nfc::preDiscover() {
    // Under AIDL an OK here makes the stack hold RF_DISCOVER until PRE_DISCOVER_CPLT arrives
    // (NfcAdaptation::HalPrediscover); HIDL's stack sent it straight away. pn8x's pre_discover has
    // nothing to do and sends no event, so the stack never started discovery (Live, 19 Dec): the
    // event goes from here. The stack only posts it to its NFC task, so this cannot deadlock.
    int ret = phNxpNciHal_pre_discover();
    if (ret == NFCSTATUS_SUCCESS) eventCallback(3 /* HAL_NFC_PRE_DISCOVER_CPLT_EVT */, 0);
    return status(ret);
}

::ndk::ScopedAStatus Nfc::write(const std::vector<uint8_t>& data, int32_t* _aidl_return) {
    *_aidl_return = phNxpNciHal_write(data.size(), data.data());
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus Nfc::setEnableVerboseLogging(bool enable) {
    mVerbose = enable;
    nfc_debug_enabled = enable;
    return ::ndk::ScopedAStatus::ok();
}

::ndk::ScopedAStatus Nfc::isVerboseLoggingEnabled(bool* _aidl_return) {
    *_aidl_return = mVerbose;
    return ::ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::nfc
