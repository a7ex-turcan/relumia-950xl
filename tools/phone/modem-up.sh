#!/bin/sh
# The modem (#18), RAM-only in the Linux shell: the MSS (qcom_q6v5_mss with patch 0505) from the
# cityman-modem.dtbo overlay, its EFS served by rmtfs from copies in RAM. After the Lumia 830's
# tools/modem/modem-up.sh.
#
#   sh modem-up.sh up      modules, the overlay, the EFS partitions copied into /tmp/efs (only read),
#                          rmtfs on the copies
#   sh modem-up.sh start   "start" to the modem's remoteproc, its state followed for 30 s, the battery
#                          watched (the modem stopped below 3600 mV); then DATA5_CNTL opened through
#                          the Data Port Mapper (/dev/wwan0qmi0) and the modem put in low power
#   ./qmi-peek -d /dev/wwan0qmi0 dms|nas|uim|online|lowpower   then (tools/modem/qmi-peek.c)
#   sh modem-up.sh look    state, the kernel's lines, rmtfs's log, the QRTR services
#   sh modem-up.sh down    stop the modem, end rmtfs
#
# PC side (tools/push.py): to /tmp/t/rp the modules (dtov qrtr qrtr-smd qmi_helpers mdt_loader
# qcom_pil_info qcom_common qcom_sysmon qcom_q6v5 rmtfs_mem qcom_q6v5_mss wwan rpmsg_wwan_ctrl),
# tools/modem/out/{rmtfs,qmi-peek,qrtr-lookup}, this script; to /lib/firmware/cityman the overlays
# (cityman-symbols.dtbo, cityman-modem.dtbo), mba.b00 (the one segment of Windows'
# qcdsp1v28994.mbn, from file offset 0x1000) and Windows' qcdsp28994.mbn.
#
# The EFS copies hold the phone's own modem data (IMEI and calibration): they stay in RAM on the
# phone, are never pulled to the PC, and the MODEM_FS* partitions are never written.
cd /tmp/t/rp || exit 1
EFS=/tmp/efs

modem_rproc() {
	for r in /sys/class/remoteproc/remoteproc*; do
		case "$(readlink -f $r/device 2>/dev/null)" in *fc880000*) echo $r; return ;; esac
	done
}

vbat() {
	echo $(( $(cat /sys/class/power_supply/battery/voltage_now) / 1000 ))
}

case "$1" in
up)
	L="dtov qrtr qrtr-smd qmi_helpers mdt_loader qcom_pil_info qcom_common qcom_sysmon qcom_q6v5 rmtfs_mem qcom_q6v5_mss wwan rpmsg_wwan_ctrl"
	for m in $L; do
		grep -q "^$(echo $m | tr - _) " /proc/modules || insmod $m.ko || echo "insmod $m failed"
	done
	[ -d /proc/device-tree/__symbols__ ] || echo cityman/cityman-symbols.dtbo > /sys/module/dtov/parameters/apply
	echo cityman/cityman-modem.dtbo > /sys/module/dtov/parameters/apply || exit 1
	echo /reserved-memory/memory@6e80000 > /sys/module/dtov/parameters/populate
	sleep 1
	R=/sys/class/rmtfs/qcom_rmtfs_mem1
	ls /dev/qcom_rmtfs_mem1 > /dev/null 2>&1 || { echo "no /dev/qcom_rmtfs_mem1"; exit 1; }
	echo "rmtfs buffer: phys $(cat $R/phys_addr), size $(cat $R/size)"
	mkdir -p $EFS
	for u in /sys/class/block/mmcblk*p*/uevent; do
		n=$(grep PARTNAME $u | cut -d= -f2)
		case "$n" in
		MODEM_FS1) f=modem_fs1 ;; MODEM_FS2) f=modem_fs2 ;; MODEM_FSG) f=modem_fsg ;; MODEM_FSC) f=modem_fsc ;;
		*) continue ;;
		esac
		[ -s $EFS/$f ] || dd if=/dev/$(basename $(dirname $u)) of=$EFS/$f bs=65536 2> /dev/null
		echo "EFS: $n copied ($(wc -c < $EFS/$f) bytes)"
	done
	pidof rmtfs > /dev/null || { ./rmtfs -o $EFS -v > /tmp/rmtfs.log 2>&1 & }
	sleep 1
	echo "rmtfs pid $(pidof rmtfs)"
	r=$(modem_rproc)
	echo "modem remoteproc: ${r:-none} $(cat $r/state 2>/dev/null)"
	;;
start)
	r=$(modem_rproc)
	[ -n "$r" ] || { echo "no modem remoteproc"; exit 1; }
	echo "battery $(vbat) mV; start at $(cut -d' ' -f1 /proc/uptime) s"
	(echo start > $r/state 2> /tmp/start.err; echo "start returned $? at $(cut -d' ' -f1 /proc/uptime) s: $(cat /tmp/start.err)" > /tmp/start.log) &
	low=9999
	for i in $(seq 1 30); do
		sleep 1
		v=$(vbat); [ "$v" -lt "$low" ] && low=$v
		if [ "$v" -lt 3600 ]; then echo "battery $v mV: stopping"; echo stop > $r/state; break; fi
		s=$(cat $r/state)
		[ "$s" = running ] && [ -s /tmp/start.log ] && break
	done
	cat /tmp/start.log 2>/dev/null
	echo "state $(cat $r/state) after ${i} s; battery now $(vbat) mV, lowest $low mV"
	[ "$(cat $r/state)" = running ] || exit 1
	# This IPA-era modem opens its QMUX control channel only when the Data Port Mapper asks
	# (19 Dec: DATA1-4 only until then); rpmsg_wwan_ctrl makes DATA5_CNTL /dev/wwan0qmi0.
	# The modem comes up in mode 5 ("shutting down", Windows sets the mode): low power, radio off.
	for i in $(seq 1 30); do
		./qrtr-lookup 2>/dev/null | grep -q "Data Port Mapper" && break
		sleep 1
	done
	./qmi-peek dpm DATA5_CNTL
	for i in $(seq 1 10); do [ -e /dev/wwan0qmi0 ] && break; sleep 1; done
	[ -e /dev/wwan0qmi0 ] || { echo "no /dev/wwan0qmi0"; exit 1; }
	./qmi-peek -d /dev/wwan0qmi0 lowpower | tail -1
	;;
look)
	r=$(modem_rproc)
	echo "remoteproc: ${r:-none} $(cat $r/state 2>/dev/null), uptime $(cut -d' ' -f1 /proc/uptime) s"
	dmesg | grep -iE 'q6v5|mss|mba|modem|remoteproc|rmtfs|fc880000|qrtr|wwan' | grep -v dtov | tail -${2:-25}
	echo "--- rmtfs"
	tail -${3:-15} /tmp/rmtfs.log 2>/dev/null
	echo "--- QRTR services"
	[ -x ./qrtr-lookup ] && ./qrtr-lookup 2>&1 | tail -30
	ls /dev/wwan* 2>/dev/null
	;;
down)
	r=$(modem_rproc)
	[ -n "$r" ] && echo stop > $r/state 2>/dev/null
	echo "remoteproc: $(cat $r/state 2>/dev/null)"
	kill $(pidof rmtfs) 2>/dev/null
	;;
*)
	echo "usage: modem-up.sh up|start|look|down"; exit 1 ;;
esac
