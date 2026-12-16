#!/bin/sh
# Run a command in the Alpine tools chroot (tools/linux/make-alpine-tools-rootfs.sh), unpacked
# at /tmp/alt with /dev, /proc and /sys bound in. Usage: sh alt.sh <command> [args...]
R=/tmp/alt
[ -x $R/bin/sh ] || { echo "no $R: push and unpack vendor/alpine-tools/alpine-tools-arm64.tar.gz"; exit 1; }
for d in dev proc sys; do grep -q " $R/$d " /proc/mounts || mount -o bind /$d $R/$d; done
exec chroot $R /usr/bin/env -i PATH=/usr/sbin:/usr/bin:/sbin:/bin HOME=/root "$@"
