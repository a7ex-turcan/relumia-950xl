#!/bin/bash
# How far tools/lineage/sync.sh has got (repo prints nothing without a terminal):
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/progress.sh
SRC="${SRC:-$HOME/cityman-24.0}"
cd "$SRC" || exit 1
total=$(grep -c "<project " .repo/manifests/default.xml .repo/manifests/snippets/*.xml 2>/dev/null | awk -F: '{s+=$2} END {print s}')
fetched=$(find .repo/projects -maxdepth 8 -type d -name "*.git" 2>/dev/null | wc -l)
echo "projects fetched: $fetched of about $total"
du -sh .repo 2>/dev/null; df -h / | tail -1
