#!/bin/sh
# Does a power key press wake the phone from s2idle? For a tester who presses the key at a
# time of their choosing: suspends again and again (RTC alarm as the fallback wake) and stops
# at the first resume whose wakeup IRQ is the power key's.
#   setsid sh /tmp/t/pwrkey-wake-test.sh [cycles] [seconds] < /dev/null > /dev/null 2>&1 &
# defaults 15 cycles of 40 s. Needs /tmp/t/suspend-test.sh and everything it needs (the PMIC
# watchdog armed with keep_in_suspend=Y, the PC pinging 172.16.43.1 the whole time).
# Log: /tmp/pwrkey-wake.log, one line per cycle.
N=${1:-15}; SEC=${2:-40}
L=/tmp/pwrkey-wake.log
irqn() { grep "$1" /proc/interrupts | awk '{sub(":", "", $1); print $1}'; }
cnt() { grep "$1" /proc/interrupts | awk '{s = 0; for (i = 2; i <= 9; i++) s += $i; print s}'; }
PK=$(irqn pm8941_pwrkey); RTC=$(irqn pm8xxx_rtc_alarm)
echo "== start uptime=$(cut -d' ' -f1 /proc/uptime) cycles=$N sec=$SEC pwrkey_irq=$PK rtc_irq=$RTC" > $L
i=1
while [ $i -le $N ]; do
	p0=$(cnt pm8941_pwrkey)
	sh /tmp/t/suspend-test.sh s2idle $SEC < /dev/null > /dev/null 2>&1
	S=/tmp/susp-s2idle.log
	al=$(sed -n 's/^alarm at \([0-9]*\).*/\1/p' $S)
	rs=$(sed -n 's/^== resumed .* rtc=\([0-9]*\).*/\1/p' $S)
	wi=$(sed -n 's/^wakeup_irq=\([0-9]*\).*/\1/p' $S)
	us=$(grep '^usb:' $S | sed 's/.*after \([0-9]*\)s, alive=\(.\)/\1s alive=\2/')
	p1=$(cnt pm8941_pwrkey)
	early=$((al - rs))
	echo "cycle $i: alarm=$al resumed=$rs (${early}s early) wakeup_irq=$wi pwrkey_irqs+$((p1 - p0)) usb $us" >> $L
	grep -q 'alive=1' $S || { echo "== USB did not come back, stop" >> $L; exit 1; }
	if [ "$wi" = "$PK" ]; then echo "== woken by the power key" >> $L; break; fi
	sleep 3; i=$((i + 1))
done
echo "== done uptime=$(cut -d' ' -f1 /proc/uptime)" >> $L
