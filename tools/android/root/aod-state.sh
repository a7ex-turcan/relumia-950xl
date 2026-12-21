#!/system/bin/sh
# The always-on display's panel state, as root (#49):  bash tools/android/root.sh tools/android/root/aod-state.sh
# Prints the panel driver's low-power switch (lpm; drm_hwcomposer writes 1 in DOZE and DOZE_SUSPEND),
# the display state, and the supply state: IBB ENABLE_CTL (0xdc46: 0x40 normal, 0x00 Glance), IBB
# and LAB SPARE_CTL (0xdc60, 0xde60: 0x00 normal, 0x01 Glance) in PMI8994 SID 3, one register line
# each through regmap debugfs (never the whole file; debugfs is mounted only for the reads).
# Read-only. To switch the mode by hand: echo 0|1 > the lpm file, as root (the composer writes it
# again at the next power mode change).
L=/sys/bus/mipi-dsi/devices/fd998000.dsi.0/lpm
D=/sys/kernel/debug
[ -r $L ] || { echo "no $L"; exit 1; }
M=0; [ -d $D/regmap ] || { mount -t debugfs debugfs $D && M=1; }
R=$D/regmap/0-03/registers
echo "lpm $(cat $L)"
dumpsys display | grep -m1 'mState='
if [ -r $R ]; then
	for r in dc46 dc60 de60; do dd if=$R bs=9 skip=$((0x$r)) count=1 2>/dev/null; done
else
	echo "no $R"
fi
[ $M = 1 ] && umount $D
exit 0
