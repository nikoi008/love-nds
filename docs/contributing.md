# Contributing

How the repository is organised, how to rebuild the runtime, and how to run
the tests.

## Repository layout

| Path | |
|---|---|
| `install.bat`, `build.bat` | one-click setup and game building (Windows) |
| `tools/lovends/` | the packager (Python + Pillow) and the prebuilt runtime ROM |
| `runtime/` | the DS runtime: C + Lua 5.4, built with BlocksDS (`runtime/build.sh`) |
| `runtime/host/` | a headless PC build of the same runtime, used by the tests |
| `examples/`, `games/` | example programs and the Pixel Forge game |
| `tests/` | API, audio and conversion tests |
| `tools/test.sh` | runs every test that needs no DS (gcc, libpng, Python) |
| `tools/dscheck.sh` | checks the DS code against the BlocksDS headers and libraries |
| `tools/verify.ps1` | Windows: real build, packaging and melonDS screenshots |
| `docs/` | user guides and design documents |

## Rebuilding the runtime

Only needed if you change the C code in `runtime/`.

1. Install [BlocksDS](https://blocksds.skylyrac.net/docs/setup/) (on
   Windows through MSYS2 and Wonderful, into `C:\msys64`; set `MSYS2_ROOT`
   for another location).
2. Run `install.bat`, or from an MSYS2 shell: `bash runtime/build.sh`.
3. The result is `runtime/runtime.nds`. The packager uses whichever is newer:
   that file or the prebuilt `tools/lovends/runtime/love-nds.nds`. Copy it
   over the prebuilt one before you publish a release.

## Tests

`bash tools/test.sh` needs gcc, libpng and Python, but no DS or BlocksDS. It
builds a PC version of the runtime and runs the API tests (`tests/api`), the
audio checks, the packager's unit tests, and every example for a few seconds.
`bash tools/test.sh --shots DIR` also saves screenshots of the examples.

Pixel Forge's game rules have their own test: run `lua tests/sim_test.lua` inside `games/levelforge`.

## Design documents

1. [Feasibility](01-feasibility.md): toolchain, Lua choice, measurements
2. [Architecture](02-architecture.md)
3. [Graphics backend](03-graphics.md)
4. [Memory budget](04-memory.md)
5. [API reference](05-api.md)
6. [Build pipeline and roadmap](06-build-and-roadmap.md)
7. [Asset formats](07-formats.md)
8. [Audio](08-audio.md)
9. [Verification log](verification.md)
