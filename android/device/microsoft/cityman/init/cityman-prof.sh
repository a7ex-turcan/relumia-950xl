#!/system/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# A whole-system CPU profile, started from adb's shell (#9). simpleperf samples every CPU only as
# root, and adb root takes USB down on this phone (#36), so init runs this as root in the debug su
# domain (userdebug builds only; init.cityman.rc):
#   adb shell 'setprop debug.cityman.prof_s 10; setprop debug.cityman.prof 1'   then drive the UI
#   adb shell getprop debug.cityman.prof_state    recording, reporting, done
# It samples every CPU (cpu-clock, 1000 Hz, frame-pointer call graphs) for debug.cityman.prof_s
# seconds (default 10, at most 60) into /data/local/tmp/cityman-prof.data, and writes the share of each
# thread and each RenderThread's hottest functions to cityman-prof.txt. For Mesa's static functions,
# pull the .data and report it on the PC against the build's unstripped symbols (--symfs).
s=$(getprop debug.cityman.prof_s)
case $s in '' | *[!0-9]*) s=10 ;; esac
[ "$s" -gt 60 ] && s=60
d=/data/local/tmp/cityman-prof
rm -f $d.data $d.txt $d.log
setprop debug.cityman.prof_state recording
/system/bin/simpleperf record -a -e cpu-clock -f 1000 --call-graph fp --duration "$s" -o $d.data > $d.log 2>&1
setprop debug.cityman.prof_state reporting
{
	echo "== by thread"
	/system/bin/simpleperf report -i $d.data --sort comm,pid,tid --percent-limit 0.5
	echo "== RenderThread, by library and function"
	/system/bin/simpleperf report -i $d.data --comms RenderThread --sort dso,symbol --percent-limit 0.3
} > $d.txt 2>&1
chmod 0644 $d.data $d.txt $d.log
setprop debug.cityman.prof_state done
