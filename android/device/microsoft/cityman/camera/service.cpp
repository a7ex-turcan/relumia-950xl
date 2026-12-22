/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * The torch-only camera provider's service (#17): see Torch.h.
 */
#define LOG_TAG "cityman-camera"

#include <android-base/logging.h>
#include <android/binder_manager.h>
#include <android/binder_process.h>

#include "Torch.h"

using aidl::android::hardware::camera::provider::implementation::TorchProvider;

int main() {
    LOG(INFO) << "cityman camera provider (rear 20 MP IMX230 + Hill flash) starting";
    ABinderProcess_setThreadPoolMaxThreadCount(4);
    ABinderProcess_startThreadPool();

    auto provider = ndk::SharedRefBase::make<TorchProvider>();
    const std::string name = std::string() + TorchProvider::descriptor + "/internal/0";
    CHECK_EQ(AServiceManager_addService(provider->asBinder().get(), name.c_str()), STATUS_OK);

    ABinderProcess_joinThreadPool();
    return EXIT_FAILURE;  // not reached
}
