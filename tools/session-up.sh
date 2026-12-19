#!/bin/bash
# PC side, after each phone boot: push the session basics and run tools/phone/session-up.sh
# (PMIC watchdog feeder, battery/charger driver, charger input-limit governor). Needs a kernel
# build in out/day1-efi (its modules include chg_icl.ko). Extra args go to the phone as env,
# e.g. tools/session-up.sh CHG_TARGET=500
set -e
cd "$(dirname "$0")/.."
export PYTHONIOENCODING=utf-8 MSYS_NO_PATHCONV=1
PY=.venv/Scripts/python
M=out/day1-efi/modules
$PY tools/push.py $M/pm8916_wdt.ko $M/qcom_pmi8994_fg.ko $M/chg_icl.ko /tmp/t/mod | grep -c "md5 ok"
$PY tools/push.py tools/phone/session-up.sh tools/phone/battery.sh tools/phone/chg-watch.sh tools/phone/reboot.sh /tmp/t | grep -c "md5 ok"
$PY tools/shell.py "$* sh /tmp/t/session-up.sh"
