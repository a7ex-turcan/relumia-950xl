// SPDX-License-Identifier: Apache-2.0
// Lumia 950 XL (cityman): AIDL IFace V5 Iris Biometric HAL service entry point.
#define LOG_TAG "CitymanIrisFaceHal"

#include "FaceHal.h"

#include <android/binder_manager.h>
#include <android/binder_process.h>
#include <log/log.h>

using aidl::android::hardware::biometrics::face::IrisFaceHal;

int main() {
    ABinderProcess_setThreadPoolMaxThreadCount(4);
    auto hal = ndk::SharedRefBase::make<IrisFaceHal>();
    const std::string instance = std::string(IrisFaceHal::descriptor) + "/default";
    binder_status_t status =
            AServiceManager_addService(hal->asBinder().get(), instance.c_str());
    if (status != STATUS_OK) {
        ALOGE("Failed to register %s: %d", instance.c_str(), status);
        return 1;
    }
    ALOGI("Registered %s (Lumia 950 XL 850nm NIR Iris Biometric HAL)", instance.c_str());
    ABinderProcess_joinThreadPool();
    return 0;
}
