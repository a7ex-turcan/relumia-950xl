#!/bin/sh
# Join a Wi-Fi network with wpa_supplicant and get an address with busybox udhcpc.
# Run after wifi-up.sh (wlan0 must exist).
#
#   sh wifi-connect.sh <wpa.conf> [wpadir]     wpadir default /tmp/t/wpa
#   sh wifi-connect.sh stop                    stop wpa_supplicant, drop the address
#
# <wpa.conf> holds the network and its key: write it on the phone (RAM only), never
# into the repo. Example:
#   ctrl_interface=/tmp/wpa-ctrl
#   network={
#       ssid="..."
#       psk="..."
#       key_mgmt=WPA-PSK WPA-PSK-SHA256 SAE
#       ieee80211w=1
#   }
# wpadir: arm64 wpa_supplicant + wpa_cli with their shared libraries and the dynamic
# loader (Debian bookworm's wpasupplicant 2.10 copied with ldd), run through that
# loader because the initramfs has no /lib.
# Prints only the connection state, band and cipher, not the SSID or BSSID; the
# DHCP lease goes to /tmp/dhcp.lease.

IF=wlan0
CTRL=/tmp/wpa-ctrl
W=${2:-/tmp/t/wpa}
run() { "$W/ld-linux-aarch64.so.1" --library-path "$W" "$W/$@"; }

if [ "$1" = stop ]; then
	run wpa_cli -p $CTRL -i $IF terminate > /dev/null 2>&1
	killall udhcpc 2> /dev/null
	ip addr flush dev $IF
	echo stopped
	exit 0
fi

CONF=$1
[ -f "$CONF" ] || { echo "usage: $0 <wpa.conf> [wpadir] | stop"; exit 1; }
[ -d /sys/class/net/$IF ] || { echo "no $IF: run wifi-up.sh first"; exit 1; }

# udhcpc calls this script with the lease in its environment.
cat > /tmp/udhcpc.sh << 'EOF'
#!/bin/sh
case "$1" in
deconfig)
	ip addr flush dev "$interface" ;;
bound|renew)
	ifconfig "$interface" "$ip" netmask "${subnet:-255.255.255.0}"
	[ -n "$router" ] && ip route replace default via "${router%% *}" dev "$interface"
	: > /tmp/resolv.conf
	for d in $dns; do echo "nameserver $d" >> /tmp/resolv.conf; done
	cp /tmp/resolv.conf /etc/resolv.conf 2> /dev/null
	echo "ip=$ip subnet=$subnet router=$router dns=$dns lease=$lease" > /tmp/dhcp.lease ;;
esac
EOF
chmod +x /tmp/udhcpc.sh

run wpa_cli -p $CTRL -i $IF terminate > /dev/null 2>&1
ip link set $IF up
mkdir -p $CTRL
run wpa_supplicant -B -i $IF -D nl80211 -c "$CONF" -f /tmp/wpa.log -t || { echo "wpa_supplicant failed"; exit 1; }

i=0
while [ $i -lt 30 ]; do
	st=$(run wpa_cli -p $CTRL -i $IF status 2> /dev/null | grep '^wpa_state=' | cut -d= -f2)
	[ "$st" = COMPLETED ] && break
	sleep 1; i=$((i + 1))
done
echo "wpa_state=$st after ${i}s"
run wpa_cli -p $CTRL -i $IF status 2> /dev/null | grep -E '^(freq|key_mgmt|pairwise_cipher|group_cipher|pmf|wifi_generation)='
[ "$st" = COMPLETED ] || { grep -iE 'CTRL-EVENT-(SSID-TEMP-DISABLED|DISCONNECTED|ASSOC-REJECT|AUTH-REJECT)|reason=|status_code=' /tmp/wpa.log | sed -E 's/(bssid|ssid)=[^ ]*/\1=*/g' | tail -5; exit 1; }

rm -f /tmp/dhcp.lease
udhcpc -i $IF -s /tmp/udhcpc.sh -n -q -t 8 -T 2 > /tmp/udhcpc.log 2>&1 || { echo "no DHCP lease"; tail -3 /tmp/udhcpc.log; exit 1; }
echo "DHCP lease: $(sed -E 's/ip=([0-9]+\.[0-9]+)\.[0-9]+\.[0-9]+/ip=\1.x.x/' /tmp/dhcp.lease | cut -d' ' -f1)"
