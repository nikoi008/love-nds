#!/bin/bash
# love-nds: check the DS build without an ARM compiler.
#
#   bash tools/dscheck.sh [WONDERFUL_DIR]
#
# (Both CPUs: the ARM9 runtime in source/, and the ARM7 sound driver with the
# WavPack decoder in arm7/ and vendor/wavpack/.)
#
# 1. Type-checks every runtime C file of the DS build (source/, including the
#    *_ds.c files and main.c) with the host gcc against the real libnds,
#    maxmod and picolibc headers of a BlocksDS install, using AArch64's ILP32
#    ABI so int/long/pointers are 32-bit as on the DS. libnds' __INTELLISENSE__
#    mode turns the ARM-only function attributes into no-ops.
# 2. Compiles the love-nds files (not Lua) to ILP32 objects, collects every
#    undefined external symbol and checks that each one is defined in the
#    BlocksDS ARM libraries the ROM links against (libnds9, libmm9,
#    picolibc's libc/libm, libgcc) -- i.e. a link check without linking.
#
# This catches wrong names, signatures and missing declarations. It is not a
# replacement for the real ARM build: code generation, inline assembly,
# section placement and sizes are only checked by BlocksDS itself.
#
# Needs: gcc with AArch64 ILP32 support (Ubuntu's aarch64 gcc has it), nm
# that reads elf32-littlearm (binutils with ARM support), xxd.

set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
R="$HERE/../runtime"
W="${1:-${WONDERFUL:-/opt/wonderful}}"
B="$W/thirdparty/blocksds/core"
TC="$W/toolchain/gcc-arm-none-eabi"
GCCINC="$(ls -d "$TC"/lib/gcc/arm-none-eabi/*/include | head -1)"
TMP="${TMPDIR:-/tmp}/lnds-dscheck"
rm -rf "$TMP" && mkdir -p "$TMP/gen" "$TMP/obj"

if [ ! -d "$B/libs/libnds/include" ]; then
    echo "BlocksDS not found under $W (pass the Wonderful directory)" >&2
    exit 2
fi

# Headers are read thousands of times; on a network or VM-shared mount that
# is very slow, so stage a local copy once (cached by BlocksDS version).
CACHE="${TMPDIR:-/tmp}/lnds-dscheck-sysroot-$(tr -dc 'A-Za-z0-9.' < "$B/version.txt" 2>/dev/null)"
if [ ! -f "$CACHE/.done" ]; then
    echo "== staging headers in $CACHE"
    rm -rf "$CACHE"; mkdir -p "$CACHE"
    cp -r "$B/libs/libnds/include" "$CACHE/libnds"
    cp -r "$B/libs/maxmod/include" "$CACHE/maxmod"
    cp -r "$GCCINC" "$CACHE/gcc"
    cp -r "$TC/arm-none-eabi/include" "$CACHE/libc"
    touch "$CACHE/.done"
fi

# The headers that BlocksDS' bin2c generates for prelude/*.bin.
for bin in "$R"/prelude/*.bin; do
    name=$(basename "$bin" .bin)
    size=$(wc -c < "$bin")
    { echo '#pragma once'; echo '#include <stdint.h>'
      echo "#define ${name}_bin_size ($size)"
      echo "extern const uint8_t ${name}_bin[$size];"; } > "$TMP/gen/${name}_bin.h"
done

FLAGS=(-mabi=ilp32 -std=gnu11 -O2 -Wall -Wextra -nostdinc
       -D__INTELLISENSE__ -D__NDS__ -D__BLOCKSDS__ -DARM9 -D__arm__ -D__ARM_EABI__
       -D__thumb__ -U__ARM_FP -U__ARM_NEON -U__ARM_FEATURE_FMA
       -DLUA_32BITS=1 -DLNDS_LUA51_TOSTRING
       -I"$R/source" -I"$R/source/lua" -I"$R/common" -I"$TMP/gen"
       -isystem "$CACHE/libnds" -isystem "$CACHE/maxmod"
       -isystem "$CACHE/gcc" -isystem "$CACHE/libc")

echo "== 1. type check against BlocksDS headers ($(cat "$B/version.txt" 2>/dev/null))"
fails=0
files=0
while IFS= read -r f; do
    files=$((files + 1))
    out=$(gcc "${FLAGS[@]}" -fsyntax-only "$f" 2>&1)
    if [ -n "$out" ]; then
        echo "-- $f"; echo "$out" | head -20
        fails=$((fails + 1))
    fi
done < <(find "$R/source" -name '*.c' | sort)
echo "   $files files, $fails with diagnostics"

echo "== 2. external symbols vs BlocksDS ARM libraries"
undef="$TMP/undef.txt"; : > "$undef"
objfail=0
while IFS= read -r f; do
    o="$TMP/obj/$(echo "$f" | sed "s|$R/source/||; s|/|_|g").o"
    if gcc "${FLAGS[@]}" -c -o "$o" "$f" 2> "$o.err"; then
        nm -u "$o" | awk '{print $2}' >> "$undef"
        # -O2 enables warnings -fsyntax-only cannot give (truncation,
        # uninitialised values); the BlocksDS build uses -O2 too.
        if [ -s "$o.err" ]; then
            echo "-- warnings at -O2 in $f:"; head -20 "$o.err"
            fails=$((fails + 1))
        fi
    else
        echo "-- cannot compile $f to an object (inline assembly?):"; head -5 "$o.err"
        objfail=$((objfail + 1))
    fi
done < <(find "$R/source" -name '*.c' -not -path '*/lua/*' | sort)
# Symbols defined by the runtime itself (love-nds + Lua) are fine.
for f in $(find "$R/source/lua" -name '*.c' | sort); do
    o="$TMP/obj/lua_$(basename "$f").o"
    gcc "${FLAGS[@]}" -w -c -o "$o" "$f" 2>/dev/null
done
nm --defined-only "$TMP"/obj/*.o 2>/dev/null | awk 'NF==3 {print $3}' | sort -u > "$TMP/own.txt"
{
    for lib in "$B/libs/libnds/lib/libnds9.a" "$B/libs/maxmod/lib/libmm9.a" \
               "$TC/arm-none-eabi/lib/thumb/arm946e-s/libc.a" \
               "$TC/arm-none-eabi/lib/thumb/arm946e-s/libm.a" \
               "$(ls "$TC"/lib/gcc/arm-none-eabi/*/thumb/arm946e-s/libgcc.a 2>/dev/null | head -1)"; do
        [ -f "$lib" ] && nm --defined-only "$lib" 2>/dev/null | awk 'NF==3 && $2 ~ /[TDBRWVtdbrwv]/ {print $3}'
    done
} | sort -u > "$TMP/libs.txt"
# boot_bin is generated by bin2c during the real build.
missing=$(sort -u "$undef" | comm -23 - "$TMP/own.txt" | comm -23 - "$TMP/libs.txt" | grep -v '_bin$\|^__stack_chk\|^_GLOBAL_OFFSET_TABLE_' || true)
echo "   $(sort -u "$undef" | wc -l) external symbols referenced, $(wc -l < "$TMP/libs.txt") defined by the libraries"
if [ -n "$missing" ]; then
    echo "   NOT FOUND in BlocksDS libraries:"; echo "$missing" | sed 's/^/     /'
