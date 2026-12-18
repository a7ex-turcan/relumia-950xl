#!/bin/bash
# PC side (#9): a whole-system CPU profile of LineageOS while one fps-bench scenario runs, through
# build 35's root hook (init.cityman.rc, cityman-prof.sh: simpleperf samples every CPU only as root,
# and adb root takes USB down, #36). Non-root adb.
#   bash tools/android/prof.sh <label> <scenario> [seconds]      (scenario: settings drawer shade recents)
# 1. Once per Mesa build: Mesa's library with its symbol table (the WSL build's symbols/, debug info
#    stripped) goes to /data/local/tmp/symfs, as the phone's own copy has none; libhwui and the
#    other platform libraries carry Android's mini debug info, which simpleperf reads by itself.
# 2. The hook samples every CPU for [seconds] (default 20) while fps-bench.sh runs the scenario.
# 3. Reports, on the phone against that symfs, into out/prof/<label>-<time>.txt: the CPU time of each
#    thread, then the hottest functions (self time) of the app's UI thread and of each RenderThread.
set -u -o pipefail
cd "$(dirname "$0")/../.."
ADB="vendor/platform-tools/adb.exe -s cityman950xl"
export MSYS_NO_PATHCONV=1
LABEL=${1:?label}
SCEN=${2:?scenario}
SECS=${3:-20}
sh_() { $ADB shell "$@" 2>&1 | tr -d '\r'; }
mkdir -p out/prof
OUT=out/prof/$LABEL-$(date +%m%d-%H%M%S).txt
case $SCEN in
settings) PKG=com.android.settings ;;
drawer | recents) PKG=com.android.launcher3 ;;
shade) PKG=com.android.systemui ;;
*) echo "unknown scenario $SCEN" >&2; exit 1 ;;
esac

# 1. Mesa's symbol table, when the phone's copy is not from the same build (the build id)
SYM=/data/local/tmp/symfs/vendor/lib64/libgallium_dri.so
WSL_SYM=/home/builder/cityman-24.0/out/target/product/cityman/symbols/vendor/lib64/libgallium_dri.so
want=$(wsl.exe -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/android/prof-sym.sh id "$WSL_SYM" 2>/dev/null | tr -d '\r' | tail -1)
have=$(sh_ "cat $SYM.buildid 2>/dev/null")
if [ -n "$want" ] && [ "$want" != "$have" ]; then
	echo "pushing Mesa's symbol table (build id $want)"
	wsl.exe -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/android/prof-sym.sh strip "$WSL_SYM" /mnt/d/Projects/relumia-950xl/out/prof/libgallium_dri.so | grep -v bogus
	sh_ "mkdir -p ${SYM%/*}"
	$ADB push out/prof/libgallium_dri.so "$SYM" >/dev/null && sh_ "echo $want > $SYM.buildid"
	rm -f out/prof/libgallium_dri.so
fi

# 2. record while the scenario runs
sh_ 'input keyevent KEYCODE_HOME'; sleep 1
sh_ "setprop debug.cityman.prof_s $SECS; setprop debug.cityman.prof 1"
for _ in $(seq 1 20); do [ "$(sh_ getprop debug.cityman.prof_state)" = recording ] && break; sleep 0.5; done
[ "$(sh_ getprop debug.cityman.prof_state)" = recording ] || { echo "the hook did not start (build 35+?)" >&2; exit 1; }
t0=$(date +%s)
bash tools/android/fps-bench.sh "prof-$LABEL" "$SCEN" > "$OUT.bench" 2>&1
for _ in $(seq 1 $((SECS + 60))); do [ "$(sh_ getprop debug.cityman.prof_state)" = done ] && break; sleep 1; done
echo "scenario took $(($(date +%s) - t0)) s of the ${SECS} s recording"

# 3. reports on the phone
pid=$(sh_ "pidof $PKG" | cut -d' ' -f1)
rts=$(sh_ "ps -T -p $pid -o TID,CMD" | awk '$2 == "RenderThread" { printf "%s%s", s, $1; s = "," }')
D=/data/local/tmp/cityman-prof
R="/system/bin/simpleperf report -i $D.data --symfs /data/local/tmp/symfs"
{
	echo "# prof $LABEL $SCEN ${SECS}s $(date '+%Y-%m-%d %H:%M:%S'); $PKG pid $pid, RenderThread $rts"
	sh_ "cat $D.log" | tail -3
	echo "== CPU time by thread (every CPU, ${SECS} s)"
	sh_ "$R --sort comm,pid,tid --percent-limit 0.5" | sed -n '/^Overhead/,$p'
	echo "== $PKG's UI thread ($pid), by function (self)"
	sh_ "$R --tids $pid --sort dso,symbol --percent-limit 0.4" | sed -n '/^Overhead/,$p' | head -60
	echo "== its RenderThread ($rts), by function (self)"
	sh_ "$R --tids $rts --sort dso,symbol --percent-limit 0.4" | sed -n '/^Overhead/,$p' | head -60
	echo "== its RenderThread, by library"
	sh_ "$R --tids $rts --sort dso --percent-limit 0.5" | sed -n '/^Overhead/,$p'
	echo "== the bench"
	grep -E "fps while|50th|90th|median  " "$OUT.bench"
} > "$OUT"
rm -f "$OUT.bench"
echo "-> $OUT"
