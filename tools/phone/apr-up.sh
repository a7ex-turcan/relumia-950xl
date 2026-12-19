#!/bin/sh
# The ADSP's audio services over APR (#14): ALSA/ASoC and mainline's qdsp6 (q6core, q6afe, q6asm,
# q6adm + routing) as modules, on the apr node of the boot DT (cityman-audio.dtsi). Run after slim-up.sh (or
# adsp-up.sh). PC side: push.py out/day1-efi/modules/{the list below}.ko /tmp/t/rp
cd /tmp/t/rp || exit 1
L="soundcore snd snd-timer snd-pcm snd-compress snd-soc-core snd-q6dsp-common qcom_pdr_msg pdr_interface apr q6core q6afe q6afe-clocks q6afe-dai q6asm q6asm-dai q6adm q6routing"
for pass in 1 2 3 4; do
	for m in $L; do
		[ -f $m.ko ] || continue
		grep -q "^$(echo $m | tr - _) " /proc/modules || insmod $m.ko 2>/dev/null
	done
done
for m in $L; do [ -f $m.ko ] || continue; grep -q "^$(echo $m | tr - _) " /proc/modules || echo "NOT LOADED: $m"; done
sleep 2
echo "APR services:"
for d in /sys/bus/aprbus/devices/*; do [ -e $d/driver ] && echo "  $(basename $d) -> $(basename $(readlink $d/driver))"; done
dmesg | grep -iE "apr|q6|afe|asm|adm|routing|snd" | grep -vE "dtov|Unknown symbol" | tail -15
# one round trip to the core service, if q6_ping.ko is here
[ -f q6_ping.ko ] && { insmod q6_ping.ko 2>/dev/null; dmesg | grep q6_ping | tail -1; }
