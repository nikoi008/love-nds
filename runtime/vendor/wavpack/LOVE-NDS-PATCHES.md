# Changes to the vendored WavPack 4.40 "tiny" decoder

Source: the WavPack tiny decoder (BSD licence, `license.txt`), as vendored in
Raylib-DS from the VNDS project, including the hand-written ARM assembly
`arm.s` / `arml.s` for the stereo decorrelation passes.

| File | Change | Why |
|---|---|---|
| `wavpack.h` | `WAVPACK_VNDS` (which selects the ARM assembly) is only defined when building for the ARM7 | the host test build uses the portable C loops |
| `wputils.c` | removed the 8-bit left shift under `WAVPACK_VNDS` | `arm7/mstream.c` converts every sample width to 16 bits itself, for all builds |
| `bits.c` | `little_endian_to_native` builds 32-bit values in `uint32_t` | shifting a byte >= 0x80 into the sign bit of an `int` is undefined behaviour (found by UBSan in the host tests); the result is unchanged |
| `words.c`, `unpack.c` | `restore_weight` multiplies by 8 instead of shifting a negative value; the 32-bit (`INT32_DATA`) and hybrid min/max shifts go through `uint32_t` | left shifts of negative values are undefined behaviour (UBSan aborted the host test on every stereo file, whose weights are negative); results are unchanged |
| `words.c`, `unpack.c` | renamed `words.arm.c`, `unpack.arm.c` | BlocksDS builds `*.arm.c` as ARM code. The ARM7 runs these loops (entropy decoding, sample unpacking) from its zero-wait work RAM, where ARM code is faster than Thumb. The bit-level routines in `bits.c` and the metadata parsers stay Thumb. The decoder's own hand-written ARM assembly (`arm.s`, `arml.s`) is unchanged |
