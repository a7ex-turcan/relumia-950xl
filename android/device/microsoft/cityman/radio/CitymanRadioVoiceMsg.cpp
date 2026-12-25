/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Stage-3 AIDL IRadioVoice V4 & IRadioMessaging V4 implementation for Lumia 950 XL
 * (MSM8994, #18), wired to QMI_VOICE (0x09) and QMI_WMS (0x05) over /dev/wwan0qmi0.
 *
 * Privacy: NEVER log dialed numbers, caller IDs, SMS PDUs, or SMSC addresses.
 */
#define LOG_TAG "cityman-radio"

#include "CitymanRadio.h"

#include <aidl/android/hardware/radio/RadioError.h>
#include <aidl/android/hardware/radio/RadioIndicationType.h>
#include <android-base/logging.h>
#include <libminradio/response.h>

#include <algorithm>
#include <cctype>

namespace android::hardware::radio::cityman {

using ::aidl::android::hardware::radio::RadioError;
using ::aidl::android::hardware::radio::RadioIndicationType;
using ::android::hardware::radio::minimal::errorResponse;
using ::android::hardware::radio::minimal::noError;
using ::android::hardware::radio::minimal::notSupported;
using ::ndk::ScopedAStatus;

namespace aidlMsg = ::aidl::android::hardware::radio::messaging;
namespace aidlVoice = ::aidl::android::hardware::radio::voice;

namespace {

std::vector<uint8_t> decodeHex(const std::string& hex) {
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

std::vector<uint8_t> buildRawGsmSmsPdu(const std::string& smscHex, const std::string& pduHex) {
    std::vector<uint8_t> raw;
    if (smscHex.empty()) {
        raw.push_back(0x00);  // use default SIM SMSC
    } else {
        raw = decodeHex(smscHex);
        if (raw.empty()) raw.push_back(0x00);
    }
    std::vector<uint8_t> tpdu = decodeHex(pduHex);
    raw.insert(raw.end(), tpdu.begin(), tpdu.end());
    return raw;
}

uint8_t msToDtmfCode(int32_t ms) {
    if (ms <= 120) return 0x00;  // 95 ms
    if (ms <= 175) return 0x01;  // 150 ms
    if (ms <= 225) return 0x02;  // 200 ms
    if (ms <= 275) return 0x03;  // 250 ms
    if (ms <= 325) return 0x04;  // 300 ms
    return 0x05;                 // 350 ms
}

int mapQmiCallState(uint8_t st, bool& isValid) {
    isValid = true;
    switch (st) {
        case 0x01:  // ORIGINATING
        case 0x04:  // CC_IN_PROGRESS
            return aidlVoice::Call::STATE_DIALING;
        case 0x02:  // INCOMING
        case 0x0A:  // SETUP
            return aidlVoice::Call::STATE_INCOMING;
        case 0x03:  // CONVERSATION
            return aidlVoice::Call::STATE_ACTIVE;
        case 0x05:  // ALERTING
            return aidlVoice::Call::STATE_ALERTING;
        case 0x06:  // HOLD
            return aidlVoice::Call::STATE_HOLDING;
        case 0x07:  // WAITING
            return aidlVoice::Call::STATE_WAITING;
        default:
            isValid = false;
            return aidlVoice::Call::STATE_ACTIVE;
    }
}

int mapQmiPresentation(uint8_t pi) {
    switch (pi) {
        case 0x01: return aidlVoice::Call::PRESENTATION_ALLOWED;
        case 0x02: return aidlVoice::Call::PRESENTATION_RESTRICTED;
        case 0x04: return aidlVoice::Call::PRESENTATION_PAYPHONE;
        default:   return aidlVoice::Call::PRESENTATION_UNKNOWN;
    }
}

}  // namespace

// --- ModemController Stage-3 Voice & WMS Methods ---

void ModemController::onQmiIndication(uint8_t service, uint16_t msgId, const uint8_t* tlvs,
                                      size_t tlvLen) {
    if (service == QmiQmuxClient::kSvcVoice && msgId == 0x002E) {
        std::vector<QmiVoiceCall> calls;
        uint16_t endReason = 0;
        QmiQmuxClient::parseVoiceCallsTlvs(tlvs, tlvLen, /*isIndication=*/true, calls, &endReason);
        bool ringing = false;
        for (const auto& c : calls) {
            if (c.callState == 0x02 || c.callState == 0x0A) ringing = true;
        }
        {
            std::lock_guard<std::mutex> vl(mVoiceWmsLock);
            mCachedCalls = std::move(calls);
            if (endReason != 0) mLastCallEndReason = endReason;
        }
        LOG(INFO) << "cityman-radio: VOICE ALL_CALL_STATUS_IND (calls=" << mCachedCalls.size()
                  << ", ringing=" << (ringing ? 1 : 0) << ")";
        std::shared_ptr<CitymanRadioVoice> vhal;
        {
            std::lock_guard<std::mutex> l(mLock);
            vhal = mVoiceHal.lock();
        }
        if (vhal) vhal->notifyCallStateChanged(ringing);
    } else if (service == QmiQmuxClient::kSvcWms && msgId == 0x0001) {
        QmiWmsMtInd mt{};
        if (!QmiQmuxClient::parseWmsEventInd(tlvs, tlvLen, mt)) return;
        std::shared_ptr<CitymanRadioMessaging> mhal;
        {
            std::lock_guard<std::mutex> l(mLock);
            mhal = mMessagingHal.lock();
        }
        if (mt.isStoredOnSim) {
            LOG(INFO) << "cityman-radio: WMS MT SMS stored on SIM (index=" << mt.simIndex << ")";
            if (mhal) mhal->notifyNewSmsOnSim(static_cast<int32_t>(mt.simIndex));
        } else {
            {
                std::lock_guard<std::mutex> vl(mVoiceWmsLock);
                mLastMtSmsTxnId = mt.transactionId;
                mHasPendingMtSmsAck = mt.ackRequired;
            }
            LOG(INFO) << "cityman-radio: WMS MT SMS received (bytes=" << mt.rawPdu.size()
                      << ", ackReq=" << (mt.ackRequired ? 1 : 0) << ")";
            if (mhal) mhal->notifyNewGsmSms(mt.rawPdu);
        }
    }
}

uint8_t ModemController::findActiveOrIncomingCallIdLocked(bool preferIncoming) const {
    if (preferIncoming) {
        for (const auto& c : mCachedCalls) {
            if (c.callState == 0x02 || c.callState == 0x0A) return c.callId;
        }
    }
    for (const auto& c : mCachedCalls) {
        if (c.callState == 0x03 || c.callState == 0x01 || c.callState == 0x05) return c.callId;
    }
    if (!mCachedCalls.empty()) return mCachedCalls.front().callId;
    return 1;
}

bool ModemController::voiceDial(const std::string& number, bool emergency, uint8_t clir,
                                uint8_t emergCat) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    uint8_t cid = 0;
    const bool ok = mQmi.voiceDial(number, emergency, clir, emergCat, cid);
    LOG(INFO) << "cityman-radio: voiceDial(emergency=" << (emergency ? 1 : 0)
              << ") -> " << (ok ? "ok" : "fail") << " callId=" << static_cast<int>(cid);
    return ok;
}

bool ModemController::voiceEndCall(uint8_t callId) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.voiceEndCall(callId);
}

bool ModemController::voiceAnswerCall() {
    uint8_t cid = 1;
    {
        std::lock_guard<std::mutex> vl(mVoiceWmsLock);
        cid = findActiveOrIncomingCallIdLocked(/*preferIncoming=*/true);
    }
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.voiceAnswerCall(cid);
}

bool ModemController::voiceGetCurrentCalls(std::vector<QmiVoiceCall>& outCalls) {
    std::lock_guard<std::mutex> l(mLock);
    outCalls.clear();
    if (!mActive) return false;
    uint16_t endReason = 0;
    if (!mQmi.voiceGetAllCallInfo(outCalls, &endReason)) return false;
    std::lock_guard<std::mutex> vl(mVoiceWmsLock);
    mCachedCalls = outCalls;
    if (endReason != 0) mLastCallEndReason = endReason;
    return true;
}

bool ModemController::voiceManageCalls(uint8_t supsType, uint8_t callId) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.voiceManageCalls(supsType, callId);
}

