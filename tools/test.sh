#!/bin/bash
# love-nds: run everything that can be tested without a DS or BlocksDS.
#
#   bash tools/test.sh            host build + all tests
#   bash tools/test.sh --shots D  also save example screenshots into D
#
# 1. builds the host test runtime (runtime/host, with ASan + UBSan),
# 2. runs the lovends unit tests (texture/font converters, ROM writer),
# 3. packages tests/api with lovends (staging only) and runs the API suite,
#    then the audio suite (needs ffmpeg for the music scenarios),
#    and the inline C test (tests/inlinec, linked into a second host binary),
# 4. runs every example for a few seconds, with a restart/leak check.
#
# The DS build itself is checked by tools/dscheck.sh (headers + symbols) and
# built for real by tools/verify.ps1 on a machine with BlocksDS.

set -u
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
ROOT="$HERE/.."
WORK="${TMPDIR:-/tmp}/lnds-test"
BUILD="$WORK/host-build"
SHOTS=""
if [ "${1:-}" = "--shots" ]; then SHOTS="$2"; mkdir -p "$SHOTS"; fi
mkdir -p "$WORK"
fail=0

step() { echo; echo "== $*"; }

step "host runtime build"
make -C "$ROOT/runtime/host" BUILD="$BUILD" -j"$(nproc 2>/dev/null || echo 2)" -s 2>&1 | grep -E "error|warning" && fail=1
HOSTBIN="$BUILD/lnds-host"
[ -x "$HOSTBIN" ] || { echo "host build failed"; exit 1; }

step "lovends unit tests"
python3 -m unittest discover -s "$ROOT/tools/lovends/tests" 2>&1 | tail -3
[ "${PIPESTATUS[0]}" = 0 ] || fail=1

step "integer float conversions vs the float code they replace (tests/c)"
if cc -O2 -std=gnu11 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined \
      -I "$ROOT/runtime/source" "$ROOT/tests/c/test_fixconv.c" -lm -o "$WORK/test_fixconv" 2> "$WORK/test_fixconv.err"; then
    "$WORK/test_fixconv" | sed 's/^/   /'
    [ "${PIPESTATUS[0]}" = 0 ] || fail=1
else
    cat "$WORK/test_fixconv.err"; fail=1
fi

step "math.sin / math.cos: integer sinf/cosf vs libm (tests/c)"
if cc -O2 -std=gnu11 -Wall -Wextra -fsanitize=address,undefined -fno-sanitize-recover=undefined \
      -I "$ROOT/runtime/source" "$ROOT/tests/c/test_fsincos.c" "$ROOT/runtime/source/core/fsincos.arm.c" \
      -lm -o "$WORK/test_fsincos" 2> "$WORK/test_fsincos.err"; then
    "$WORK/test_fsincos" | sed 's/^/   /'
    [ "${PIPESTATUS[0]}" = 0 ] || fail=1
else
    cat "$WORK/test_fsincos.err"; fail=1
fi

stage() {   # stage <game dir> <out dir>
    rm -rf "$2"
    python3 "$ROOT/tools/lovends/lovends.py" stage "$1" "$2" > "$2.log" 2>&1 || { cat "$2.log"; return 1; }
    grep -i "^warning" "$2.log" | sed 's/^/   /'
    return 0
}

step "API test suite (tests/api, packaged with lovends)"
if stage "$ROOT/tests/api" "$WORK/api"; then
    rm -rf "$WORK/save"; "$HOSTBIN" -q -n 10 -w "$WORK/save" "$WORK/api" > "$WORK/api.out" 2>&1
    rc=$?
    grep -E "^API tests|^FAIL|warning" "$WORK/api.out" | sort -u
    if [ $rc != 0 ]; then
        echo "   API suite failed (exit $rc):"; tail -20 "$WORK/api.out"; fail=1
    fi
else
    fail=1
fi

step "audio: ARM9 feeder + ARM7 driver + WavPack decoder + sound-chip model (tests/audio)"
python3 "$ROOT/tests/audio/check.py" "$HOSTBIN" > "$WORK/audio.out" 2>&1
rc=$?
if [ $rc = 77 ]; then
    echo "   effects ok; music scenarios skipped (they need ffmpeg to encode WavPack)"
elif [ $rc != 0 ]; then
    grep -E "FAIL|checks" "$WORK/audio.out"; fail=1
else
    tail -1 "$WORK/audio.out" | sed 's/^/   /'
fi

step "love.errorhandler (tests/errhandler)"
if stage "$ROOT/tests/errhandler" "$WORK/errh"; then
    "$HOSTBIN" -n 30 "$WORK/errh" > "$WORK/errh.out" 2>&1
    rc=$?
    if [ $rc = 0 ] && grep -q "traceback shows love.update: true" "$WORK/errh.out" &&
       grep -q "errorhandler loop ran 3 frames" "$WORK/errh.out"; then
        echo "   ok: handler called with the error stack, its loop ran and quit"
    else
        echo "   FAILED (exit $rc):"; tail -15 "$WORK/errh.out"; fail=1
    fi
else
    fail=1
fi

step "inline C (tests/inlinec: --[[C blocks compiled into a second host runtime)"
rm -rf "$WORK/inlinec" "$WORK/inlinec-c"
if python3 "$ROOT/tools/lovends/lovends.py" stage "$ROOT/tests/inlinec" "$WORK/inlinec" \
       --c-out "$WORK/inlinec-c" > "$WORK/inlinec.log" 2>&1 &&
   make -C "$ROOT/runtime/host" BUILD="$BUILD" CMOD_DIR="$WORK/inlinec-c" BIN="$BUILD/lnds-host-c" \
       -j"$(nproc 2>/dev/null || echo 2)" -s > "$WORK/inlinec-build.log" 2>&1; then
    grep -E "error|warning" "$WORK/inlinec-build.log" && fail=1
    "$BUILD/lnds-host-c" -n 10 "$WORK/inlinec" > "$WORK/inlinec.out" 2>&1
    rc=$?
    if [ $rc = 0 ] && grep -q "inline C: all checks passed" "$WORK/inlinec.out"; then
        echo "   ok: C functions called from Lua, results match the Lua versions"
    else
        echo "   FAILED (exit $rc):"; tail -15 "$WORK/inlinec.out"; fail=1
    fi
else
    cat "$WORK/inlinec.log" "$WORK/inlinec-build.log" 2>/dev/null | tail -20; fail=1
fi

step "examples"
for ex in "$ROOT"/examples/*/; do
    name=$(basename "$ex")
    out="$WORK/ex-$name"
    stage "$ex" "$out" || { fail=1; continue; }
    args=(-r -n 180)
    [ -f "$ex/test-input.txt" ] && args+=(-i "$ex/test-input.txt")
    if [ -n "$SHOTS" ]; then mkdir -p "$SHOTS/$name"; args+=(-s 60,179 -o "$SHOTS/$name"); fi
    "$HOSTBIN" "${args[@]}" "$out" > "$WORK/ex-$name.out" 2>&1
    rc=$?
    summary=$(grep "^\[host\] \(ran\|quit\|error\)" "$WORK/ex-$name.out" | head -1)
    printf "   %-12s exit %d  %s\n" "$name" "$rc" "${summary#\[host\] }"
    if [ $rc != 0 ]; then tail -15 "$WORK/ex-$name.out"; fail=1; fi
done

echo
if [ $fail = 0 ]; then echo "== all tests passed"; else echo "== FAILURES (see above)"; fi
exit $fail
