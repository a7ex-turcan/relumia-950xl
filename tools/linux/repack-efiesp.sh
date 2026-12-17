#!/bin/bash
# Repack a cityman EFIESP image with freshly built Linux components.
# Runs inside the relumia-950xl-builder container (needs mtools), repo at /repo:
#
#   MSYS_NO_PATHCONV=1 docker run --rm -v "$(pwd -W):/repo" relumia-950xl-builder:latest \
#     bash /repo/tools/linux/repack-efiesp.sh BASE.bin OUT.bin [--kernel] [--loader]
#
# Copies BASE to OUT, then replaces ::/EFI/cityman/cityman.dtb with
# out/day1-efi/cityman.dtb, and also ::/EFI/cityman/vmlinuz.efi with
# out/day1-efi/vmlinuz.efi when --kernel is given. --loader also writes
# systemd-boot's ::/loader/loader.conf and ::/loader/entries/{cityman,lineage}.conf
# from tools/linux/efiesp-loader/ (#29): both entries boot the Linux shell's kernel,
# and lineage.conf (the default) adds cityman.boot=android, which makes its
# initramfs boot LineageOS from XBOOTLDR. Nothing else in the image is
# touched: the Windows Loader path, its testsigning/nointegritychecks settings
# and ::/EFI/Microsoft/boot/policies/SbcpFlightPolicy.p7b must stay exactly as
# they are in BASE, or Windows 10 Mobile crash-loops (docs/log.md, 11 Dec 2026).
# Every replaced file is read back, and every other file is compared with BASE.
set -euo pipefail
export MTOOLS_SKIP_CHECK=1

BASE=${1:?usage: repack-efiesp.sh BASE.bin OUT.bin [--kernel] [--loader]}
OUT=${2:?usage: repack-efiesp.sh BASE.bin OUT.bin [--kernel] [--loader]}
shift 2
SRC=${SRC_DIR:-/repo/out/day1-efi}
LDR=/repo/tools/linux/efiesp-loader

[ -f "$BASE" ] || { echo "no base image: $BASE"; exit 2; }
[ "$(realpath "$BASE")" != "$(realpath -m "$OUT")" ] || { echo "refusing to overwrite the base image"; exit 2; }

# image path = source file
pairs=("::/EFI/cityman/cityman.dtb=$SRC/cityman.dtb")
for a in "$@"; do
	case "$a" in
	--kernel) pairs+=("::/EFI/cityman/vmlinuz.efi=$SRC/vmlinuz.efi") ;;
	--loader) pairs+=("::/loader/loader.conf=$LDR/loader.conf"
			  "::/loader/entries/cityman.conf=$LDR/entries/cityman.conf"
			  "::/loader/entries/lineage.conf=$LDR/entries/lineage.conf") ;;
	*) echo "unknown option: $a"; exit 2 ;;
	esac
done
files=""

echo "base sha256=$(sha256sum < "$BASE" | cut -d' ' -f1)  ($BASE)"
cp "$BASE" "$OUT"

for pr in "${pairs[@]}"; do
	dst=${pr%%=*}; src=${pr#*=}
	[ -f "$src" ] || { echo "missing $src"; exit 2; }
	mcopy -o -i "$OUT" "$src" "$dst"
	want=$(sha256sum < "$src" | cut -d' ' -f1)
	have=$(mcopy -i "$OUT" "$dst" - | sha256sum | cut -d' ' -f1)
	[ "$want" = "$have" ] || { echo "readback MISMATCH for $dst: want=$want have=$have"; exit 3; }
	echo "replaced $dst  sha256=$have"
	files="$files $dst"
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
	for f in $files; do [ "${p,,}" = "${f,,}" ] && skip=1; done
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