bool ModemController::voiceBurstDtmf(const std::string& digits, int32_t onMs, int32_t offMs) {
    uint8_t cid = 1;
    {
        std::lock_guard<std::mutex> vl(mVoiceWmsLock);
        cid = findActiveOrIncomingCallIdLocked(/*preferIncoming=*/false);
    }
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.voiceBurstDtmf(cid, digits, msToDtmfCode(onMs), msToDtmfCode(offMs));
}

bool ModemController::voiceStartDtmf(char digit) {
    uint8_t cid = 1;
    {
        std::lock_guard<std::mutex> vl(mVoiceWmsLock);
        cid = findActiveOrIncomingCallIdLocked(/*preferIncoming=*/false);
    }
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.voiceStartContDtmf(cid, digit);
}

bool ModemController::voiceStopDtmf() {
    uint8_t cid = 1;
    {
        std::lock_guard<std::mutex> vl(mVoiceWmsLock);
        cid = findActiveOrIncomingCallIdLocked(/*preferIncoming=*/false);
    }
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.voiceStopContDtmf(cid);
}

uint16_t ModemController::lastCallEndReason() const {
    std::lock_guard<std::mutex> vl(mVoiceWmsLock);
    return mLastCallEndReason;
}

bool ModemController::wmsSendSms(const std::string& smscPduHex, const std::string& pduHex,
                                 bool expectMore, QmiWmsSendResult& out) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    std::vector<uint8_t> raw = buildRawGsmSmsPdu(smscPduHex, pduHex);
    const bool ok = mQmi.wmsRawSend(raw, expectMore, out);
    LOG(INFO) << "cityman-radio: wmsSendSms(bytes=" << raw.size()
              << ") -> " << (ok ? "ok" : "fail") << " ref=" << out.messageRef
              << " err=" << out.errorCode;
    return ok;
}

