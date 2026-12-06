#!/bin/bash
# Build the love-nds runtime ROM. Run from any shell that has MSYS2 bash:
#   C:\msys64\usr\bin\bash.exe -lc 'bash /c/.../love-nds/runtime/build.sh'
# Extra arguments are passed to make (e.g. `clean`, `VERBOSE=1`).
HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/env.sh"
cd "$HERE" || exit 1
make "$@" 2>&1
RC=${PIPESTATUS[0]}
if [ "$RC" = 0 ] && [ -f build/arm9.elf ] && [ -z "$*" ]; then
    # ARM9: game runtime. ARM7: sound driver (its code runs from the 96 KB of
    # ARM7 work RAM).
    arm-none-eabi-size build/arm9.elf build/arm7.elf
    ls -l runtime.nds
fi
exit $RC
