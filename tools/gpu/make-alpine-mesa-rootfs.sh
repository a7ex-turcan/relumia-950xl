#!/bin/sh
# An Alpine arm64 root filesystem with Mesa (freedreno for the Adreno 430, llvmpipe to compare) and a
# few GL test programs, to try the GPU from a chroot in the phone's RAM (#9). From the Lumia 830's
# tools/gpu (relumia). Run from Git Bash; Docker emulates arm64:
#   sh tools/gpu/make-alpine-mesa-rootfs.sh     -> vendor/alpine-mesa/alpine-mesa-arm64.tar.gz
# tools/gpu-up.sh pushes it and unpacks it in /tmp/alp on the phone.
set -eu
cd "$(dirname "$0")/../.."
OUT=vendor/alpine-mesa
mkdir -p "$OUT"
NAME=relumia-950xl-alpine-mesa
docker rm -f "$NAME" >/dev/null 2>&1 || true
MSYS_NO_PATHCONV=1 docker run --platform linux/arm64 --name "$NAME" alpine:3.21 sh -c '
    apk add --no-cache mesa-dri-gallium mesa-egl mesa-gles mesa-gbm mesa-utils kmscube libdrm-tests >/dev/null &&
    rm -rf /var/cache/apk/* &&
    apk info -v 2>/dev/null | grep -E "^(mesa-dri|mesa-utils|kmscube|libdrm)" &&
    ls /usr/bin | grep -E "^(eglinfo|es2_info|es2gears.*|kmscube|modetest)" | tr "\n" " "'
docker export "$NAME" | gzip -1 > "$OUT/alpine-mesa-arm64.tar.gz"
docker rm "$NAME" >/dev/null
echo
ls -l "$OUT/alpine-mesa-arm64.tar.gz"
