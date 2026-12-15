#!/bin/sh
# Identify the I2C peripherals on the Lumia 950 XL from RAM-only Linux, read-only (issue #7).
#
# Reads only ID/status registers (a register-pointer write followed by a read, no register
# contents are written), then scans each bus with i2cdetect -r (SMBus receive-byte, not
# quick-write). Addresses with a driver bound show as UU and are not touched.
# Bus numbers are looked up by controller address, not assumed.
#
# Usage on the phone: sh i2c-id.sh
bus() { for a in /sys/bus/i2c/devices/i2c-*; do readlink "$a/of_node" 2>/dev/null | grep -q "@$1\$" && { basename "$a" | cut -d- -f2; return; }; done; echo none; }
I1=$(bus f9923000); I2=$(bus f9924000); I6=$(bus f9928000); I7=$(bus f9963000); IC11=$(bus f9967000)
echo "buses: I2C1=$I1 I2C2=$I2 I2C6=$I6 I2C7=$I7 IC11=$IC11"
g() { printf '%s ' "$(i2cget -y "$1" "$2" "$3" 2>&1 | tr '\n' ' ')"; }   # bus addr reg
r() { i2cget -y "$1" "$2" 2>&1 | tr '\n' ' '; }                       # receive byte

echo "== I2C1 0x4b Synaptics RMI4 (PDT top: 0xee=func, 0xe9-0xed=query/cmd/ctrl/data base)"
echo "  page(0xff)=$(g $I1 0x4b 0xff) pdt[e9..ef]=$(for x in e9 ea eb ec ed ee ef; do g $I1 0x4b 0x$x; done)"
echo "== I2C2 0x40 TI TAS255x amp (0x00 status, 0x12-0x13 version/ID area)"
echo "  $(for x in 00 01 12 13; do echo -n "$x:$(g $I2 0x40 0x$x)"; done)"
echo "== I2C6 0x28 NXP PN547 NFC (needs VEN; receive-byte probe only)"
echo "  $(r $I6 0x28)"
echo "== I2C7 0x2c ADI AD7147 cap-touch (16-bit reg 0x017 DEVICE_ID, expect 0x147x)"
echo "  $(i2ctransfer -y $I7 w2@0x2c 0x00 0x17 r2 2>&1)"
echo "== I2C7 0x39 Avago APDS-9930 prox/ALS (ID reg 0x12 with cmd bit = 0x92; 0x39 = APDS-9930)"
echo "  id=$(g $I7 0x39 0x92) enable=$(g $I7 0x39 0x80)"
echo "== IC11 0x11 SiLabs Si4705 FM (receive-byte = status, needs power-up)"
echo "  $(r $IC11 0x11)"
echo "== IC11 0x6c FAN53526 LPDDR 1.1 V buck (0x00 VSEL0, 0x01 VSEL1, 0x02 CONTROL, 0x03 ID1, 0x04 ID2, 0x05 MONITOR)"
echo "  $(for x in 00 01 02 03 04 05; do echo -n "$x:$(g $IC11 0x6c 0x$x)"; done)"
echo "== IC11 0x38/0x39/0x3d/0x3f/0x40 Analogix SlimPort (ACPI HDDP; 0x39 regs 0x00-0x03 = VID/DID)"
echo "  0x39: $(for x in 00 01 02 03; do echo -n "$x:$(g $IC11 0x39 0x$x)"; done)"

for b in $I1 $I2 $I6 $I7 $IC11; do
    echo "== i2cdetect -r bus $b"
    i2cdetect -y -r "$b" 2>&1
done
echo I2C_ID_DONE
