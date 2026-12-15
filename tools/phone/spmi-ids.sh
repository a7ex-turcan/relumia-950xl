#!/bin/sh
# Read the ID registers (REVISION1-4, TYPE, SUBTYPE at 0x00-0x05) of SPMI PMIC peripherals
# through the regmap debugfs (9 bytes per register line), one peripheral at a time.
#
# CAUTION (Live 15 Dec): a blind sweep of all 256 peripherals per SID reset the phone.
# Some PPIDs listed in the arbiter's mapping table are not readable by the apps EE.
# This script prints "T <sid> <base>" before each read, so when it is streamed over
# telnet the last T line names the peripheral that faulted.
#
# Usage: sh spmi-ids.sh <sid 0-3> [first 0-255] [last 0-255] [skip "pp pp ..."] [delay_us]
SID=$1; P=${2:-0}; LAST=${3:-255}; SKIP=" $4 "; DELAY=${5:-0}
RM=/sys/kernel/debug/regmap/0-0$SID
[ -r $RM/registers ] || { echo "no regmap $RM"; exit 1; }
while [ $P -le $LAST ]; do
    case "$SKIP" in *" $P "*) echo "skip $SID $P"; P=$((P + 1)); continue ;; esac
    echo "T $SID $P"
    [ "$DELAY" -gt 0 ] && usleep $DELAY
    v=$(dd if=$RM/registers bs=9 skip=$((P * 256)) count=6 2>/dev/null | cut -d' ' -f2 | tr '\n' ' ')
    set -- $v
    if [ -n "$5" ] && [ "$5" != "00" ] && [ "$5" != "ff" ] && [ "$5" != "XX" ]; then
        printf 'P %d 0x%02x00 rev=%s.%s.%s.%s type=%s subtype=%s\n' $SID $P "$1" "$2" "$3" "$4" "$5" "$6"
    fi
    P=$((P + 1))
done
echo "SWEEP_DONE $SID"
