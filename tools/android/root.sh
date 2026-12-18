#!/bin/bash
# PC side of build 36's root hook (init.cityman.rc, cityman-root.sh): runs a shell script as root on
# LineageOS without adb root, which takes USB down on this phone (#36). Non-root adb.
#   bash tools/android/root.sh <script.sh>      prints the script's output (and "exit N")
# The script goes to /data/local/tmp/cityman-root.sh, runs in the debug su domain (userdebug) with a
# 120 s limit, and its output comes back from /data/local/tmp/cityman-root.out.
set -u -o pipefail
cd "$(dirname "$0")/../.."
ADB="vendor/platform-tools/adb.exe -s cityman950xl"
export MSYS_NO_PATHCONV=1
S=${1:?script}
sh_() { $ADB shell "$@" 2>&1 | tr -d '\r'; }
$ADB push "$S" /data/local/tmp/cityman-root.sh > /dev/null || exit 1
sh_ 'chmod 0644 /data/local/tmp/cityman-root.sh; setprop debug.cityman.root_state ""; setprop debug.cityman.root 1'
st=""
for _ in $(seq 1 130); do
	st=$(sh_ getprop debug.cityman.root_state)
	case $st in done | refused) break ;; esac
	sleep 1
done
case $st in
done) sh_ cat /data/local/tmp/cityman-root.out ;;
refused) echo "refused: the script must be adb shell's own and writable by nobody else" >&2; exit 1 ;;
*) echo "no answer (state '$st'): build 36+?" >&2; exit 1 ;;
esac