bool ModemController::wmsAckLastMtSms(bool success, uint8_t rpCause, uint8_t tpCause) {
    uint32_t txnId = 0;
    {
        std::lock_guard<std::mutex> vl(mVoiceWmsLock);
        if (!mHasPendingMtSmsAck) return true;
        txnId = mLastMtSmsTxnId;
        mHasPendingMtSmsAck = false;
    }
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.wmsSendAck(txnId, success, rpCause, tpCause);
}

bool ModemController::wmsGetSmsc(std::string& outSmsc) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.wmsGetSmscAddress(outSmsc);
}

bool ModemController::wmsSetSmsc(const std::string& smsc) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    std::string digits;
    for (char c : smsc) {
        if (std::isdigit(static_cast<unsigned char>(c)) || c == '+') digits.push_back(c);
    }
    const std::string type = (!digits.empty() && digits[0] == '+') ? "145" : "129";
    return mQmi.wmsSetSmscAddress(digits, type);
}

bool ModemController::wmsWriteSim(const std::string& smscHex, const std::string& pduHex,
                                  uint32_t& outIndex) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    std::vector<uint8_t> raw = buildRawGsmSmsPdu(smscHex, pduHex);
    return mQmi.wmsWriteSim(raw, outIndex);
}

bool ModemController::wmsDeleteSim(uint32_t index) {
    std::lock_guard<std::mutex> l(mLock);
    if (!mActive) return false;
    return mQmi.wmsDeleteSim(index);
}

// --- CitymanRadioVoice (AIDL IRadioVoice V4) ---

CitymanRadioVoice::CitymanRadioVoice(std::shared_ptr<minimal::SlotContext> context,
                                     std::shared_ptr<ModemController> controller)
    : minimal::RadioSlotBase(std::move(context)), mController(std::move(controller)) {}

