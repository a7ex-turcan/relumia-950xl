#!/bin/bash
# Fetch LineageOS 24.0 (Android 17) for the Lumia 950 XL (#8) into the WSL2 distro relumia-build
# (Ubuntu 22.04 on D:, made for the Lumia 830's Android, which the owner dropped on 17 Dec):
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/sync.sh
# Shallow (--depth=1) and resumable: run it again after a stop. JOBS= sets the parallelism.
set -euo pipefail
SRC="${SRC:-$HOME/cityman-24.0}"
JOBS="${JOBS:-8}"
mkdir -p "$SRC"
cd "$SRC"
if [ ! -d .repo ]; then
	repo init -u https://github.com/LineageOS/android.git -b lineage-24.0 --git-lfs --depth=1 --no-clone-bundle
fi
mkdir -p .repo/local_manifests
cp "$(dirname "$(readlink -f "$0")")/local_manifests/"*.xml .repo/local_manifests/
date "+sync start %F %T"
for try in 1 2 3; do
	repo sync -c -j"$JOBS" --no-tags --no-clone-bundle --optimized-fetch --force-sync --retry-fetches=3 && break
	echo "sync try $try failed"
done
date "+sync done %F %T"
du -sh "$SRC" 2>/dev/null | tail -1
df -h "$SRC" | tail -1
