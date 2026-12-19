#!/system/bin/sh
# Root hook script (tools/android/root.sh, #15): stops the NFC HAL and restores the PN547's clock
# setting (A003 = 0x11, PLL at 19.2 MHz) with /data/local/tmp/pn54xtest setclk. The HAL stays
# stopped: build 39's pn8x writes 0x01 again at every NFC start (docs/log.md, 19 Dec).
setprop ctl.stop vendor.nfc_hal_service
sleep 2
chmod 755 /data/local/tmp/pn54xtest
/data/local/tmp/pn54xtest setclk | sed -n '/NXP_ACT/,$p'
echo "HAL: $(getprop init.svc.vendor.nfc_hal_service)"
