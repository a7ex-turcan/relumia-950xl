#!/bin/bash
# Run tools/lineage/build.sh as builder inside a memory cgroup, with swap, so an Android build cannot
# starve the WSL VM (shared with Docker Desktop and the owner's Ubuntu) or Windows. As root:
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u root -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/build-limited.sh [goal...]
# MEM_GB (default 16), SWAP_GB (32, a swap file in this distro on D:; 0 = none), JOBS (8), NICE (10), MIN_FREE_GB (15),
# USE_CCACHE (0; 1 uses ccache, 20 GB. The tree's builds since 17 Dec 05:00 ran without it, and
# switching it either way changes every compile command, so ninja rebuilds all ~150,000 actions:
# keep it as the last build had it); from Git Bash pass
# them through WSLENV, e.g. MEM_GB=12 WSLENV=MEM_GB wsl ...
# The Lumia 830's builds in this distro showed (8-10 Dec) that a cgroup alone does not keep the VM
# small: the kernel's own memory and uncharged cache sit outside it. So a loop drops the caches and
# compacts memory whenever the VM holds more than it did at the start plus the limit plus 3 GB, and
# once more at the end, which lets the VM give the memory back to Windows.
# The distro's disk is a vhdx on D:, which grows as the build writes. If D: filled up, the VM's disk
# would fail under the build (and D: is the owner's games and projects too), so the same loop stops
# the build when D: has less than MIN_FREE_GB (default 15) left. A stopped build is harmless.
set -e
MEM_GB="${MEM_GB:-16}"
SWAP_GB="${SWAP_GB:-32}"
MIN_FREE_GB="${MIN_FREE_GB:-15}"
# JOBS 8 (was 12) and nice since 17 Dec: the PC froze at 12:53 under this build's heaviest writes,
# most likely the SSD dropping out (firmware updated after it); the owner asked for gentler disk use.
# ionice -c3 is asked for too, but the WSL kernel's disks use the "none" scheduler, which ignores
# I/O priorities, and it has no blk-throttle (cgroup v1, no BLK_DEV_THROTTLING): only fewer
# parallel jobs actually lower the write rate here
export JOBS="${JOBS:-8}"
NICE="${NICE:-10}"
SWAP=/swapfile-build
# SWAP_GB=0: no swap file, for incremental builds that skip Soong's analysis (~41 GB peak); a new
# swap file lands on fresh blocks of the vhdx and grows it on D: (17 Dec: 2-3 GB a build)
if [ "$SWAP_GB" -gt 0 ] && ! swapon --show=NAME --noheadings | grep -qx "$SWAP"; then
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
d_free() { df --output=avail -B1G /mnt/d | tail -1 | tr -d ' '; }
stop_build() {
	echo "!! D: has $(d_free) GB free, under ${MIN_FREE_GB} GB: stopping the build" | tee -a /tmp/build-stopped.txt
	pkill -TERM -f soong_ui; pkill -TERM -x ninja; pkill -TERM -x siso; pkill -TERM -x n2
	sleep 10
	pkill -KILL -f soong_ui; pkill -KILL -x ninja; pkill -KILL -x siso; pkill -KILL -x n2
}
CAP=$(( $(held) + MEM_GB + 3 ))
echo "memory limit ${MEM_GB} GB, -j${JOBS}; the VM holds $(held) GB, caches dropped above ${CAP} GB;" \
	"D: has $(d_free) GB free, the build stops under ${MIN_FREE_GB} GB"
[ "$(d_free)" -lt "$MIN_FREE_GB" ] && { echo "!! not starting"; exit 1; }
rm -f /tmp/build-stopped.txt
( while sleep 5; do
	[ "$(held)" -gt "$CAP" ] && give_back
	[ "$(d_free)" -lt "$MIN_FREE_GB" ] && stop_build
done ) &
KEEPER=$!
set +e
nice -n "$NICE" ionice -c3 su builder -c "JOBS=$JOBS USE_CCACHE=${USE_CCACHE:-0} bash /mnt/d/Projects/relumia-950xl/tools/lineage/build.sh $*"
rc=$?
kill $KEEPER 2>/dev/null
# The swap file is only needed for Soong's analysis. Removing it lets ext4 reuse its 32 GB for the
# next build's output, space the vhdx already holds, instead of growing the vhdx on D:
# (17 Dec: D: went from 38 to 21 GB free in the last build; deleting it mid-build freed 30 GB).
swapoff "$SWAP" 2>/dev/null && rm -f "$SWAP"
give_back
echo "the VM holds $(held) GB after the build"
exit $rc
