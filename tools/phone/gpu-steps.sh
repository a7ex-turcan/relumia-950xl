# GPU clock check (#9): pin the GPU at each OPP in turn, run gltest, record fps, the VDD_GFX
# set point (PMI8994 S2, read as one register from SID 3's regmap) and the GPU temperature.
# Phone, after display-up + gpu-up: setsid sh /tmp/t/gpu-steps.sh &  ->  /tmp/gpusteps.log
# Env: LEVELS="148000000 ..." (Hz), FRAMES (default 600). Stops when the GPU reaches 90 C.
D=/sys/class/devfreq/fdb00000.gpu
R=/sys/kernel/debug/regmap/0-03/registers
T=$(grep -l gpu-thermal /sys/class/thermal/thermal_zone*/type | head -1 | xargs dirname)
L=/tmp/gpusteps.log
: > $L
for f in ${LEVELS:-148000000 178000000 303000000 388000000 448000000 508000000 628000000}; do
	echo 27000000 > $D/min_freq; echo $f > $D/max_freq; echo $f > $D/min_freq
	t0=$(($(cat $T/temp)/1000))
	(cd /tmp/t; FRAMES=${FRAMES:-600} sh /tmp/t/gpu-up.sh > /tmp/gl-$f.log 2>&1) &
	p=$!
	sleep 2
	v=$(dd if=$R bs=9 skip=$((0x1741)) count=1 2>/dev/null | cut -c7-8)
	cur=$(cat $D/cur_freq)
	wait $p
	t1=$(($(cat $T/temp)/1000))
	fps=$(grep -o '[0-9.]* frames/s' /tmp/gl-$f.log)
	ok=$(grep -o 'DRAWN CORRECTLY\|WRONG' /tmp/gl-$f.log)
	echo "pin $((f/1000000)) MHz cur $((cur/1000000)) S2 0x$v = $((80 + 0x$v * 5)) mV  $fps  $ok  gpu ${t0}->${t1} C" >> $L
	sync
	[ $t1 -ge 90 ] && { echo "stop: hot" >> $L; break; }
done
echo 27000000 > $D/min_freq; echo 628000000 > $D/max_freq
echo done >> $L
