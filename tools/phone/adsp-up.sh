#!/bin/sh
# Boot the ADSP (#14) in the Linux shell, RAM-only: the remoteproc and QRTR modules, then the DT
# overlays through dtov (tools/linux/dtso/cityman-adsp.dtso), TrustZone's crypto clock (RPM CE1 at
# 85.71 MHz, as downstream holds it while TZ checks the image), then qcom_q6v5_pas, which boots
# Windows' qcadsp8994.mbn unmodified. Needs a kernel with CONFIG_OF_OVERLAY (#102+).
# PC side first:
#   push.py out/day1-efi/modules/{dtov,qrtr,qrtr-smd,qmi_helpers,mdt_loader,qcom_pil_info,
#           qcom_common,qcom_sysmon,qcom_q6v5,qcom_q6v5_pas}.ko out/qrtr-lookup /tmp/t/rp
#   push.py out/day1-efi/dtbo/cityman-{symbols,adsp}.dtbo dumps/w10m/firmware/qcadsp8994.mbn \
#           /lib/firmware/cityman
# A reboot forgets all of it.
die() { echo "!! $*"; exit 1; }
cd /tmp/t/rp || die "no /tmp/t/rp"
[ -f /lib/firmware/cityman/qcadsp8994.mbn ] || die "no /lib/firmware/cityman/qcadsp8994.mbn"
grep -q '^qcom_q6v5_pas ' /proc/modules && die "qcom_q6v5_pas is loaded already"
for pass in 1 2 3; do
	for m in qrtr qmi_helpers qrtr-smd mdt_loader qcom_pil_info qcom_common qcom_sysmon qcom_q6v5 dtov; do
		grep -q "^$(echo $m | tr - _) " /proc/modules || insmod $m.ko 2>/dev/null
	done
done
grep -q '^dtov ' /proc/modules || die "dtov did not load (CONFIG_OF_OVERLAY?)"
P=/sys/module/dtov/parameters
[ -d /proc/device-tree/__symbols__ ] || echo cityman/cityman-symbols.dtbo > $P/apply || die "symbols overlay"
[ -d /proc/device-tree/soc@0/remoteproc@fe200000 ] || echo cityman/cityman-adsp.dtbo > $P/apply || die "ADSP overlay"
echo 85710000 > $P/clk_rate
echo /cityman-ce1-vote > $P/clk_on || die "CE1 vote"
# PAS_ARGS: module parameters for a test build of qcom_q6v5_pas (empty for the kernel's own module)
insmod qcom_q6v5_pas.ko ${PAS_ARGS:-} || die "qcom_q6v5_pas"
i=0
while [ "$(cat /sys/class/remoteproc/remoteproc0/state 2>/dev/null)" != running ] && [ $i -lt 20 ]; do
	sleep 1; i=$((i + 1))
done
echo "ADSP: $(cat /sys/class/remoteproc/remoteproc0/state 2>/dev/null)"
sleep 2
echo "SMD channels: $(ls /sys/bus/rpmsg/devices | grep '^remoteproc0:' | sed 's/^remoteproc0:smd-edge\.//; s/\.-1\.-1$//; s/\.0\.0$//' | tr '\n' ' ')"
[ -x qrtr-lookup ] && ./qrtr-lookup 3
