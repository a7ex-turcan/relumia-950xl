#!/system/bin/sh
# Root hook script (tools/android/root.sh, #15): the NFC driver, its device node and the HAL, and
# the NFC stack's state. NCI packet logs are off in this build's configs (they would carry tag
# IDs); this prints only the driver's and the services' own lines.
echo "== driver"
grep -E "^pn54x_i2c|^nxp_nci" /proc/modules | cut -d' ' -f1,3
dmesg | grep -E "pn54x|nxp-nci" | tail -5
ls -lZ /dev/pn54x 2>&1
grep pn54x /proc/interrupts | tr -s ' '
echo "== HAL"
ps -A -o PID,USER,NAME | grep -E "nfc" 
getprop init.svc.vendor.nfc_hal_service
echo "== logs"
logcat -d -b main -b system -b crash -s cityman-nfc NxpHal NxpTml NxpFwDnld NxpExtns libnfc_nci NfcService NfcNciAdaptation 2>/dev/null | tail -60
