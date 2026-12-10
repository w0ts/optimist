#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# A drop-in (the vendor toolchain's layout, pi32v2-isa's make_dropin.sh) from one of Julius's prebuilt pi32v2-llvm
# release packages, with no LLVM build: the package's merged libclang_rt.builtins.a is split back into the two archives
# make_dropin.sh takes (compiler-rt's builtins-*.o, pi32v2-isa's runtime-*.o).
#   make_dropin_from_release.sh PACKAGE_DIR ISA_DIR OUT_NAME
set -eu
pkg=$(cd "$1" && pwd) isa=$(cd "$2" && pwd) out=$3
work=$(mktemp -d "${TMPDIR:-.}/dropin.XXXXXX")
trap 'rm -rf "$work"' EXIT
merged=$(find "$pkg/lib/clang" -path '*/pi32v2/libclang_rt.builtins.a' | head -1)
[ -f "$merged" ] || { echo "no pi32v2 builtins in $pkg" >&2; exit 1; }
mkdir -p "$work/x" "$work/rt"
(cd "$work/x" && "$pkg/bin/llvm-ar" x "$merged")
"$pkg/bin/llvm-ar" rcs "$work/rt/libclang_rt.builtins-pi32v2.a" "$work"/x/builtins-*.o
"$pkg/bin/llvm-ar" rcs "$work/rt/libpi32v2.a" "$work"/x/runtime-*.o
sh "$isa/tools/dropin/make_dropin.sh" --copy "$pkg/bin" "$work/rt" "$out"
mkdir -p "$out/licenses"
cp "$pkg/LICENSE.TXT" "$out/licenses/LLVM-LICENSE.TXT"
cp "$isa/LICENSE" "$out/licenses/pi32v2-isa-LICENSE"
[ -d "$isa/LICENSES" ] && cp "$isa"/LICENSES/* "$out/licenses/" || true
cp "$pkg/VERSION" "$out/VERSION"
echo "made from the release package $(basename "$pkg") (no LLVM build)" >> "$out/VERSION"
echo "$out"
