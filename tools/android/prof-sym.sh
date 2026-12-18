#!/bin/bash
# WSL side of tools/android/prof.sh (#9), in the LineageOS build's distro:
#   prof-sym.sh id <elf>            the ELF's build id
#   prof-sym.sh strip <elf> <out>   a copy without debug info that keeps the symbol table
set -eu
O=$(ls -d "$HOME"/cityman-24.0/prebuilts/clang/host/linux-x86/clang-r*/bin | tail -1)
case $1 in
id) "$O/llvm-readelf" -n "$2" | awk '/Build ID/ { print $3 }' ;;
strip) "$O/llvm-objcopy" --strip-debug "$2" "$3" ;;
*) echo "usage: $0 id|strip <elf> [out]" >&2; exit 1 ;;
esac
