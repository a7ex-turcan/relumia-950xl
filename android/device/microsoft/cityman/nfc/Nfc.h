/*
 * SPDX-FileCopyrightText: relumia-950xl contributors
 * SPDX-License-Identifier: Apache-2.0
 *
 * Android's NFC HAL for the Lumia 950 XL's PN547 (#15): the AIDL INfc service over NXP's pn8x HAL
 * (hardware/nxp/nfc/pn8x, the nfc_nci_nxp library), which still knows the PN547C2 but only came
 * with HIDL services; this Android's framework compatibility matrix takes only the AIDL HAL.
 * The service follows NXP's AIDL wrapper for its newer controllers (hardware/nxp/nfc/snxxx/aidl/1.0,
 * Copyright 2022 NXP, Apache-2.0), mapped onto pn8x's entry points.
 *
 * The kernel side is the pn54x_i2c module (/dev/pn54x, tools/phone/kmod/pn54x_i2c).
 */
#pragma once

#include <aidl/android/hardware/nfc/BnNfc.h>
#include <aidl/android/hardware/nfc/INfcClientCallback.h>

#include <mutex>

namespace aidl::android::hardware::nfc {

class Nfc : public BnNfc {
  public:
    ::ndk::ScopedAStatus open(const std::shared_ptr<INfcClientCallback>& clientCallback) override;
    ::ndk::ScopedAStatus close(NfcCloseType type) override;
    ::ndk::ScopedAStatus coreInitialized() override;
    ::ndk::ScopedAStatus factoryReset() override;
    ::ndk::ScopedAStatus getConfig(NfcConfig* _aidl_return) override;
    ::ndk::ScopedAStatus powerCycle() override;
    ::ndk::ScopedAStatus preDiscover() override;
    ::ndk::ScopedAStatus write(const std::vector<uint8_t>& data, int32_t* _aidl_return) override;
    ::ndk::ScopedAStatus setEnableVerboseLogging(bool enable) override;
    ::ndk::ScopedAStatus isVerboseLoggingEnabled(bool* _aidl_return) override;

    // pn8x's callbacks (the legacy hardware/nfc.h ones), passed on to the AIDL client
    static void eventCallback(uint8_t event, uint8_t status);
    static void dataCallback(uint16_t len, uint8_t* data);

    // the client died: close the HAL as a disable would
    void clientDied();

  private:
    static std::shared_ptr<INfcClientCallback> callback();

    static std::mutex sLock;
    static std::shared_ptr<INfcClientCallback> sCallback;
    std::mutex mOpenClose;
    AIBinder_DeathRecipient* mDeath = nullptr;
    bool mVerbose = false;
};

}  // namespace aidl::android::hardware::nfc
