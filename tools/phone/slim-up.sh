#!/bin/sh
# The SLIMbus to the WCD9330 (#14) in the Linux shell, RAM-only: the controller in register access
# mode (patch 0400) and the test driver slim_id on the codec's two devices, then the ADSP
# (adsp-up.sh). The controller is loaded first so the ADSP's "lpass" power-up starts the bus; the
# SLIMbus QMI service appearing starts it too. Expect in dmesg:
#   "no BAM pipes", "SLIM SAT: Rcvd master capability", "SLIM controller Registered (register
#   access mode)", slim_id "status up, logical address 0x..", "chip ID ..".
# PC side first: adsp-up.sh's pushes, plus
#   push.py out/day1-efi/modules/{slimbus,slim-qcom-ngd-ctrl,slim_id,pdr_interface,qcom_pdr_msg}.ko
#           tools/phone/slim-up.sh /tmp/t/rp
#   push.py out/day1-efi/dtbo/cityman-slimbus.dtbo /lib/firmware/cityman
# Never touch the SLIMbus BAM (0xfe104000): TrustZone resets the phone.
die() { echo "!! $*"; exit 1; }
cd /tmp/t/rp || die "no /tmp/t/rp"
grep -q '^qcom_q6v5_pas ' /proc/modules && die "the ADSP is up already: reboot, then this first"
for pass in 1 2 3; do
	for m in qrtr qmi_helpers qrtr-smd mdt_loader qcom_pil_info qcom_common qcom_sysmon qcom_q6v5 dtov \
		 qcom_pdr_msg pdr_interface slimbus; do
		grep -q "^$(echo $m | tr - _) " /proc/modules || insmod $m.ko 2>/dev/null
	done
done
grep -q '^slimbus ' /proc/modules || die "slimbus did not load"
P=/sys/module/dtov/parameters
[ -d /proc/device-tree/__symbols__ ] || echo cityman/cityman-symbols.dtbo > $P/apply || die "symbols overlay"
[ -d /proc/device-tree/soc@0/remoteproc@fe200000 ] || echo cityman/cityman-adsp.dtbo > $P/apply || die "ADSP overlay"
[ -d /proc/device-tree/soc@0/slim@fe12f000 ] || echo cityman/cityman-slimbus.dtbo > $P/apply || die "SLIMbus overlay"
insmod slim_id.ko || die "slim_id"
insmod slim-qcom-ngd-ctrl.ko || die "slim-qcom-ngd-ctrl"
sleep 1
sh ./adsp-up.sh
sleep 3
echo "SLIMbus devices: $(ls /sys/bus/slimbus/devices 2>/dev/null | tr '\n' ' ')"
dmesg | grep -iE "slim|ngd" | tail -20
