#!/bin/bash
# Repack a cityman EFIESP image with freshly built Linux components.
# Runs inside the relumia-950xl-builder container (needs mtools), repo at /repo:
#
#   MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W):/repo" relumia-950xl-builder:latest \
#     bash /repo/tools/linux/repack-efiesp.sh BASE.bin OUT.bin [--kernel]
#
# Copies BASE to OUT, then replaces ::/EFI/cityman/cityman.dtb with
# out/day1-efi/cityman.dtb, and also ::/EFI/cityman/vmlinuz.efi with
# out/day1-efi/vmlinuz.efi when --kernel is given. Nothing else in the image is
# touched: the Windows Loader path, its testsigning/nointegritychecks settings
# and ::/EFI/Microsoft/boot/policies/SbcpFlightPolicy.p7b must stay exactly as
# they are in BASE, or Windows 10 Mobile crash-loops (docs/log.md, 11 Dec 2026).
# Every replaced file is read back, and every other file is compared with BASE.
set -euo pipefail
export MTOOLS_SKIP_CHECK=1

BASE=${1:?usage: repack-efiesp.sh BASE.bin OUT.bin [--kernel]}
OUT=${2:?usage: repack-efiesp.sh BASE.bin OUT.bin [--kernel]}
WITH_KERNEL=${3:-}
SRC=${SRC_DIR:-/repo/out/day1-efi}

[ -f "$BASE" ] || { echo "no base image: $BASE"; exit 2; }
[ "$(realpath "$BASE")" != "$(realpath -m "$OUT")" ] || { echo "refusing to overwrite the base image"; exit 2; }

files="cityman.dtb"
[ "$WITH_KERNEL" = "--kernel" ] && files="$files vmlinuz.efi"

echo "base sha256=$(sha256sum < "$BASE" | cut -d' ' -f1)  ($BASE)"
cp "$BASE" "$OUT"

for f in $files; do
	[ -f "$SRC/$f" ] || { echo "missing $SRC/$f"; exit 2; }
	mcopy -o -i "$OUT" "$SRC/$f" "::/EFI/cityman/$f"
	want=$(sha256sum < "$SRC/$f" | cut -d' ' -f1)
	have=$(mcopy -i "$OUT" "::/EFI/cityman/$f" - | sha256sum | cut -d' ' -f1)
	[ "$want" = "$have" ] || { echo "readback MISMATCH for $f: want=$want have=$have"; exit 3; }
	echo "replaced ::/EFI/cityman/$f  sha256=$have"
done

# Every other file must come through byte-identical, hidden ones included: the
# Windows Loader path, the BCD (testsigning/nointegritychecks inheritance) and
# SbcpFlightPolicy.p7b. Losing either of the last two crash-loops W10M.
POL="::/EFI/Microsoft/boot/policies/SbcpFlightPolicy.p7b"
mdir -i "$OUT" "$POL" >/dev/null 2>&1 || { echo "SbcpFlightPolicy.p7b MISSING ($POL)"; exit 4; }
n=0; bad=0
while IFS= read -r p; do
	case "$p" in */) continue ;; esac	# directories: their files are compared individually
	skip=0
	for f in $files; do [ "${p,,}" = "::/efi/cityman/${f,,}" ] && skip=1; done
	[ "$skip" = 1 ] && continue
	a=$(mcopy -i "$BASE" "$p" - 2>/dev/null | sha256sum || true)
	b=$(mcopy -i "$OUT" "$p" - 2>/dev/null | sha256sum || true)
	n=$((n + 1))
	[ "$a" = "$b" ] || { echo "CHANGED vs base: $p"; bad=1; }
done < <(mdir -/ -a -b -i "$BASE" :: | grep -vE '/\.{1,2}$')
[ "$bad" = 0 ] || { echo "refusing: files other than [$files] changed"; exit 5; }
echo "verified: $n other entries byte-identical to base (hidden included); $POL present"

echo "--- ::/EFI/cityman after repack:"
mdir -i "$OUT" ::/EFI/cityman | grep -v "Volume Serial"   # keep the unit-specific FAT serial out of logs
echo "out sha256=$(sha256sum < "$OUT" | cut -d' ' -f1)  ($OUT)"
