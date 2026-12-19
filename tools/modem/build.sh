#!/bin/sh
# The modem's userspace for the 950 XL's Linux shell (#18), static arm64 binaries into tools/modem/out/
# (ignored). The Lumia 830's tools/modem/build.sh for arm64:
#   rmtfs        the modem's remote file system: serves its EFS (with -o <dir>: the files modem_fs1, modem_fs2,
#                modem_fsg, modem_fsc, copies of the MODEM_FS* partitions) over QMI from the shared buffer
#                (qcom,rmtfs-mem, /dev/qcom_rmtfs_mem1)
#   qrtr-lookup  the QRTR services on the bus
#   qmi-peek     the 830's: the modem's revision and mode, the network, the SIM; a data call, SMS
#   rpmsg-ept    the 830's: an endpoint (/dev/rpmsgN) on a named SMD channel no driver claims
# From Qualcomm's linux-msm projects (BSD-3-Clause) at the commits below; rmtfs's one libudev lookup is
# answered by udev-shim/ (read from sysfs: the shell has no udev). The kernel's name service
# (CONFIG_QRTR) replaces qrtr-ns. Run from the repository root (Git Bash):
#   MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W):/repo" relumia-950xl-builder:latest sh /repo/tools/modem/build.sh
set -eu
QRTR_COMMIT=29e36ae164389580a0f8ea7a7fdb728140ae978d    # 2026-09-15
RMTFS_COMMIT=b30a3eb38f9af283f18dbd3c7755653efc52c094   # 2026-06-23

apt-get update -qq >/dev/null
apt-get install -y -qq --no-install-recommends libc6-dev-arm64-cross git ca-certificates >/dev/null
SRC=/repo/tools/modem
OUT=$SRC/out
W=/tmp/modem-build
mkdir -p "$OUT" "$W"
cd "$W"
git clone -q https://github.com/linux-msm/qrtr
git -C qrtr checkout -q "$QRTR_COMMIT"
git clone -q https://github.com/linux-msm/rmtfs
git -C rmtfs checkout -q "$RMTFS_COMMIT"

CC="aarch64-linux-gnu-gcc -static -O2"
QINC="-Iqrtr/include -Iqrtr/lib -Iqrtr/src"
for f in logging qmi qrtr; do
    $CC $QINC -c -o "qrtr-$f.o" "qrtr/lib/$f.c"
done
aarch64-linux-gnu-ar rcs libqrtr.a qrtr-logging.o qrtr-qmi.o qrtr-qrtr.o
$CC $QINC -o "$OUT/qrtr-lookup" qrtr/src/lookup.c libqrtr.a
$CC -I"$SRC/udev-shim" $QINC -Irmtfs -o "$OUT/rmtfs" \
    rmtfs/rmtfs.c rmtfs/qmi_rmtfs.c rmtfs/qmi_tlv.c rmtfs/rproc.c rmtfs/sharedmem.c rmtfs/storage.c rmtfs/util.c \
    "$SRC/udev-shim/libudev.c" libqrtr.a -lpthread
$CC -Wall -Wextra -o "$OUT/qmi-peek" "$SRC/qmi-peek.c"
$CC -Wall -Wextra -o "$OUT/rpmsg-ept" "$SRC/rpmsg-ept.c"
aarch64-linux-gnu-strip "$OUT/qrtr-lookup" "$OUT/rmtfs" "$OUT/qmi-peek" "$OUT/rpmsg-ept"
echo "qrtr $QRTR_COMMIT, rmtfs $RMTFS_COMMIT" > "$OUT/VERSIONS"
ls -l "$OUT"