void CitymanRadioVoice::notifyCallStateChanged(bool ringing) {
    indicate()->callStateChanged(RadioIndicationType::UNSOLICITED);
    if (ringing) {
        aidlVoice::CdmaSignalInfoRecord rec{};
        indicate()->callRing(RadioIndicationType::UNSOLICITED, /*isGsm=*/true, rec);
    }
}

ScopedAStatus CitymanRadioVoice::setResponseFunctions(
        const std::shared_ptr<aidlVoice::IRadioVoiceResponse>& resp,
        const std::shared_ptr<aidlVoice::IRadioVoiceIndication>& ind) {
    respond = resp;
    indicate = ind;
    setResponseFunctionsBase();
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::responseAcknowledgement() {
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getCurrentCalls(int32_t serial) {
    if (!mController->isModemActive()) {
        respond()->getCurrentCallsResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE),
                                           {});
        return ScopedAStatus::ok();
    }
    std::vector<QmiVoiceCall> qcalls;
    if (!mController->voiceGetCurrentCalls(qcalls)) {
        respond()->getCurrentCallsResponse(noError(serial), {});
        return ScopedAStatus::ok();
    }
    std::vector<aidlVoice::Call> out;
    for (const auto& qc : qcalls) {
        bool valid = false;
        int st = mapQmiCallState(qc.callState, valid);
        if (!valid) continue;
        aidlVoice::Call c{};
        c.state = st;
        c.index = static_cast<int32_t>(qc.callId);
        c.toa = (!qc.number.empty() && qc.number[0] == '+') ? 145 : 129;
        c.isMpty = qc.isMpty;
        c.isMT = (qc.direction == 2);
        c.isVoice = true;
        c.isVoicePrivacy = false;
        c.number = qc.number;
        c.numberPresentation = mapQmiPresentation(qc.numberPi);
        c.name = qc.name;
        c.namePresentation = mapQmiPresentation(qc.namePi);
        out.push_back(std::move(c));
    }
    respond()->getCurrentCallsResponse(noError(serial), out);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::dial(int32_t serial, const aidlVoice::Dial& dialInfo) {
    if (!mController->isModemActive()) {
        respond()->dialResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE));
        return ScopedAStatus::ok();
    }
    bool ok = mController->voiceDial(dialInfo.address, /*emergency=*/false,
                                     static_cast<uint8_t>(dialInfo.clir), 0);
    respond()->dialResponse(ok ? noError(serial)
                               : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::emergencyDial(int32_t serial, const aidlVoice::Dial& dialInfo,
                                               int32_t categories, const std::vector<std::string>&,
                                               aidlVoice::EmergencyCallRouting, bool, bool) {
    if (!mController->isModemActive()) {
        respond()->emergencyDialResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE));
        return ScopedAStatus::ok();
    }
    bool ok = mController->voiceDial(dialInfo.address, /*emergency=*/true,
                                     static_cast<uint8_t>(dialInfo.clir),
                                     static_cast<uint8_t>(categories & 0xFF));
    respond()->emergencyDialResponse(ok ? noError(serial)
                                        : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::acceptCall(int32_t serial) {
    bool ok = mController->voiceAnswerCall();
    respond()->acceptCallResponse(ok ? noError(serial)
                                     : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::hangup(int32_t serial, int32_t gsmIndex) {
    bool ok = mController->voiceEndCall(static_cast<uint8_t>(gsmIndex));
    respond()->hangupConnectionResponse(ok ? noError(serial)
                                           : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::hangupWaitingOrBackground(int32_t serial) {
    bool ok = mController->voiceManageCalls(0x01);
    respond()->hangupWaitingOrBackgroundResponse(
            ok ? noError(serial) : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::hangupForegroundResumeBackground(int32_t serial) {
    bool ok = mController->voiceManageCalls(0x02);
    respond()->hangupForegroundResumeBackgroundResponse(
            ok ? noError(serial) : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::switchWaitingOrHoldingAndActive(int32_t serial) {
    bool ok = mController->voiceManageCalls(0x03);
    respond()->switchWaitingOrHoldingAndActiveResponse(
            ok ? noError(serial) : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::conference(int32_t serial) {
    bool ok = mController->voiceManageCalls(0x05);
    respond()->conferenceResponse(ok ? noError(serial)
                                     : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::rejectCall(int32_t serial) {
    bool ok = mController->voiceManageCalls(0x01);
    respond()->rejectCallResponse(ok ? noError(serial)
                                     : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::separateConnection(int32_t serial, int32_t gsmIndex) {
    bool ok = mController->voiceManageCalls(0x04, static_cast<uint8_t>(gsmIndex));
    respond()->separateConnectionResponse(ok ? noError(serial)
                                             : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::explicitCallTransfer(int32_t serial) {
    bool ok = mController->voiceManageCalls(0x06);
    respond()->explicitCallTransferResponse(ok ? noError(serial)
                                               : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getLastCallFailCause(int32_t serial) {
    aidlVoice::LastCallFailCauseInfo info{};
    const uint16_t qmiReason = mController->lastCallEndReason();
    info.causeCode = (qmiReason == 0) ? aidlVoice::LastCallFailCause::NORMAL
                                      : aidlVoice::LastCallFailCause::ERROR_UNSPECIFIED;
    info.vendorCause = (qmiReason != 0) ? ("QMI_" + std::to_string(qmiReason)) : "";
    respond()->getLastCallFailCauseResponse(noError(serial), info);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::sendBurstDtmf(int32_t serial, const std::string& dtmf, int32_t on,
                                               int32_t off) {
    bool ok = mController->voiceBurstDtmf(dtmf, on, off);
    respond()->sendBurstDtmfResponse(ok ? noError(serial)
                                        : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::sendDtmf(int32_t serial, const std::string& s) {
    bool ok = mController->voiceBurstDtmf(s, 150, 150);
    respond()->sendDtmfResponse(ok ? noError(serial)
                                   : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::startDtmf(int32_t serial, const std::string& s) {
    bool ok = !s.empty() && mController->voiceStartDtmf(s[0]);
    respond()->startDtmfResponse(ok ? noError(serial)
                                    : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::stopDtmf(int32_t serial) {
    bool ok = mController->voiceStopDtmf();
    respond()->stopDtmfResponse(ok ? noError(serial)
                                   : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::setMute(int32_t serial, bool enable) {
    mMuted.store(enable);
    respond()->setMuteResponse(noError(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getMute(int32_t serial) {
    respond()->getMuteResponse(noError(serial), mMuted.load());
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getTtyMode(int32_t serial) {
    respond()->getTtyModeResponse(noError(serial), aidlVoice::TtyMode::OFF);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::setTtyMode(int32_t serial, aidlVoice::TtyMode) {
    respond()->setTtyModeResponse(noError(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::isVoNrEnabled(int32_t serial) {
    respond()->isVoNrEnabledResponse(noError(serial), false);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::setVoNrEnabled(int32_t serial, bool) {
    respond()->setVoNrEnabledResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getPreferredVoicePrivacy(int32_t serial) {
    respond()->getPreferredVoicePrivacyResponse(noError(serial), false);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::setPreferredVoicePrivacy(int32_t serial, bool) {
    respond()->setPreferredVoicePrivacyResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::cancelPendingUssd(int32_t serial) {
    respond()->cancelPendingUssdResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::sendUssd(int32_t serial, const std::string&) {
    respond()->sendUssdResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::exitEmergencyCallbackMode(int32_t serial) {
    respond()->exitEmergencyCallbackModeResponse(noError(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getCallForwardStatus(int32_t serial,
                                                      const aidlVoice::CallForwardInfo&) {
    respond()->getCallForwardStatusResponse(notSupported(serial), {});
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::setCallForward(int32_t serial,
                                                const aidlVoice::CallForwardInfo&) {
    respond()->setCallForwardResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getCallWaiting(int32_t serial, int32_t) {
    respond()->getCallWaitingResponse(notSupported(serial), false, 0);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::setCallWaiting(int32_t serial, bool, int32_t) {
    respond()->setCallWaitingResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getClip(int32_t serial) {
    respond()->getClipResponse(notSupported(serial), aidlVoice::ClipStatus::UNKNOWN);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::getClir(int32_t serial) {
    respond()->getClirResponse(notSupported(serial), 0, 0);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::setClir(int32_t serial, int32_t) {
    respond()->setClirResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::handleStkCallSetupRequestFromSim(int32_t serial, bool) {
    respond()->handleStkCallSetupRequestFromSimResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioVoice::sendCdmaFeatureCode(int32_t serial, const std::string&) {
    respond()->sendCdmaFeatureCodeResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

// --- CitymanRadioMessaging (AIDL IRadioMessaging V4) ---

CitymanRadioMessaging::CitymanRadioMessaging(std::shared_ptr<minimal::SlotContext> context,
                                             std::shared_ptr<ModemController> controller)
    : minimal::RadioSlotBase(std::move(context)), mController(std::move(controller)) {}

void CitymanRadioMessaging::notifyNewGsmSms(const std::vector<uint8_t>& pdu) {
    indicate()->newSms(RadioIndicationType::UNSOLICITED, pdu);
}

void CitymanRadioMessaging::notifyNewSmsOnSim(int32_t index) {
    indicate()->newSmsOnSim(RadioIndicationType::UNSOLICITED, index);
}

ScopedAStatus CitymanRadioMessaging::setResponseFunctions(
        const std::shared_ptr<aidlMsg::IRadioMessagingResponse>& resp,
        const std::shared_ptr<aidlMsg::IRadioMessagingIndication>& ind) {
    respond = resp;
    indicate = ind;
    setResponseFunctionsBase();
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::responseAcknowledgement() {
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::sendSms(int32_t serial, const aidlMsg::GsmSmsMessage& msg) {
    aidlMsg::SendSmsResult res{};
    if (!mController->isModemActive()) {
        res.errorCode = 500;
        respond()->sendSmsResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), res);
        return ScopedAStatus::ok();
    }
    QmiWmsSendResult qres{};
    bool ok = mController->wmsSendSms(msg.smscPdu, msg.pdu, /*expectMore=*/false, qres);
    res.messageRef = qres.messageRef;
    res.ackPDU = qres.ackPduHex;
    res.errorCode = ok ? 0 : (qres.errorCode > 0 ? qres.errorCode : 500);
    respond()->sendSmsResponse(ok ? noError(serial)
                                  : errorResponse(serial, RadioError::SMS_SEND_FAIL_RETRY),
                               res);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::sendSmsExpectMore(int32_t serial,
                                                       const aidlMsg::GsmSmsMessage& msg) {
    aidlMsg::SendSmsResult res{};
    if (!mController->isModemActive()) {
        res.errorCode = 500;
        respond()->sendSmsExpectMoreResponse(
                errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE), res);
        return ScopedAStatus::ok();
    }
    QmiWmsSendResult qres{};
    bool ok = mController->wmsSendSms(msg.smscPdu, msg.pdu, /*expectMore=*/true, qres);
    res.messageRef = qres.messageRef;
    res.ackPDU = qres.ackPduHex;
    res.errorCode = ok ? 0 : (qres.errorCode > 0 ? qres.errorCode : 500);
    respond()->sendSmsExpectMoreResponse(
            ok ? noError(serial) : errorResponse(serial, RadioError::SMS_SEND_FAIL_RETRY), res);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::acknowledgeLastIncomingGsmSms(
        int32_t serial, bool success, aidlMsg::SmsAcknowledgeFailCause cause) {
    const uint8_t tpCause = static_cast<uint8_t>(static_cast<int32_t>(cause) & 0xFF);
    const uint8_t rpCause = success ? 0 : 0x6F;  // protocol error unspecified
    bool ok = mController->wmsAckLastMtSms(success, rpCause, tpCause);
    respond()->acknowledgeLastIncomingGsmSmsResponse(
            ok ? noError(serial) : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::acknowledgeIncomingGsmSmsWithPdu(int32_t serial, bool success,
                                                                      const std::string&) {
    bool ok = mController->wmsAckLastMtSms(success, success ? 0 : 0x6F, 0xFF);
    respond()->acknowledgeIncomingGsmSmsWithPduResponse(
            ok ? noError(serial) : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::getSmscAddress(int32_t serial) {
    std::string smsc;
    if (!mController->isModemActive()) {
        respond()->getSmscAddressResponse(errorResponse(serial, RadioError::RADIO_NOT_AVAILABLE),
                                          "");
        return ScopedAStatus::ok();
    }
    bool ok = mController->wmsGetSmsc(smsc);
    respond()->getSmscAddressResponse(ok ? noError(serial)
                                         : errorResponse(serial, RadioError::GENERIC_FAILURE),
                                      smsc);
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::setSmscAddress(int32_t serial, const std::string& smsc) {
    bool ok = mController->wmsSetSmsc(smsc);
    respond()->setSmscAddressResponse(ok ? noError(serial)
                                         : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::writeSmsToSim(int32_t serial,
                                                   const aidlMsg::SmsWriteArgs& args) {
    uint32_t idx = 0;
    bool ok = mController->wmsWriteSim(args.smsc, args.pdu, idx);
    respond()->writeSmsToSimResponse(ok ? noError(serial)
                                        : errorResponse(serial, RadioError::GENERIC_FAILURE),
                                     static_cast<int32_t>(idx));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::deleteSmsOnSim(int32_t serial, int32_t index) {
    bool ok = mController->wmsDeleteSim(static_cast<uint32_t>(std::max(0, index)));
    respond()->deleteSmsOnSimResponse(ok ? noError(serial)
                                         : errorResponse(serial, RadioError::GENERIC_FAILURE));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::reportSmsMemoryStatus(int32_t serial, bool) {
    respond()->reportSmsMemoryStatusResponse(noError(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::getGsmBroadcastConfig(int32_t serial) {
    respond()->getGsmBroadcastConfigResponse(noError(serial), {});
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::setGsmBroadcastConfig(
        int32_t serial, const std::vector<aidlMsg::GsmBroadcastSmsConfigInfo>&) {
    respond()->setGsmBroadcastConfigResponse(noError(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::setGsmBroadcastActivation(int32_t serial, bool) {
    respond()->setGsmBroadcastActivationResponse(noError(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::acknowledgeLastIncomingCdmaSms(int32_t serial,
                                                                    const aidlMsg::CdmaSmsAck&) {
    respond()->acknowledgeLastIncomingCdmaSmsResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::deleteSmsOnRuim(int32_t serial, int32_t) {
    respond()->deleteSmsOnRuimResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::getCdmaBroadcastConfig(int32_t serial) {
    respond()->getCdmaBroadcastConfigResponse(notSupported(serial), {});
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::sendCdmaSms(int32_t serial, const aidlMsg::CdmaSmsMessage&) {
    respond()->sendCdmaSmsResponse(notSupported(serial), {});
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::sendCdmaSmsExpectMore(int32_t serial,
                                                           const aidlMsg::CdmaSmsMessage&) {
    respond()->sendCdmaSmsExpectMoreResponse(notSupported(serial), {});
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::sendImsSms(int32_t serial, const aidlMsg::ImsSmsMessage&) {
    respond()->sendImsSmsResponse(notSupported(serial), {});
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::setCdmaBroadcastActivation(int32_t serial, bool) {
    respond()->setCdmaBroadcastActivationResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::setCdmaBroadcastConfig(
        int32_t serial, const std::vector<aidlMsg::CdmaBroadcastSmsConfigInfo>&) {
    respond()->setCdmaBroadcastConfigResponse(notSupported(serial));
    return ScopedAStatus::ok();
}

ScopedAStatus CitymanRadioMessaging::writeSmsToRuim(int32_t serial,
                                                    const aidlMsg::CdmaSmsWriteArgs&) {
    respond()->writeSmsToRuimResponse(notSupported(serial), 0);
    return ScopedAStatus::ok();
}

}  // namespace android::hardware::radio::cityman
