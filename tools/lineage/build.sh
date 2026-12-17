#!/bin/bash
# Build LineageOS 24.0 for the Lumia 950 XL (#8). As builder in relumia-build, after setup-tree.sh;
# normally through build-limited.sh (as root), which caps its memory:
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/build.sh [goal...]
# JOBS= sets -j (default 12). Goals default to the images (super, ramdisks).
set -o pipefail
SRC="${SRC:-$HOME/cityman-24.0}"
JOBS="${JOBS:-12}"
cd "$SRC" || exit 1
RELEASE=$(sed -n 's/^aosp_target_release=//p' vendor/lineage/vars/aosp_target_release)
# USE_CCACHE=1 uses ccache (20 GB). Off by default: switching it rebuilds everything (build-limited.sh)
if [ "${USE_CCACHE:-0}" = 1 ]; then
	export USE_CCACHE=1 CCACHE_EXEC=/usr/bin/ccache CCACHE_DIR="$HOME/.ccache"
	ccache -M 20G >/dev/null 2>&1
else
	unset USE_CCACHE CCACHE_EXEC
fi
# device.mk leaves tests, automotive and Google's devices out of Soong's analysis; modules that
# depend on them become build-time errors (only if built) instead of analysis errors
export ALLOW_MISSING_DEPENDENCIES=true
source build/envsetup.sh >/dev/null
lunch "lineage_cityman-${RELEASE}-userdebug" || exit 1
date "+build start %F %T: lineage_cityman-${RELEASE}-userdebug, -j${JOBS}"
m -j"$JOBS" "$@"
rc=$?
date "+build end %F %T, exit $rc"
ls -la "$OUT"/*.img 2>/dev/null
df -h / | tail -1
exit $rc
