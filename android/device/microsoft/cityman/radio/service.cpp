/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */
#define LOG_TAG "cityman-radio"

#include "CitymanRadio.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include <memory>
#include <string>
#include <vector>

namespace android::hardware::radio::cityman {

using namespace std::string_literals;

static std::vector<std::shared_ptr<ndk::ICInterface>> gPublishedHals;

template <typename T, typename... Args>
static std::shared_ptr<T> publishSlotHal(const std::string& slot,
                                         std::shared_ptr<minimal::SlotContext> context,
                                         Args&&... args) {
    const auto instance = T::descriptor + "/"s + slot;
    if (!AServiceManager_isDeclared(instance.c_str())) {
        LOG(WARNING) << instance << " is not declared in VINTF";
        return nullptr;
    }
    auto hal = ndk::SharedRefBase::make<T>(context, std::forward<Args>(args)...);
    gPublishedHals.push_back(hal);
    context->addHal(hal);
    const auto status = AServiceManager_addService(hal->asBinder().get(), instance.c_str());
    CHECK_EQ(status, STATUS_OK) << "Failed to register " << instance;
    LOG(INFO) << "Registered " << instance;
    return hal;
}

void runService() {
    android::base::InitLogging(nullptr, android::base::LogdLogger(android::base::RADIO));
    android::base::SetDefaultTag("cityman-radio");
    LOG(INFO) << "Lumia 950 XL Stage-3 AIDL IRadio V4 HAL starting";

    ABinderProcess_setThreadPoolMaxThreadCount(2);
    ABinderProcess_startThreadPool();

    auto controller = std::make_shared<ModemController>();
    auto slot1Context = std::make_shared<minimal::SlotContext>(1);

    auto configHal = ndk::SharedRefBase::make<CitymanRadioConfig>(controller);
    gPublishedHals.push_back(configHal);
    const auto cfgInst = CitymanRadioConfig::descriptor + "/default"s;
    CHECK_EQ(AServiceManager_addService(configHal->asBinder().get(), cfgInst.c_str()), STATUS_OK);
    LOG(INFO) << "Registered " << cfgInst;

    auto modemHal = publishSlotHal<CitymanRadioModem>("slot1", slot1Context, controller);
    auto simHal = publishSlotHal<CitymanRadioSim>("slot1", slot1Context, controller);
    publishSlotHal<CitymanRadioNetwork>("slot1", slot1Context, controller);
    publishSlotHal<CitymanRadioData>("slot1", slot1Context, controller);
    auto voiceHal = publishSlotHal<CitymanRadioVoice>("slot1", slot1Context, controller);
    auto msgHal = publishSlotHal<CitymanRadioMessaging>("slot1", slot1Context, controller);

    controller->attachHals(configHal, modemHal, simHal, voiceHal, msgHal);
    controller->startWatcher();

    // Mark RIL framework link ready: reports UNAVAILABLE when modem=0, OFF/ON when modem=1.
    slot1Context->setConnected();
    LOG(INFO) << "Lumia 950 XL AIDL IRadio V4 HAL ready";

    ABinderProcess_joinThreadPool();
}

}  // namespace android::hardware::radio::cityman

int main() {
    android::hardware::radio::cityman::runService();
    return 1;
}
