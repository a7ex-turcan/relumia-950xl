#!/system/bin/sh
# Watch for an NFC tag or card for $1 seconds (default 90) and say what the stack saw: activations,
# technologies, protocols, NDEF and the dispatch result. A card's UID must never leave the phone,
# so every run of 4+ hex bytes (with or without separators) and every long hex string is masked
# before printing, and the lines kept are only the stack's event and technology lines.
# Needs the screen on and unlocked (Android polls only then). Run as root (tools/android/root.sh).
T=${1:-90}
mask() {
	sed -E -e 's/([0-9A-Fa-f]{2}[:. -]){3,}[0-9A-Fa-f]{2}([^0-9A-Za-z]|$)/<id>\2/g' \
		-e 's/(0x)?[0-9A-Fa-f]{8,}/<hex>/g' \
		-e 's/(uid|UID|nfcid[0-9]?|NFCID[0-9]?|id|Id|ID)[=: ]+[^ ,]+/\1=<masked>/g'
}
echo "watching ${T} s from $(date +%T)"
timeout $T logcat -v time -T 1 -b main,system,events 2>/dev/null |
	grep -E "NfcService|NfcDispatcher|NfcTag|libnfc_nci|NxpTml|NxpHal|nfc_nci" |
	grep -iE "activat|deactivat|tech|protocol|ndef|dispatch|no supported|tag (lost|removed|discovered)|presence|NFA_.*_EVT|error|fail|timeout" |
	grep -viE "nci_(rsp|cmd|ntf) .* [0-9a-f]{2} [0-9a-f]{2} [0-9a-f]{2} [0-9a-f]{2}" |
	mask | cut -c1-180 | head -60
echo "done $(date +%T)"
