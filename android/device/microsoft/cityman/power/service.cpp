/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 */

#define LOG_TAG "power-cityman"

#include "Power.h"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

using aidl::android::hardware::power::impl::cityman::Power;

int main() {
    // One thread answers the framework (this one); ending a lift has a thread of its own.
    ABinderProcess_setThreadPoolMaxThreadCount(0);

    auto power = ndk::SharedRefBase::make<Power>();
    binder_status_t status = AServiceManager_addService(power->asBinder().get(),
                                                        Power::makeServiceName("default").c_str());
    CHECK_EQ(status, STATUS_OK);

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // not reached
}
