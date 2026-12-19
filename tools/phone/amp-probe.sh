#!/bin/sh
# Find which LPASS MI2S port clocks the loudspeaker amplifier (TAS2553, I2C2 0x40), silently (#14).
#
# The amp is set up as Windows' ACPI HPAM method does (PLL from BCLK, I2S slave, 48 kHz, 32 clocks
# per frame), but muted, with the modulator input muted and class-D, boost and gain off: only its
# PLL runs. Its PLL_OUT_OF_LOCK status bit (reg 0x00 bit 5, latched, cleared by a write) then says
# whether a bit clock reaches it. For each candidate port the script muxes only the port's SCK and
# WS pins to MI2S (data pins stay GPIO inputs, so nothing drives against the amp's DOUT), starts the
# port's clocks through the ADSP (kmod/mi2s_clk), samples the SoC's SCK/WS pins, reads the amp's
# status, stops the port and puts the pins back. Then the amp goes back to shutdown, its enable low.
#
# Needs: the ADSP (adsp-up.sh), cityman-sound.dtbo applied and i2c_qup rebound (I2C2's internal
# pull-ups), apr-up.sh (q6afe), mi2s_clk.ko in /tmp/t/rp; no sound card loaded.
# Pins (ACPI PEP, AUDD components, data pin first): PRI 67 / 65 66, QUAT 62 in 60 / 58 59,
# SEC 82 in 81 / 79 80. The ports that do not lock are the controls.
B=$(for c in /sys/class/gpio/gpiochip*; do readlink -f $c/device | grep -q 'pmic@0:gpio@c000' && cat $c/base; done)
EN=$((B + 11))		# PM8994 GPIO12, the amp's enable
BUS=$(for a in /sys/bus/i2c/devices/i2c-*; do readlink $a/of_node | grep -q '@f9924000$' && basename $a | cut -d- -f2; done)
TLMM=0xfd510000
cfg() { echo $((TLMM + 0x1000 + 0x10 * $1)); }
io() { echo $((TLMM + 0x1004 + 0x10 * $1)); }
w() { i2cset -y $BUS 0x40 $1 $2; }
r() { i2cget -y $BUS 0x40 $1; }

# toggles of a pin's input level over 200 reads (a running clock shows both levels)
toggles() {
	a=$(io $1); n=0; last=x
	for i in $(seq 1 200); do v=$(( $(devmem $a 32) & 1 )); [ "$v" != "$last" ] && n=$((n + 1)); last=$v; done
	echo $((n - 1))
}

[ -d /sys/class/gpio/gpio$EN ] || echo $EN > /sys/class/gpio/export
echo out > /sys/class/gpio/gpio$EN/direction
echo 1 > /sys/class/gpio/gpio$EN/value
sleep 0.1
echo "amp on bus $BUS, enable gpio $EN; id 0x16=$(r 0x16) cfg1=$(r 0x01)"

w 0x01 0x12	# PLL from BCLK, software shutdown
w 0x03 0x45	# digital in, I/V out as I2S, modulator input muted, 48 kHz
w 0x05 0x00	# I2S slave, 32 clocks per frame, 16 bit
w 0x07 0xc1
w 0x08 0x20	# PLL J as Windows
w 0x12 0x00	# PGA gain 0
w 0x02 0x08	# PLL only (class-D, boost, limiter, I/V sense off; bit 0 must be 0)
w 0x01 0x14	# PLL from BCLK, muted, active
sleep 0.05
w 0x00 0x00
sleep 0.05
echo "no clocks: status=$(r 0x00) (bit 5 = PLL out of lock)"

for p in "PRI 16 65 66" "QUAT 22 58 59" "SEC 18 79 80"; do
	set -- $p
	o1=$(devmem $(cfg $3) 32); o2=$(devmem $(cfg $4) 32)
	devmem $(cfg $3) 32 0x4; devmem $(cfg $4) 32 0x4	# function 1 (MI2S), 2 mA, no pull
	if insmod /tmp/t/rp/mi2s_clk.ko port=$2 2>/dev/null; then
		sleep 0.1
		t1=$(toggles $3); t2=$(toggles $4)
		w 0x00 0x00; sleep 0.05; s=$(r 0x00)
		rmmod mi2s_clk
	else
		t1=-; t2=-; s="(port did not start: $(dmesg | grep mi2s_clk | tail -1))"
	fi
	devmem $(cfg $3) 32 $o1; devmem $(cfg $4) 32 $o2
	echo "$1 (port $2): SCK gpio$3 toggles=$t1 WS gpio$4 toggles=$t2 amp status=$s"
done

w 0x01 0x12	# software shutdown
w 0x02 0xee
echo 0 > /sys/class/gpio/gpio$EN/value
echo in > /sys/class/gpio/gpio$EN/direction
echo AMP_PROBE_DONE
