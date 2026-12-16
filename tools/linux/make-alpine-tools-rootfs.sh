#!/bin/sh
# An Alpine arm64 rootfs with the disk tools the Android layout work needs (#8, #29):
# ntfsresize (ntfs-3g-progs), sgdisk (gptfdisk), mkfs.ext4/e2fsck (e2fsprogs), mkfs.f2fs
# (f2fs-tools), blkid/lsblk (util-linux), kexec (kexec-tools), mkfs.fat (dosfstools), mtools. Built with Docker's arm64 emulation into
# vendor/alpine-tools/ (gitignored). On the phone: tools/phone/alt.sh <command>.
set -eu
cd "$(dirname "$0")/../.."
OUT=vendor/alpine-tools
mkdir -p "$OUT"
NAME=relumia-950xl-alpine-tools
docker rm -f "$NAME" >/dev/null 2>&1 || true
MSYS_NO_PATHCONV=1 docker run --platform linux/arm64 --name "$NAME" alpine:3.21 sh -c '
    apk add --no-cache ntfs-3g-progs gptfdisk sgdisk e2fsprogs f2fs-tools util-linux kexec-tools dosfstools mtools >/dev/null &&
    rm -rf /var/cache/apk/* &&
    apk info -v 2>/dev/null | grep -E "^(ntfs-3g-progs|gptfdisk|sgdisk|e2fsprogs|f2fs-tools|util-linux|kexec-tools|dosfstools|mtools)-[0-9]"'
docker export "$NAME" | gzip -1 > "$OUT/alpine-tools-arm64.tar.gz"
docker rm "$NAME" >/dev/null
ls -l "$OUT/alpine-tools-arm64.tar.gz"
