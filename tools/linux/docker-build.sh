#!/bin/bash
# Build the cityman Day-1 EFI kernel in the pinned Docker builder, incrementally.
# Reuses the persisted volumes (kernel source + out-of-tree build dir) so a change
# to the init or config is a fast relink, not a from-scratch build.
#
#   tools/linux/docker-build.sh
#
# Volumes (created by the initial full build):
#   relumia-950xl-ksrc   -> /src    unpacked linux-6.12.x source
#   relumia-950xl-kbuild -> /build  out-of-tree build dir (cached objects)
# The repo is bind-mounted at /repo; artifacts land in out/day1-efi/.
set -euo pipefail

REPO_WIN=$(cd "$(dirname "$0")/../.." && pwd -W 2>/dev/null || pwd)
echo "repo (host): $REPO_WIN"

# ANDROID=1 (tools/linux/android.config merged) builds in a volume and an out/ dir of its own,
# so the Linux bring-up kernel's cache and artifacts stay as they are
if [ "${ANDROID:-0}" = 1 ]; then KBUILD_VOL=relumia-950xl-kbuild-android; KOUT=/repo/out/android-kernel
else KBUILD_VOL=relumia-950xl-kbuild; KOUT=/repo/out/day1-efi; fi
MSYS_NO_PATHCONV=1 docker run --rm --cpus=2 --memory=2g \
  -v relumia-950xl-ksrc:/src \
  -v "$KBUILD_VOL":/build \
  -v "${REPO_WIN}:/repo" \
  -e ANDROID="${ANDROID:-0}" -e OUT="$KOUT" \
  relumia-950xl-builder:latest bash -c '
    # The current builder image is missing hexdump (its bsdextrautils never installed),
    # which arch/arm64 Makefile.zboot needs to pad vmlinux.bin. Ensure it, or abort
    # loudly rather than emit a silently-miscompressed zboot image.
    if ! command -v hexdump >/dev/null; then
      echo "installing bsdextrautils for hexdump..."
      apt-get update -qq 2>/dev/null && apt-get install -y -qq bsdextrautils >/dev/null 2>&1 || true
    fi
    command -v hexdump >/dev/null || { echo "FATAL: no hexdump (need bsdextrautils); aborting"; exit 9; }
    bash /repo/tools/linux/build-day1-efi.sh
  '
