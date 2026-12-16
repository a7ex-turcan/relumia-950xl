#!/bin/bash
# Run tools/lineage/build.sh as builder inside a memory cgroup, with swap, so an Android build cannot
# starve the WSL VM (shared with Docker Desktop and the owner's Ubuntu) or Windows. As root:
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u root -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/build-limited.sh [goal...]
# MEM_GB (default 16), SWAP_GB (32, a swap file in this distro on D:), JOBS (12); from Git Bash pass
# them through WSLENV, e.g. MEM_GB=12 WSLENV=MEM_GB wsl ...
# The Lumia 830's builds in this distro showed (8-10 Dec) that a cgroup alone does not keep the VM
# small: the kernel's own memory and uncharged cache sit outside it. So a loop drops the caches and
# compacts memory whenever the VM holds more than it did at the start plus the limit plus 3 GB, and
# once more at the end, which lets the VM give the memory back to Windows.
set -e
MEM_GB="${MEM_GB:-16}"
SWAP_GB="${SWAP_GB:-32}"
export JOBS="${JOBS:-12}"
SWAP=/swapfile-build
if ! swapon --show=NAME --noheadings | grep -qx "$SWAP"; then
	if [ ! -f "$SWAP" ]; then
		fallocate -l "${SWAP_GB}G" "$SWAP"
		chmod 600 "$SWAP"
		mkswap "$SWAP" >/dev/null
	fi
	swapon "$SWAP"
fi
CG=/sys/fs/cgroup/memory/cityman-build
mkdir -p "$CG"
echo $(( MEM_GB * 1024 * 1024 * 1024 )) > "$CG/memory.limit_in_bytes"
echo $$ > "$CG/cgroup.procs"
held() { awk '/^MemTotal:/ { t = $2 } /^MemFree:/ { f = $2 } END { print int((t - f) / 1048576) }' /proc/meminfo; }
give_back() { echo 3 > /proc/sys/vm/drop_caches; echo 1 > /proc/sys/vm/compact_memory; }
CAP=$(( $(held) + MEM_GB + 3 ))
echo "memory limit ${MEM_GB} GB, -j${JOBS}; the VM holds $(held) GB, caches dropped above ${CAP} GB"
( while sleep 5; do [ "$(held)" -gt "$CAP" ] && give_back; done ) &
KEEPER=$!
set +e
su builder -c "JOBS=$JOBS bash /mnt/d/Projects/relumia-950xl/tools/lineage/build.sh $*"
rc=$?
kill $KEEPER 2>/dev/null
give_back
echo "the VM holds $(held) GB after the build"
exit $rc
