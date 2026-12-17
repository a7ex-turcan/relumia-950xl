#!/bin/bash
# After tools/write_block.py has written ~/android-boot/super.img to the phone and its read-back
# matched: keep that image as ~/super-live.img, the --base of the next delta write. A hard link, so
# nothing is copied, and make-boot-files.sh's next run (which deletes ~/android-boot) leaves it alone.
#   MSYS_NO_PATHCONV=1 wsl -d relumia-build -u builder -- bash /mnt/d/Projects/relumia-950xl/tools/lineage/super-written.sh <sha256 read back>
# The sha256 the write printed must be the image's, or nothing changes.
set -euo pipefail
I="$HOME/android-boot/super.img"
want=${1:?the sha256 that write_block.py read back}
have=$(awk '$2 ~ /super.img$/ {print $1}' "$HOME/android-boot/SHA256SUMS")
[ "$want" = "$have" ] || { echo "super-written: $want is not this image's sha256 ($have)"; exit 1; }
ln -f "$I" "$HOME/super-live.img"
rm -f "$HOME/super-prev.img"
echo "super-written: ~/super-live.img = $have"
