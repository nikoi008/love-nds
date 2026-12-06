#!/usr/bin/env python3
"""lovends: package a LÖVE game directory as a Nintendo DS ROM.

  python lovends.py build  GAME_DIR [-o game.nds] [--runtime runtime.nds]
  python lovends.py stage  GAME_DIR OUT_DIR      convert only (host test build)
  python lovends.py info   ROM.nds                list files and banner
  python lovends.py default-font OUT.bin          regenerate the built-in font

Needs Python 3.8+ and Pillow 9.1+ (with FreeType for fonts). The runtime ROM is
built once with BlocksDS (runtime/); games need no compiler, unless they
contain inline C (docs/inline-c.md), which is compiled into the runtime with
BlocksDS when the game is built.
"""

import argparse
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

from lnds import dfnt, inlinec, ndsrom, project  # noqa: E402

# The runtime built from source (runtime/build.sh) and the prebuilt copy
# shipped in the repository. The newer one is used.
DEFAULT_RUNTIME_CANDIDATES = [
    os.path.join(HERE, "..", "..", "runtime", "runtime.nds"),
    os.path.join(HERE, "runtime", "love-nds.nds"),
]


def find_runtime(path):
    if path:
        return path
    found = [p for p in DEFAULT_RUNTIME_CANDIDATES if os.path.exists(p)]
    if not found:
        sys.exit("error: no runtime ROM found; build runtime/ with BlocksDS or pass --runtime")
    return os.path.normpath(max(found, key=os.path.getmtime))


def cmd_build(a):
    cfg = project.load_config(a.game)
    if a.title:
        cfg.title = a.title
    if a.author:
        cfg.author = a.author
    if a.icon:
        cfg.icon = os.path.relpath(a.icon, a.game)
    if a.strip_originals:
        cfg.strip_originals = True
    if a.truecolor:
        cfg.truecolor = True
    if a.dsi_only:
        cfg.dsi_only = True
    out = a.output or (os.path.basename(os.path.abspath(a.game)) + ".nds")
    runtime = find_runtime(a.runtime)
    print("runtime %s" % runtime)
    report = project.build(a.game, runtime, out, cfg, a.stage)
    for line in report.lines:
        print(line)
    for w in report.warnings:
        print("warning: " + w)
    return 0


def cmd_stage(a):
    report = project.Report()
    files = project.stage(a.game, None, report)
    project.write_tree(files, a.out)
    if a.c_out:
        names = inlinec.write_sources(report.cblocks, a.c_out)
        print("inline C: %d modules, %d files in %s" % (
            len({b.module for b in report.cblocks}), len(names), a.c_out))
    for line in report.lines:
        print(line)
    for w in report.warnings:
        print("warning: " + w)
    print("staged %d files in %s" % (len(files), a.out))
    return 0


def cmd_info(a):
    with open(a.rom, "rb") as f:
        rom = ndsrom.Rom.parse(f.read())
    print("title:  %r" % ndsrom.banner_title(rom.banner))
    print("arm9:   %d B   arm7: %d B   dsi: %s%s" % (
        len(rom.arm9), len(rom.arm7), bool(rom.twl),
        "  (DSi only)" if ".lovends/dsi-only" in rom.files else ""))
    for p in rom.order:
        print("  %8d  %s" % (len(rom.files[p]), p))
    return 0


def cmd_default_font(a):
    data, info = dfnt.render_ttf(dfnt.DEFAULT_TTF, project.DEFAULT_FONT_SIZE, dfnt.ASCII)
    with open(a.out, "wb") as f:
        f.write(data)
    print("wrote %s: %s" % (a.out, info))
    return 0


def main(argv=None):
    # Windows consoles and pipes may not be UTF-8; never fail on a file name.
    for stream in (sys.stdout, sys.stderr):
        if hasattr(stream, "reconfigure"):
            stream.reconfigure(errors="replace")
    p = argparse.ArgumentParser(prog="lovends", description=__doc__.split("\n")[0])
    sub = p.add_subparsers(dest="cmd", required=True)
    b = sub.add_parser("build", help="package a game as .nds")
    b.add_argument("game")
    b.add_argument("-o", "--output")
    b.add_argument("--runtime", help="runtime ROM built by BlocksDS")
    b.add_argument("--stage", help="also write the converted file tree here")
    b.add_argument("--title")
    b.add_argument("--author")
    b.add_argument("--icon", help="32x32 (or larger) image for the menu icon")
    b.add_argument("--strip-originals", action="store_true",
                   help="do not keep the original images next to the converted ones")
    b.add_argument("--truecolor", action="store_true",
                   help="use 16-bit textures instead of quantising >256-colour images")
    b.add_argument("--dsi-only", action="store_true",
                   help="make a DSi-only ROM: uses the DSi's 16 MB (Lua heap up to ~12 MB) "
                        "and shows an error instead of running in DS mode")
    b.set_defaults(fn=cmd_build)
    s = sub.add_parser("stage", help="convert assets only")
    s.add_argument("game")
    s.add_argument("out")
    s.add_argument("--c-out", help="write the C generated from --[[C blocks here "
                   "(for the host test build)")
    s.set_defaults(fn=cmd_stage)
    i = sub.add_parser("info", help="show a ROM's files")
    i.add_argument("rom")
    i.set_defaults(fn=cmd_info)
    d = sub.add_parser("default-font", help="regenerate the runtime's built-in font")
    d.add_argument("out")
    d.set_defaults(fn=cmd_default_font)
    a = p.parse_args(argv)
    return a.fn(a)


if __name__ == "__main__":
    sys.exit(main())
