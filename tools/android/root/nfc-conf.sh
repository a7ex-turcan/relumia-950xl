#!/system/bin/sh
# Root hook script (tools/android/root.sh, #15): stops the NFC HAL, reads the PN547's clock and
# NXP settings with /data/local/tmp/pn54xtest (tools/phone/pn54xtest.c) and starts the HAL again.
setprop ctl.stop vendor.nfc_hal_service
sleep 2
chmod 755 /data/local/tmp/pn54xtest
/data/local/tmp/pn54xtest conf | sed -n '/NXP_ACT/,$p'
setprop ctl.start vendor.nfc_hal_service
