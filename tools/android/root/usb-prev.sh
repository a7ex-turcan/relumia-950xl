#!/system/bin/sh
# The previous boot's USB story, from the kernel log that init saved (/metadata/cityman/kmsg-prev.txt):
# the USB heal script's lines (state changes, re-binds, its watcher's stack dump and fallback),
# suspend and resume, dwc3 and the UDC core. Run it first after a boot that lost USB: the boot after
# this one overwrites the file. Prints no addresses (the heal script logs none).
F=/metadata/cityman/kmsg-prev.txt
[ -f $F ] || { echo "no $F"; exit 1; }
echo "$(wc -c < $F) bytes, $(wc -l < $F) lines; last: $(tail -1 $F | cut -c1-100)"
grep -nE "cityman-usb|PM: (suspend|resume)|suspend entry|suspend exit|Freezing|Some devices failed|dwc3|UDC core|android_work|configfs-gadget|wakeup|reboot|shutdown" $F |
	grep -vE "calling|returned|initcall" | cut -c1-200 | head -${1:-150}
