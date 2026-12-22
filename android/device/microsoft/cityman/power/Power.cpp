/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "power-cityman"

#include "Power.h"

#include <android-base/file.h>
#include <android-base/logging.h>
#include <android-base/parseint.h>
#include <android-base/properties.h>
#include <android-base/strings.h>

#include <unistd.h>

#include <algorithm>
#include <cerrno>
#include <cinttypes>
#include <cstdio>
#include <cstring>

namespace aidl::android::hardware::power::impl::cityman {

using namespace std::chrono_literals;
using ndk::ScopedAStatus;

namespace {

constexpr char kA53[] = "/sys/devices/system/cpu/cpufreq/policy0/";
constexpr char kA57[] = "/sys/devices/system/cpu/cpufreq/policy4/";
constexpr char kTopAppUclamp[] = "/dev/cpuctl/top-app/cpu.uclamp.min";
constexpr char kForegroundUclamp[] = "/dev/cpuctl/foreground/cpu.uclamp.min";
// devfreq's floor, in Hz (0 is none); its ceiling (debug.cityman.gpu_max, thermal) wins over it.
constexpr char kGpuMin[] = "/sys/class/devfreq/fdb00000.gpu/min_freq";
// The Adreno 430's top rate here (msm's OPP table, #9).
constexpr int kGpuTopHz = 628000000;
constexpr char kBoostMs[] = "debug.cityman.boost_ms";
constexpr int kBoostMsDefault = 600;
// A start that never reports its first frame must not hold the lift for ever.
constexpr auto kLaunchAtMost = 3000ms;
// After the first frame of a started app there are more, and they are its heaviest.
constexpr auto kAfterLaunch = 250ms;
// Tap to wake (kernel patch 0204): Synaptics S3708AR F12 wake_gesture ("off", "single", "double").
constexpr char kTapWakeFile[] = "/sys/bus/rmi4/devices/rmi4-00.fn12/wake_gesture";
constexpr char kTapWakeProperty[] = "persist.vendor.cityman.tap_to_wake";

int readInt(const std::string& file) {
    std::string text;
    int value = 0;
    if (!::android::base::ReadFileToString(file, &text)) return -1;
    // cpu.uclamp.min reads as "50.00"
    text = ::android::base::Trim(text);
    text = text.substr(0, text.find('.'));
    return ::android::base::ParseInt(text, &value) ? value : -1;
}

ScopedAStatus unsupported() {
    return ScopedAStatus::fromExceptionCode(EX_UNSUPPORTED_OPERATION);
}

int64_t bit(Mode mode) {
    return int64_t{1} << static_cast<int>(mode);
}

int64_t bit(Boost boost) {
    return int64_t{1} << static_cast<int>(boost);
}

}  // namespace

Power::Power()
    : mKnobs{
              {"top-app uclamp.min (%)", kTopAppUclamp, "debug.cityman.boost_uclamp",
               "debug.cityman.topapp_uclamp_min", 0, 100},
              {"foreground uclamp.min (%)", kForegroundUclamp, "debug.cityman.boost_fg_uclamp",
               "debug.cityman.fg_uclamp_min", 0, 100},
              {"A53 lowest speed (kHz)", std::string(kA53) + "scaling_min_freq",
               "debug.cityman.boost_a53_khz", "debug.cityman.a53_min",
               readInt(std::string(kA53) + "cpuinfo_min_freq"),
               readInt(std::string(kA53) + "cpuinfo_max_freq")},
              {"A57 lowest speed (kHz)", std::string(kA57) + "scaling_min_freq",
               "debug.cityman.boost_a57_khz", "debug.cityman.a57_min",
               readInt(std::string(kA57) + "cpuinfo_min_freq"),
               readInt(std::string(kA57) + "cpuinfo_max_freq")},
              {"GPU lowest speed (Hz)", kGpuMin, "debug.cityman.boost_gpu_hz",
               "debug.cityman.gpu_min", 0, kGpuTopHz},
      } {
    for (const auto& knob : mKnobs) {
        LOG(INFO) << knob.name << ": " << knob.file << ", lifted by " << knob.boostProperty
                  << ", at rest " << knob.restProperty << " or " << knob.restDefault;
    }
    mTapWakeSupported = access(kTapWakeFile, F_OK) == 0;
    LOG(INFO) << "tap to wake (" << kTapWakeFile
              << "): " << (mTapWakeSupported ? "supported" : "not found");
    mSince = Clock::now();
    mLowering = std::thread([this] { lowerWhenDue(); });
}

void Power::updateTapWakeLocked() {
    if (!mTapWakeSupported) return;
    std::string want = "off";
    if (mTapWake && !mInteractive) {
        const std::string pref = ::android::base::GetProperty(kTapWakeProperty, "single");
        if (pref == "double") {
            want = "double";
        } else if (pref == "off") {
            want = "off";
        } else {
            want = "single";
        }
    }
    if (want == mTapWakeWritten) return;
    if (::android::base::WriteStringToFile(want, kTapWakeFile)) {
        if (want != "off") mTapWakeArms++;
        mTapWakeWritten = want;
    } else {
        mTapWakeFailedWrites++;
        PLOG(ERROR) << "cannot write " << want << " to " << kTapWakeFile;
    }
}

bool Power::writeLocked(Knob& knob, int value) {
    if (::android::base::WriteStringToFile(std::to_string(value), knob.file)) return true;
    const int why = errno;
    if (knob.failedWrites++ < 3) {
        LOG(ERROR) << "cannot write " << value << " to " << knob.file << ": " << strerror(why);
    }
    return false;
}

void Power::liftLocked() {
    for (auto& knob : mKnobs) {
        const int value =
                std::min(::android::base::GetIntProperty(knob.boostProperty, 0), knob.highest);
        if (value > 0 && writeLocked(knob, value)) knob.lifted = value;
    }
}

void Power::lowerLocked() {
    for (auto& knob : mKnobs) {
        if (knob.lifted == 0) continue;
        const int rest = ::android::base::GetIntProperty(knob.restProperty, knob.restDefault);
        // A rest value that cannot be written still ends the lift: the next lift writes again.
        if (rest >= 0) writeLocked(knob, rest);
        knob.lifted = 0;
    }
}

bool Power::dueLocked(Clock::time_point now) const {
    return !mLowPower && mInteractive && now < std::max(mTouchUntil, mLaunchUntil);
}

void Power::updateLocked() {
    const auto now = Clock::now();
    const bool due = dueLocked(now);
    if (due == mLifted) return;
    if (due) {
        liftLocked();
        mLifts++;
    } else {
        lowerLocked();
        mLiftedFor += std::chrono::duration_cast<std::chrono::milliseconds>(now - mSince);
    }
    mLifted = due;
    mSince = now;
}

void Power::lowerWhenDue() {
    std::unique_lock<std::mutex> lock(mMutex);
    for (;;) {
        updateLocked();
        if (mLifted) {
            mWake.wait_until(lock, std::max(mTouchUntil, mLaunchUntil));
        } else {
            mWake.wait(lock);
        }
    }
}

ScopedAStatus Power::setBoost(Boost type, int32_t durationMs) {
    if (type != Boost::INTERACTION) return ScopedAStatus::ok();
    const auto hold = std::chrono::milliseconds(
            durationMs > 0 ? durationMs
                           : ::android::base::GetIntProperty(kBoostMs, kBoostMsDefault, 0, 10000));
    std::lock_guard<std::mutex> lock(mMutex);
    mInteractions++;
    mTouchUntil = std::max(mTouchUntil, Clock::now() + hold);
    updateLocked();
    // A later end, perhaps: the other thread looks at it again.
    mWake.notify_one();
    return ScopedAStatus::ok();
}

ScopedAStatus Power::isBoostSupported(Boost type, bool* _aidl_return) {
    *_aidl_return = type == Boost::INTERACTION;
    return ScopedAStatus::ok();
}

ScopedAStatus Power::setMode(Mode type, bool enabled) {
    std::lock_guard<std::mutex> lock(mMutex);
    switch (type) {
        case Mode::LAUNCH:
            if (enabled) {
                mLaunches++;
                mLaunchUntil = Clock::now() + kLaunchAtMost;
            } else {
                mLaunchUntil = std::min(mLaunchUntil, Clock::now() + kAfterLaunch);
            }
            break;
        case Mode::LOW_POWER:
            mLowPower = enabled;
            break;
        case Mode::INTERACTIVE:
            mInteractive = enabled;
            break;
        case Mode::DOUBLE_TAP_TO_WAKE:
            mTapWake = enabled;
            break;
        default:
            return ScopedAStatus::ok();
    }
    updateTapWakeLocked();
    updateLocked();
    mWake.notify_one();
    return ScopedAStatus::ok();
}

ScopedAStatus Power::isModeSupported(Mode type, bool* _aidl_return) {
    *_aidl_return = type == Mode::LAUNCH || type == Mode::LOW_POWER || type == Mode::INTERACTIVE ||
                    (mTapWakeSupported && type == Mode::DOUBLE_TAP_TO_WAKE);
    return ScopedAStatus::ok();
}

ScopedAStatus Power::getSupportInfo(SupportInfo* _aidl_return) {
    SupportInfo info;
    info.usesSessions = false;
    info.modes = bit(Mode::LAUNCH) | bit(Mode::LOW_POWER) | bit(Mode::INTERACTIVE);
    if (mTapWakeSupported) info.modes |= bit(Mode::DOUBLE_TAP_TO_WAKE);
    info.boosts = bit(Boost::INTERACTION);
    *_aidl_return = info;
    return ScopedAStatus::ok();
}

ScopedAStatus Power::createHintSession(int32_t, int32_t, const std::vector<int32_t>&, int64_t,
                                       std::shared_ptr<IPowerHintSession>* _aidl_return) {
    *_aidl_return = nullptr;
    return unsupported();
}

ScopedAStatus Power::createHintSessionWithConfig(int32_t, int32_t, const std::vector<int32_t>&,
                                                 int64_t, SessionTag, SessionConfig*,
                                                 std::shared_ptr<IPowerHintSession>* _aidl_return) {
    *_aidl_return = nullptr;
    return unsupported();
}

ScopedAStatus Power::getHintSessionPreferredRate(int64_t* outNanoseconds) {
    *outNanoseconds = -1;
    return unsupported();
}

ScopedAStatus Power::getSessionChannel(int32_t, int32_t, ChannelConfig*) {
    return unsupported();
}

ScopedAStatus Power::closeSessionChannel(int32_t, int32_t) {
    return unsupported();
}

ScopedAStatus Power::getCpuHeadroom(const CpuHeadroomParams&, CpuHeadroomResult*) {
    return unsupported();
}

ScopedAStatus Power::getGpuHeadroom(const GpuHeadroomParams&, GpuHeadroomResult*) {
    return unsupported();
}

ScopedAStatus Power::sendCompositionData(const std::vector<CompositionData>&) {
    return unsupported();
}

ScopedAStatus Power::sendCompositionUpdate(const CompositionUpdate&) {
    return unsupported();
}

binder_status_t Power::dump(int fd, const char**, uint32_t) {
    std::lock_guard<std::mutex> lock(mMutex);
    auto liftedFor = mLiftedFor;
    if (mLifted) {
        liftedFor += std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - mSince);
    }
    dprintf(fd, "The CPUs lifted at a touch (held %d ms after the last) and while an app starts\n",
            ::android::base::GetIntProperty(kBoostMs, kBoostMsDefault, 0, 10000));
    dprintf(fd, "  now: %s; the screen %s%s\n", mLifted ? "lifted" : "at rest",
            mInteractive ? "on" : "off", mLowPower ? ", battery saver on (never lifted)" : "");
    for (const auto& knob : mKnobs) {
        dprintf(fd,
                "  %s (%s): in the file %d; lifted to %d (%s), at rest %d (%s)%s; writes that "
                "failed: %" PRId64 "\n",
                knob.name, knob.file.c_str(), readInt(knob.file),
                ::android::base::GetIntProperty(knob.boostProperty, 0), knob.boostProperty,
                ::android::base::GetIntProperty(knob.restProperty, knob.restDefault),
                knob.restProperty, knob.lifted ? ", lifted now" : "", knob.failedWrites);
    }
    dprintf(fd,
            "  touches told (at most one every 100 ms): %" PRId64 ", app starts: %" PRId64
            "; lifted %" PRId64 " times, %" PRId64 " ms in all\n",
            mInteractions, mLaunches, mLifts, static_cast<int64_t>(liftedFor.count()));
    std::string inFile;
    ::android::base::ReadFileToString(kTapWakeFile, &inFile);
    dprintf(fd,
            "Tap to wake (%s): %s; %s (pref %s); in file: %s; armed %" PRId64
            " times, failed writes: %" PRId64 "\n",
            kTapWakeFile, mTapWakeSupported ? "supported" : "NOT SUPPORTED",
            mTapWake ? "on in Settings" : "off in Settings",
            ::android::base::GetProperty(kTapWakeProperty, "single").c_str(),
            ::android::base::Trim(inFile).c_str(), mTapWakeArms, mTapWakeFailedWrites);
    return STATUS_OK;
}

}  // namespace aidl::android::hardware::power::impl::cityman
