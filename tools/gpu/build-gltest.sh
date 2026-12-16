#!/bin/sh
# Build tools/gpu/gltest.c for the phone, in the same arm64 Alpine as tools/gpu/make-alpine-mesa-rootfs.sh
# (so it links against that Mesa): sh tools/gpu/build-gltest.sh -> vendor/alpine-mesa/gltest
set -eu
cd "$(dirname "$0")/../.."
mkdir -p vendor/alpine-mesa
MSYS_NO_PATHCONV=1 docker run --rm --platform linux/arm64 -v "$(pwd -W 2>/dev/null || pwd):/repo" alpine:3.21 sh -c '
    apk add --no-cache build-base mesa-dev >/dev/null &&
    gcc -O2 -Wall -o /repo/vendor/alpine-mesa/gltest /repo/tools/gpu/gltest.c -lEGL -lGLESv2 &&
    ls -l /repo/vendor/alpine-mesa/gltest'
