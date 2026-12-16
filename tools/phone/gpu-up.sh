#!/bin/sh
# Power the Adreno 430 up and try it (#9), BusyBox sh. Run after display-up.sh (msm loads the
# GPU with the display; it powers it up only once the microcode can be found).
# Needs /tmp/t/fw/qcom/a420_{pm4,pfp}.fw (linux-firmware; the A430 runs the A420 microcode),
# and for the GL tests the Alpine+Mesa chroot in /tmp/alp (tools/gpu-up.sh unpacks it).
# Env: FRAMES=n for gltest (default 120), NOGL=1 to stop after the power-up.
FW=/tmp/t/fw; R=/tmp/alp
temps() { for z in /sys/class/thermal/thermal_zone*; do printf '%s=%s ' "$(cat $z/type)" "$(( $(cat $z/temp) / 1000 ))"; done; echo; }
grep -q '^msm ' /proc/modules || { echo "msm not loaded: run display-up.sh first"; exit 1; }
# Nothing votes VDD_GFX (PMI8994 S2, the RPM's) yet: vote nominal corner by hand. Corner and
# enable votes only: an RPM voltage request for S2 resets the phone (docs/log.md, 16 Dec).
[ -f /tmp/t/mod/rpm_probe.ko ] && insmod /tmp/t/mod/rpm_probe.ko s2_corn=4 s2_en=1 2>/dev/null
[ -f $FW/qcom/a420_pm4.fw ] || { echo "no $FW/qcom/a420_pm4.fw"; exit 1; }
echo -n $FW > /sys/module/firmware_class/parameters/path
ls /dev/dri/
N=$(ls /dev/dri/ | grep render | head -1)
[ -n "$N" ] || { echo "no render node: the GPU did not bind"; dmesg | grep -iE 'adreno|a4xx|gpu|ocmem' | tail; exit 1; }
echo "--- temps before: $(temps)"
# msm loads the GPU at the first open of a DRM file after the microcode is there
exec 3</dev/dri/$N; exec 3<&-
sleep 1
echo "--- kernel"
dmesg | grep -iE 'adreno|a4xx|a3xx|gpu|ocmem|gdsc|vdd_gfx|firmware|a420' | tail -20
cat /sys/kernel/debug/regulator/regulator_summary 2>/dev/null | grep -E 'vdd_gfx|^ *s2 '
grep -E 'oxili|gfx3d|ocmem' /sys/kernel/debug/clk/clk_summary | cut -c1-90
grep -A1 oxili /sys/kernel/debug/pm_genpd/pm_genpd_summary | head -4
[ "$NOGL" = 1 ] && exit 0
[ -x $R/usr/bin/eglinfo ] || { echo "no chroot in $R"; exit 0; }
mounted() { grep -q " $1 " /proc/mounts; }
mounted $R/dev || mount -o bind /dev $R/dev
mounted $R/proc || mount -t proc proc $R/proc
mounted $R/sys || mount -t sysfs sysfs $R/sys
run() { chroot $R /usr/bin/env -i PATH=/usr/bin:/bin HOME=/root EGL_PLATFORM=surfaceless "$@"; }
echo "--- eglinfo (surfaceless)"
run /usr/bin/eglinfo -B -p surfaceless 2>&1 | grep -iE 'renderer|version|vendor|error|fail' | head -8
echo "--- gltest on the GPU"
run /usr/local/bin/gltest ${FRAMES:-120} 2>&1 | tail -6
echo "--- temps after: $(temps)"
dmesg | grep -iE 'adreno|a4xx|gpu|hang|fault|recover' | tail -5