fi

# --- 3. the ARM7 sound driver -----------------------------------------------------
# Same two checks for runtime/arm7 and the WavPack decoder, which run on the
# other CPU (ARMv4T, libnds7, ARM7 headers selected by -DARM7).
echo "== 3. ARM7 sound driver (arm7/, vendor/wavpack/)"
FLAGS7=(-mabi=ilp32 -std=gnu11 -O2 -Wall -Wextra -nostdinc
        -D__INTELLISENSE__ -D__NDS__ -D__BLOCKSDS__ -DARM7 -D__arm__ -D__ARM_EABI__
        -D__thumb__ -U__ARM_FP -U__ARM_NEON -U__ARM_FEATURE_FMA
        -I"$R/arm7" -I"$R/common" -I"$R/vendor/wavpack"
        -isystem "$CACHE/libnds" -isystem "$CACHE/gcc" -isystem "$CACHE/libc")
mkdir -p "$TMP/obj7"
undef7="$TMP/undef7.txt"; : > "$undef7"
n7=0
for f in $(find "$R/arm7" "$R/vendor/wavpack" -name '*.c' | sort); do
    n7=$((n7 + 1))
    o="$TMP/obj7/$(echo "$f" | sed "s|$R/||; s|/|_|g").o"
    flags=("${FLAGS7[@]}")
    case "$f" in */vendor/*) flags+=(-w) ;; esac     # third-party code: not held to -Wextra
    if gcc "${flags[@]}" -c -o "$o" "$f" 2> "$o.err"; then
        nm -u "$o" | awk '{print $2}' >> "$undef7"
        if [ -s "$o.err" ]; then
            echo "-- warnings in $f:"; head -20 "$o.err"; fails=$((fails + 1))
        fi
    else
        echo "-- cannot compile $f:"; head -20 "$o.err"; fails=$((fails + 1))
    fi
done
# The hand-written ARM assembly cannot be assembled here; it must provide what
# unpack.c declares extern.
asm_syms=$(grep -hE '^\s*\.(global|globl)' "$R"/vendor/wavpack/*.s | tr -d '\r' | awk '{print $2}' | sort -u)
echo "$asm_syms" > "$TMP/asm7.txt"
nm --defined-only "$TMP"/obj7/*.o 2>/dev/null | awk 'NF==3 {print $3}' | sort -u > "$TMP/own7.txt"
{
    for lib in "$B/libs/libnds/lib/libnds7.a" \
               "$TC/arm-none-eabi/lib/thumb/arm7tdmi/libc.a" \
               "$TC/arm-none-eabi/lib/thumb/arm7tdmi/libm.a" \
               "$(ls "$TC"/lib/gcc/arm-none-eabi/*/thumb/arm7tdmi/libgcc.a \
                     "$TC"/lib/gcc/arm-none-eabi/*/thumb/v4t/libgcc.a 2>/dev/null | head -1)"; do
        [ -f "$lib" ] && nm --defined-only "$lib" 2>/dev/null | awk 'NF==3 && $2 ~ /[TDBRWVtdbrwv]/ {print $3}'
    done
} | sort -u > "$TMP/libs7.txt"
missing7=$(sort -u "$undef7" | comm -23 - "$TMP/own7.txt" | comm -23 - "$TMP/asm7.txt" \
           | comm -23 - "$TMP/libs7.txt" | grep -v '^__stack_chk\|^_GLOBAL_OFFSET_TABLE_' || true)
echo "   $n7 files compiled, $(sort -u "$undef7" | wc -l) external symbols referenced" \
     "($(wc -l < "$TMP/asm7.txt") from the ARM assembly, $(wc -l < "$TMP/libs7.txt") in the ARM7 libraries)"
if [ -n "$missing7" ]; then
    echo "   NOT FOUND:"; echo "$missing7" | sed 's/^/     /'
fi

if [ "$fails" -eq 0 ] && [ -z "$missing" ] && [ -z "$missing7" ] && [ "$objfail" -eq 0 ]; then
    echo "== dscheck: OK"
    exit 0
fi
echo "== dscheck: FAILED"
exit 1
