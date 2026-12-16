#!/bin/bash
# Build a trace msm.ko (#9): a pr_info and a 300 ms pause at each stage of the GPU's power-up and
# a4xx_hw_init (trace.py), so the kernel log stream (tools/kmsg_stream.py) gets the last stage
# out before a crash. Runs in the builder on the source volume and puts the files back afterwards;
# the result is out/gpu/trace/msm.ko. From the repository:
#   MSYS_NO_PATHCONV=1 docker run --rm --cpus=2 --memory=2g -v relumia-950xl-ksrc:/src \
#     -v relumia-950xl-kbuild:/build -v "$(pwd -W):/repo" relumia-950xl-builder:latest \
#     bash /repo/tools/gpu/trace-msm/build.sh
# Then load it in place of out/day1-efi/modules/msm.ko (display-up.sh pushes that one).
set -e
export ARCH=arm64 CROSS_COMPILE=aarch64-linux-gnu-
cd /src
F="drivers/gpu/drm/msm/adreno/a4xx_gpu.c drivers/gpu/drm/msm/adreno/adreno_device.c drivers/gpu/drm/msm/msm_gpu.c"
for f in $F; do cp $f /tmp/$(basename $f).keep; done
trap 'for f in $F; do cp /tmp/$(basename $f).keep $f; done; echo restored' EXIT
python3 /repo/tools/gpu/trace-msm/trace.py
make -s O=/build/kbuild -j2 modules 2>&1 | tail -5
echo "trace points: $(grep -c a4xx_trace /build/kbuild/drivers/gpu/drm/msm/msm.ko)"
mkdir -p /repo/out/gpu/trace
cp /build/kbuild/drivers/gpu/drm/msm/msm.ko /repo/out/gpu/trace/msm.ko
