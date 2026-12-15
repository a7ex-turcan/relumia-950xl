#!/bin/sh
# Passive hardware audit for the Lumia 950 XL under RAM-only mainline Linux (issue #7).
#
# Strictly read-only: it reads sysfs, procfs and debugfs, and reads PMIC ID registers
# (REVISION1-4 / TYPE / SUBTYPE at offsets 0x00-0x05 of every SPMI peripheral) through
# the regmap debugfs. It writes nothing to any device and makes no I2C transfers
# (bus probing is a separate, explicit step: tools/phone/i2c-id.sh).
#
# Usage on the phone:  sh /tmp/audit.sh [outdir ["section ..."]]   (default /tmp/audit, all sections)
# Unit identifiers (eMMC/SD CID and serial, MACs) are deliberately not collected.

OUT=${1:-/tmp/audit}
mkdir -p "$OUT"
D=/sys/kernel/debug
[ -d $D/regmap ] || mount -t debugfs debugfs $D 2>/dev/null

sec() { echo "### $*"; }
# Sections run in order; pass names to run a subset: sh audit.sh /tmp/audit system probe ...
SECTIONS=${2:-"system probe i2c spmi regulators clk gpio irq classes dmesg"}
want() { case " $SECTIONS " in *" $1 "*) echo "== $1 $(cut -d' ' -f1 /proc/uptime)" > /dev/kmsg; return 0 ;; esac; return 1; }

