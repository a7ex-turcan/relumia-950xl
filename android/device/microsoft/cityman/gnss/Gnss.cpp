/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "cityman-gnss"

#include "Gnss.h"

#include <aidl/android/hardware/gnss/GnssSignalType.h>
#include <android-base/logging.h>
#include <time.h>

#include <algorithm>
#include <vector>

namespace aidl::android::hardware::gnss::implementation {
namespace {

int64_t elapsedRealtimeMs() {
    struct timespec ts {};
    clock_gettime(CLOCK_BOOTTIME, &ts);
    return static_cast<int64_t>(ts.tv_sec) * 1000LL + ts.tv_nsec / 1000000LL;
}

ndk::ScopedAStatus unsupported() {
    return ndk::ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

}  // namespace

Gnss::Gnss() {
    QmiLocClient::Callbacks cbs;
    cbs.onLocation = [this](const GnssLocation& loc) {
        auto cb = getCallback();
        if (cb) cb->gnssLocationCb(loc);
    };
    cbs.onSvStatus = [this](const std::vector<IGnssCallback::GnssSvInfo>& svs) {
        auto cb = getCallback();
        if (cb) cb->gnssSvStatusCb(svs);
    };
    cbs.onNmea = [this](int64_t ts, const std::string& nmea) {
        auto cb = getCallback();
        if (cb) cb->gnssNmeaCb(ts, nmea);
    };
    cbs.onStatus = [this](IGnssCallback::GnssStatusValue st) {
        auto cb = getCallback();
        if (cb) cb->gnssStatusCb(st);
    };
    cbs.onRequestTime = [this]() {
        auto cb = getCallback();
        if (cb) cb->gnssRequestTimeCb();
    };
    mClient.startClient(std::move(cbs));
}

Gnss::~Gnss() {
    mClient.stopClient();
}

std::shared_ptr<IGnssCallback> Gnss::getCallback() const {
    std::lock_guard<std::mutex> l(mCbLock);
    return mCallback;
}

ndk::ScopedAStatus Gnss::setCallback(const std::shared_ptr<IGnssCallback>& callback) {
    if (!callback) {
        return ndk::ScopedAStatus::fromServiceSpecificError(ERROR_INVALID_ARGUMENT);
    }
    {
        std::lock_guard<std::mutex> l(mCbLock);
        mCallback = callback;
    }

    LOG(INFO) << "setCallback registered (QMI_LOC connected=" << mClient.isConnected() << ")";

    const int32_t caps = IGnssCallback::CAPABILITY_SCHEDULING |
                         IGnssCallback::CAPABILITY_SINGLE_SHOT |
                         IGnssCallback::CAPABILITY_ON_DEMAND_TIME;
    callback->gnssSetCapabilitiesCb(caps);

    IGnssCallback::GnssSystemInfo sysInfo {};
    sysInfo.yearOfHw = 2016;
    sysInfo.name = "Qualcomm MSM8994 QMI_LOC v2 (cityman)";
    callback->gnssSetSystemInfoCb(sysInfo);

    std::vector<GnssSignalType> sigs = {
            {GnssConstellationType::GPS, 1575420000.0, GnssSignalType::CODE_TYPE_C},
            {GnssConstellationType::GLONASS, 1602000000.0, GnssSignalType::CODE_TYPE_C},
            {GnssConstellationType::BEIDOU, 1561098000.0, GnssSignalType::CODE_TYPE_I},
            {GnssConstellationType::GALILEO, 1575420000.0, GnssSignalType::CODE_TYPE_C},
    };
    callback->gnssSetSignalTypeCapabilitiesCb(sigs);

    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::close() {
    mClient.stopSession();
    std::lock_guard<std::mutex> l(mCbLock);
    mCallback.reset();
    return ndk::ScopedAStatus::ok();
}

// All unimplemented extensions MUST return EX_UNSUPPORTED_OPERATION: AOSP's
// frameworks/base/services/core/jni/gnss/Gnss.cpp checks checkAidlStatus(status)
// without checking the returned sp<> for null, so returning ok() + nullptr crashes
// system_server inside GnssPsdsAidl::setCallback() et al.
ndk::ScopedAStatus Gnss::getExtensionPsds(std::shared_ptr<IGnssPsds>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionGnssBatching(std::shared_ptr<IGnssBatching>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionGnssGeofence(std::shared_ptr<IGnssGeofence>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionGnssNavigationMessage(
        std::shared_ptr<IGnssNavigationMessageInterface>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionMeasurementCorrections(
        std::shared_ptr<measurement_corrections::IMeasurementCorrectionsInterface>*) {
    return unsupported();
}

// Non-nullable extensions MUST return EX_UNSUPPORTED_OPERATION (per Gnss.cpp JNI contract)
ndk::ScopedAStatus Gnss::getExtensionGnssConfiguration(std::shared_ptr<IGnssConfiguration>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionGnssMeasurement(
        std::shared_ptr<IGnssMeasurementInterface>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionGnssPowerIndication(std::shared_ptr<IGnssPowerIndication>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionAGnss(std::shared_ptr<IAGnss>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionAGnssRil(std::shared_ptr<IAGnssRil>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionGnssDebug(std::shared_ptr<IGnssDebug>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionGnssVisibilityControl(
        std::shared_ptr<visibility_control::IGnssVisibilityControl>*) {
    return unsupported();
}
ndk::ScopedAStatus Gnss::getExtensionGnssAntennaInfo(std::shared_ptr<IGnssAntennaInfo>*) {
    return unsupported();
}

ndk::ScopedAStatus Gnss::start() {
    auto cb = getCallback();
    if (cb) cb->gnssStatusCb(IGnssCallback::GnssStatusValue::SESSION_BEGIN);
    mClient.startSession();
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::stop() {
    mClient.stopSession();
    auto cb = getCallback();
    if (cb) cb->gnssStatusCb(IGnssCallback::GnssStatusValue::SESSION_END);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::injectTime(int64_t timeMs, int64_t timeReferenceMs,
                                    int32_t uncertaintyMs) {
    int64_t delta = std::max<int64_t>(0, elapsedRealtimeMs() - timeReferenceMs);
    uint32_t unc = static_cast<uint32_t>(std::max<int32_t>(1, uncertaintyMs));
    mClient.injectUtcTime(timeMs + delta, unc, 2);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::injectLocation(const GnssLocation& location) {
    if ((location.gnssLocationFlags & GnssLocation::HAS_LAT_LONG) == 0) {
        return ndk::ScopedAStatus::ok();
    }
    float unc = (location.gnssLocationFlags & GnssLocation::HAS_HORIZONTAL_ACCURACY)
                        ? static_cast<float>(location.horizontalAccuracyMeters)
                        : 500.0f;
    bool hasAlt = (location.gnssLocationFlags & GnssLocation::HAS_ALTITUDE) != 0;
    mClient.injectPosition(location.latitudeDegrees, location.longitudeDegrees, unc, hasAlt,
                           static_cast<float>(location.altitudeMeters), location.timestampMillis);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::injectBestLocation(const GnssLocation& location) {
    return injectLocation(location);
}

ndk::ScopedAStatus Gnss::deleteAidingData(GnssAidingData aidingDataFlags) {
    mClient.deleteAidingData(static_cast<int32_t>(aidingDataFlags));
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::setPositionMode(const PositionModeOptions& options) {
    uint32_t rec = (options.recurrence == GnssPositionRecurrence::RECURRENCE_SINGLE) ? 2 : 1;
    uint32_t acc = (options.preferredAccuracyMeters > 0 && options.preferredAccuracyMeters <= 10)
                           ? 3
                           : ((options.preferredAccuracyMeters > 0 &&
                               options.preferredAccuracyMeters <= 100)
                                      ? 2
                                      : 3);
    uint32_t iv = static_cast<uint32_t>(std::max<int32_t>(1000, options.minIntervalMs));
    mClient.setPositionMode(rec, acc, iv);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::startSvStatus() {
    mClient.setSvStatusEnabled(true);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::stopSvStatus() {
    mClient.setSvStatusEnabled(false);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::startNmea() {
    mClient.setNmeaEnabled(true);
    return ndk::ScopedAStatus::ok();
}

ndk::ScopedAStatus Gnss::stopNmea() {
    mClient.setNmeaEnabled(false);
    return ndk::ScopedAStatus::ok();
}

}  // namespace aidl::android::hardware::gnss::implementation
