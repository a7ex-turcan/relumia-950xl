#!/system/bin/sh
# Root hook script (tools/android/root.sh, #15): restarts NXP's NFC HAL and the NFC service with
# pn8x's debug logs on and prints their start-up. Run it with no tag or card near the phone: NCI
# traffic is logged in full while it runs, and a tag's would carry its ID. Logs are turned back
# down at the end.
logcat -c
setprop nfc.nxp_log_level_global 3
setprop nfc.nxp_log_level_hal 3
setprop nfc.nxp_log_level_tml 3
setprop nfc.nxp_log_level_nci 3
hal=$(pidof android.hardware.nfc-service.cityman)
echo "HAL pid $hal, NFC service pid $(pidof com.android.nfc)"
kill $hal
sleep 2
kill $(pidof com.android.nfc)
sleep ${1:-30}
echo "HAL pid now $(pidof android.hardware.nfc-service.cityman), NFC service $(pidof com.android.nfc)"
dumpsys nfc 2>/dev/null | grep -m1 "mState="
logcat -d -b main -b system -b crash -s cityman-nfc NxpHal NxpTml NxpNciX NxpNciR NxpFwDnld NxpExtns NxpNfcHal libnfc_nci NfcService NfcNciAdaptation AndroidRuntime DEBUG 2>/dev/null | grep -v "Error in I2C Read" | head -${2:-400}
for p in global hal tml nci; do setprop nfc.nxp_log_level_$p 1; done