# --- system
want system && {
    sec uname; uname -a
    sec cmdline; cat /proc/cmdline
    sec uptime; cat /proc/uptime
    sec cpus; cat /sys/devices/system/cpu/online
    grep -E '^(processor|CPU part|CPU revision)' /proc/cpuinfo | paste - - -
    sec cpufreq; ls /sys/devices/system/cpu/cpufreq 2>&1
    sec cpuidle; cat /sys/devices/system/cpu/cpuidle/current_driver 2>&1
    sec meminfo; head -5 /proc/meminfo
    sec model; cat /sys/firmware/devicetree/base/model; echo
    sec compatible; tr '\0' ' ' < /sys/firmware/devicetree/base/compatible; echo
    sec thermal
    for z in /sys/class/thermal/thermal_zone*; do
        [ -d "$z" ] && echo "$(basename $z) $(cat $z/type 2>/dev/null) $(cat $z/temp 2>&1)"
    done
    sec watchdog
    for w in /sys/class/watchdog/*; do
        [ -d "$w" ] && echo "$(basename $w) identity=$(cat $w/identity 2>/dev/null) state=$(cat $w/state 2>/dev/null) timeout=$(cat $w/timeout 2>/dev/null)"
    done
    sec power_supply; ls /sys/class/power_supply 2>&1
} > $OUT/00-system.txt 2>&1

# --- probe status: every platform/amba device and the driver bound to it
want probe && {
    sec devices_deferred; cat $D/devices_deferred 2>&1
    for bus in platform amba spmi i2c spi; do
        sec "bus $bus"
        for dev in /sys/bus/$bus/devices/*; do
            [ -e "$dev" ] || continue
            drv=-; [ -L "$dev/driver" ] && drv=$(basename "$(readlink "$dev/driver")")
            comp=$(tr '\0' ' ' < "$dev/of_node/compatible" 2>/dev/null)
            echo "$(basename "$dev") drv=$drv [$comp]"
        done
    done
} > $OUT/01-probe.txt 2>&1

# --- I2C adapters and DT-instantiated clients (no transfers)
want i2c && {
    for a in /sys/class/i2c-adapter/i2c-*; do
        n=$(basename $a)
        of=$(readlink $a/of_node 2>/dev/null | sed 's#.*/devicetree/base##')
        echo "$n name=$(cat $a/name) of=$of"
        for c in /sys/bus/i2c/devices/${n#i2c-}-*; do
            [ -e "$c" ] || continue
            drv=-; [ -L "$c/driver" ] && drv=$(basename "$(readlink "$c/driver")")
            echo "  $(basename $c) name=$(cat $c/name) drv=$drv"
        done
    done
} > $OUT/02-i2c.txt 2>&1

# --- SPMI: every PMIC peripheral's ID registers via regmap debugfs (9 bytes/line)
want spmi && {
    for rm in $D/regmap/*; do
        [ -r "$rm/registers" ] || continue
        case "$(basename $rm)" in *-0[0-9a-f]|*-0[0-9a-f]-*) ;; *) continue ;; esac
        name=$(cat $rm/name 2>/dev/null)
        echo "== regmap $(basename $rm) ($name)"
        p=1  # never 0x00: reading SID 0 peripheral 0x00 resets the phone (Live 15 Dec)
        while [ $p -lt 256 ]; do
            v=$(dd if=$rm/registers bs=9 skip=$((p * 256)) count=6 2>/dev/null | cut -d' ' -f2 | tr '\n' ' ')
            set -- $v
            if [ -n "$5" ] && [ "$5" != "00" ] && [ "$5" != "ff" ] && [ "$5" != "XX" ]; then
                printf '  0x%02x00 rev=%s.%s.%s.%s type=%s subtype=%s\n' $p "$1" "$2" "$3" "$4" "$5" "$6"
            fi
            p=$((p + 1))
        done
    done
} > $OUT/03-spmi.txt 2>&1

# --- regulators, clocks, GPIOs/pinctrl, interrupts
want regulators && {
    sec regulator_summary; cat $D/regulator/regulator_summary 2>&1
    sec regulators
    for r in /sys/class/regulator/regulator.*; do
        echo "$(basename $r) $(cat $r/name 2>/dev/null) state=$(cat $r/state 2>/dev/null) uV=$(cat $r/microvolts 2>/dev/null) users=$(cat $r/num_users 2>/dev/null)"
    done
} > $OUT/04-regulators.txt 2>&1
want clk && cat $D/clk/clk_summary > $OUT/05-clk.txt 2>&1
want gpio && {
    sec gpio; cat $D/gpio
    for p in $D/pinctrl/*; do
        [ -d "$p" ] || continue
        sec "pinctrl $(basename $p)"
        cat $p/pinmux-pins 2>&1 | grep -v 'UNCLAIMED'
    done
} > $OUT/06-gpio.txt 2>&1
want irq && cat /proc/interrupts > $OUT/07-irq.txt 2>&1

# --- input, storage, USB, misc classes
want classes && {
    sec input; cat /proc/bus/input/devices
    sec partitions; cat /proc/partitions
    for m in /sys/bus/mmc/devices/*; do
        [ -e "$m" ] || continue
        sec "mmc $(basename $m)"
        for f in type name manfid oemid date rev hwrev fwrev preferred_erase_size; do
            [ -r $m/$f ] && echo "$f=$(cat $m/$f)"
        done
    done
    for h in $D/mmc*; do [ -r $h/ios ] && { sec "$(basename $h) ios"; cat $h/ios; }; done
    sec udc; ls /sys/class/udc 2>&1
    for u in /sys/class/udc/*; do [ -d "$u" ] && echo "$(basename $u) speed=$(cat $u/current_speed) state=$(cat $u/state)"; done
    for cls in backlight leds extcon typec usb_role phy rtc hwmon iio drm graphics sound remoteproc rfkill net misc; do
        sec "class $cls"; ls /sys/class/$cls 2>&1 | tr '\n' ' '; echo
    done
    sec remoteproc
    for r in /sys/class/remoteproc/*; do [ -d "$r" ] && echo "$(basename $r) $(cat $r/name) $(cat $r/state)"; done
} > $OUT/08-classes.txt 2>&1

# --- kernel log: full, plus problems only
want dmesg && {
dmesg > $OUT/09-dmesg.txt 2>&1
grep -iE 'fail|error|err |unable|timeout|defer|not found|missing|invalid|bad |warn|probe of' $OUT/09-dmesg.txt \
    | grep -v 'tx channel not available' > $OUT/10-dmesg-problems.txt
echo "tx channel not available x$(grep -c 'tx channel not available' $OUT/09-dmesg.txt)" >> $OUT/10-dmesg-problems.txt
zcat /proc/config.gz > $OUT/11-config.txt 2>/dev/null
}

ls -l $OUT
echo AUDIT_DONE
