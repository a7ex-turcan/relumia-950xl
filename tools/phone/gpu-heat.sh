# GPU heat check (#9): a long gltest under msm's devfreq (simple_ondemand + gpu-thermal's
# throttle). Logs the GPU clock, VDD_GFX set point and temperatures every second.
# Phone, after display-up + gpu-up: FRAMES=70000 setsid sh /tmp/t/gpu-heat.sh &  ->  /tmp/gpuheat.log
# Stops gltest if the GPU reaches 95 C.
D=/sys/class/devfreq/fdb00000.gpu
R=/sys/kernel/debug/regmap/0-03/registers
z() { for t in /sys/class/thermal/thermal_zone*; do [ "$(cat $t/type)" = "$1" ] && echo $(($(cat $t/temp)/1000)); done; }
L=/tmp/gpuheat.log
: > $L
(cd /tmp/t; FRAMES=${FRAMES:-30000} sh /tmp/t/gpu-up.sh > /tmp/gl-heat.log 2>&1) &
p=$!
s=0
while kill -0 $p 2>/dev/null; do
	v=$(dd if=$R bs=9 skip=$((0x1741)) count=1 2>/dev/null | cut -c7-8)
	g=$(z gpu-thermal); m=$(z mem-thermal)
	echo "t=$s cur $(($(cat $D/cur_freq)/1000000)) MHz S2 $((80 + 0x$v * 5)) mV gpu $g C mem $m C cpu4 $(z cpu4-thermal) C" >> $L
	sync
	[ "$g" -ge 95 ] && { echo "stop: gpu $g C" >> $L; kill $p; break; }
	s=$((s + 1)); sleep 1
done
wait $p 2>/dev/null
grep -E 'frames/s|DRAWN|WRONG' /tmp/gl-heat.log >> $L
echo "trans: $(cat $D/trans_stat 2>/dev/null | tail -1)" >> $L
echo done >> $L
