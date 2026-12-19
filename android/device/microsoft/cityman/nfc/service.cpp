/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * The NFC HAL's service (#15): see Nfc.h.
 */
#define LOG_TAG "cityman-nfc"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include "Nfc.h"

using aidl::android::hardware::nfc::Nfc;

int main() {
    LOG(INFO) << "NFC HAL for the PN547 (NXP pn8x) starting";
    // NXP's own AIDL service runs one extra binder thread: a callback may call back in
    ABinderProcess_setThreadPoolMaxThreadCount(1);
    ABinderProcess_startThreadPool();

    auto nfc = ndk::SharedRefBase::make<Nfc>();
    const std::string name = std::string() + Nfc::descriptor + "/default";
    CHECK_EQ(AServiceManager_addService(nfc->asBinder().get(), name.c_str()), STATUS_OK);

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // not reached
}
