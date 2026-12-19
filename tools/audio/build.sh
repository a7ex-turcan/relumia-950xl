#!/bin/sh
# ALSA userspace for the 950 XL's Linux shell (#14): tinyalsa's tinyplay, tinycap, tinymix and
# tinypcminfo as static arm64 binaries into tools/audio/out/ (ignored), with our pcmstep. tinyalsa (BSD-3-Clause) at the
# commit below, without its plugin support (no dlopen). Run from the repository root (Git Bash):
#   MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W):/repo" relumia-950xl-builder:latest sh /repo/tools/audio/build.sh
set -eu
TINYALSA_COMMIT=0310596b6a50ac413fb8bfaa66385c4f01e8debb   # 2026-12-09
apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends libc6-dev-arm64-cross git ca-certificates >/dev/null
OUT=/repo/tools/audio/out
W=/tmp/audio-build
mkdir -p "$OUT" "$W"
cd "$W"
git clone -q https://github.com/tinyalsa/tinyalsa
git -C tinyalsa checkout -q "$TINYALSA_COMMIT"
CC="aarch64-linux-gnu-gcc -static -O2 -Itinyalsa/include"
LIB=""
for f in pcm pcm_hw mixer mixer_hw limits snd_card_plugin; do
	$CC -c "tinyalsa/src/$f.c" -o "$f.o"
	LIB="$LIB $f.o"
done
for u in tinyplay tinycap tinymix tinypcminfo; do
	$CC -Itinyalsa/utils "tinyalsa/utils/$u.c" $LIB -o "$OUT/$u"
done
# pcmstep (ours): tinyplay one ALSA step at a time, each step marked in the kernel log
$CC /repo/tools/audio/pcmstep.c $LIB -o "$OUT/pcmstep"
aarch64-linux-gnu-strip "$OUT"/tiny* "$OUT"/pcmstep
ls -l "$OUT"
