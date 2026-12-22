/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Android's power HAL for the Lumia 950 XL (#9): the CPUs lifted while somebody touches the screen
 * and while an app starts, and left to the governor (schedutil) the rest of the time.
 *
 * Why: most frames of a scroll here wait on the CPU, not the GPU. The longest stage of almost every
 * frame is HWUI's RenderThread issuing its GL calls into Mesa (14 ms at the median in Settings, on
 * the A53s or a slow A57). A/B on 18 Dec 2026 with the app on screen held at uclamp.min 50 % (over
 * the A53s' capacity, 459 of 1024, so its threads go to the A57s at >= ~1.25 GHz): that stage fell
 * to 6-8 ms and Settings' p50/p90 from 22/30 to 17/25 ms, but held all the time it cost 50 to
 * 100 mA, which this phone's old battery cannot spare (#37). So only while it matters:
 *
 * - Boost INTERACTION: the input dispatcher's, at a touch, at most every 100 ms while it lasts. The
 *   lift starts at once and ends debug.cityman.boost_ms (600) after the last one, or after the time
 *   the call names: the fling after the finger lifts is inside that.
 * - Mode LAUNCH: on while an activity starts, until its first frame. The lift lasts while it is
 *   on (three seconds at most) and 250 ms longer.
 * - Mode LOW_POWER (battery saver): no lift at all.
 * - Mode INTERACTIVE: the screen going off ends a lift.
 *
 * What a lift is, read from properties when one starts, so that adb's shell can change them
 * between two touches (setprop; 0 leaves that knob alone):
 *   debug.cityman.boost_uclamp    top-app's cpu.uclamp.min, in % (0-100)
 *   debug.cityman.boost_fg_uclamp foreground's cpu.uclamp.min, in %: SystemUI is there, also with
 *                                 the shade open (18 Dec), and so out of top-app's reach
 *   debug.cityman.boost_a53_khz   the A53s' lowest speed (policy0's scaling_min_freq)
 *   debug.cityman.boost_a57_khz   the A57s' lowest speed (policy4's scaling_min_freq)
 *   debug.cityman.boost_gpu_hz    the GPU's lowest speed, in Hz (msm's devfreq min_freq): a pull
 *                                 of the shade starts with the GPU at 27 MHz, and simple_ondemand,
 *                                 polling every 50 ms, takes 100-200 ms to reach 628 (18 Dec)
 *   debug.cityman.boost_ms        how long a touch holds it, after the last one
 * The ceilings stay: the A57 cap (debug.cityman.a57_max, #37) and the thermal trips win over a
 * floor above them. When a lift ends each knob it moved goes back to its value at rest:
 * debug.cityman.topapp_uclamp_min, debug.cityman.fg_uclamp_min, debug.cityman.a53_min,
 * debug.cityman.a57_min and debug.cityman.gpu_min (init.cityman.rc writes those too) or, unset, 0
 * and the lowest speed.
 *
 * Nothing else: no hint sessions (the framework then makes none, and HWUI stops sending its frame
 * times over binder), no headroom, no composition data.
 *
 * What it did since it started: dumpsys android.hardware.power.IPower/default
 */

#pragma once

#include <aidl/android/hardware/power/BnPower.h>

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>
#include <thread>

namespace aidl::android::hardware::power::impl::cityman {

class Power : public BnPower {
  public:
    Power();

    ndk::ScopedAStatus setMode(Mode type, bool enabled) override;
    ndk::ScopedAStatus isModeSupported(Mode type, bool* _aidl_return) override;
    ndk::ScopedAStatus setBoost(Boost type, int32_t durationMs) override;
    ndk::ScopedAStatus isBoostSupported(Boost type, bool* _aidl_return) override;
    ndk::ScopedAStatus createHintSession(int32_t tgid, int32_t uid,
                                         const std::vector<int32_t>& threadIds,
                                         int64_t durationNanos,
                                         std::shared_ptr<IPowerHintSession>* _aidl_return) override;
    ndk::ScopedAStatus createHintSessionWithConfig(
            int32_t tgid, int32_t uid, const std::vector<int32_t>& threadIds, int64_t durationNanos,
            SessionTag tag, SessionConfig* config,
            std::shared_ptr<IPowerHintSession>* _aidl_return) override;
    ndk::ScopedAStatus getHintSessionPreferredRate(int64_t* outNanoseconds) override;
    ndk::ScopedAStatus getSessionChannel(int32_t tgid, int32_t uid,
                                         ChannelConfig* _aidl_return) override;
    ndk::ScopedAStatus closeSessionChannel(int32_t tgid, int32_t uid) override;
    ndk::ScopedAStatus getSupportInfo(SupportInfo* _aidl_return) override;
    ndk::ScopedAStatus getCpuHeadroom(const CpuHeadroomParams& params,
                                      CpuHeadroomResult* _aidl_return) override;
    ndk::ScopedAStatus getGpuHeadroom(const GpuHeadroomParams& params,
                                      GpuHeadroomResult* _aidl_return) override;
    ndk::ScopedAStatus sendCompositionData(const std::vector<CompositionData>& in_data) override;
    ndk::ScopedAStatus sendCompositionUpdate(const CompositionUpdate& in_update) override;

    binder_status_t dump(int fd, const char** args, uint32_t numArgs) override;

  private:
    using Clock = std::chrono::steady_clock;

    // One knob a lift moves: a file, its value during a lift and its value at rest.
    struct Knob {
        const char* name;
        std::string file;
        const char* boostProperty;
        const char* restProperty;
        int restDefault = 0;
        int highest = 0;  // what a lift may write at most
        int lifted = 0;  // what the lift wrote; 0 while not lifted
        int64_t failedWrites = 0;
    };

    // All with mMutex held.
    bool dueLocked(Clock::time_point now) const;
    // Lifts or lowers when due, and counts.
    void updateLocked();
    void liftLocked();
    void lowerLocked();
    bool writeLocked(Knob& knob, int value);
    // The thread that ends a lift when its time is up.
    void lowerWhenDue();
    // Tap to wake (kernel patch 0204): arms wake_gesture with screen off when enabled.
    void updateTapWakeLocked();

    Knob mKnobs[5];

    std::mutex mMutex;
    std::condition_variable mWake;
    std::thread mLowering;
    Clock::time_point mTouchUntil{};
    Clock::time_point mLaunchUntil{};
    bool mLowPower = false;
    bool mInteractive = true;
    bool mLifted = false;
    Clock::time_point mSince{};

    // Tap to wake state
    bool mTapWakeSupported = false;
    bool mTapWake = false;
    std::string mTapWakeWritten;
    int64_t mTapWakeArms = 0;
    int64_t mTapWakeFailedWrites = 0;

    // For dump().
    int64_t mInteractions = 0;
    int64_t mLaunches = 0;
    int64_t mLifts = 0;
    std::chrono::milliseconds mLiftedFor{0};
};

}  // namespace aidl::android::hardware::power::impl::cityman
