#!/system/bin/sh
# SPDX-FileCopyrightText: relumia-950xl contributors
# SPDX-License-Identifier: Apache-2.0
#
# A root command for adb's shell, for bring-up (#12): adb root takes USB down on this phone (#36), so
# init runs this as root in the debug su domain (userdebug builds only; init.cityman.rc):
#   adb push my.sh /data/local/tmp/cityman-root.sh
#   adb shell setprop debug.cityman.root 1
#   adb shell getprop debug.cityman.root_state      running, then done (or refused)
#   adb shell cat /data/local/tmp/cityman-root.out
# It runs the script only when adb's shell (uid 2000) owns it and nobody else can write it, with a
# 120 s limit. A bring-up tool: it goes before this build is anyone's daily phone.
s=/data/local/tmp/cityman-root.sh
o=/data/local/tmp/cityman-root.out
rm -f $o
if [ ! -f $s ] || [ "$(stat -c %u $s)" != 2000 ] || [ -n "$(find $s -perm /022)" ]; then
	setprop debug.cityman.root_state refused
	exit 1
fi
setprop debug.cityman.root_state running
timeout 120 /system/bin/sh $s > $o 2>&1
echo "exit $?" >> $o
chown 2000:2000 $o
chmod 0644 $o
setprop debug.cityman.root_state done
