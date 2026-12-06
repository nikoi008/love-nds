"""Project scanning, asset conversion and packaging."""

import fnmatch
import json
import os
import re

from PIL import Image

from . import audio, dfnt, dtex, inlinec, ndsrom

IMAGE_EXT = {".png", ".jpg", ".jpeg", ".bmp", ".gif", ".webp", ".tga"}
FONT_EXT = {".ttf", ".otf"}
AUDIO_EXT = audio.AUDIO_EXT
TRACKER_EXT = audio.TRACKER_EXT
IGNORE = [".git", ".svn", ".hg", ".DS_Store", "Thumbs.db", "desktop.ini",
          "*.psd", "*.xcf", "*.kra", "*.ase", "*.aseprite", "*.nds",
          "lovends.json", ".lovends-cache", "__pycache__", "*.py", "*.pyc",
          "test-input.txt"]

TEXT_EXT = {".txt", ".json", ".csv", ".xml", ".ini", ".cfg", ".tsv"}

DEFAULT_FONT_SIZE = 12      # built into the runtime
MAX_EXTRA_GLYPHS = 512      # non-ASCII characters added from the sources


_LONG_BRACKET = re.compile(r"\[(=*)\[.*?\]\1\]", re.S)


def strip_lua_comments(src):
    """Remove -- comments (line and long form) but keep strings, including
    long strings, so characters that only appear in comments do not end up
    in the fonts."""
    out = []
    i, n = 0, len(src)
    while i < n:
        c = src[i]
        if c in "\"'":
            j = i + 1
            while j < n and src[j] != c and src[j] != "\n":
                j += 2 if src[j] == "\\" else 1
            out.append(src[i:j + 1])
            i = j + 1
        elif c == "[" and _LONG_BRACKET.match(src, i):
            m = _LONG_BRACKET.match(src, i)
            out.append(m.group(0))
            i = m.end()
        elif src.startswith("--", i):
            m = _LONG_BRACKET.match(src, i + 2)
            if m:
                i = m.end()
            else:
                j = src.find("\n", i)
                i = n if j < 0 else j
        else:
            out.append(c)
            i += 1
    return "".join(out)


def font_charset(cfg, sources, report):
    """Base set (ASCII, or Latin-1) plus every non-ASCII character that
    appears in the game's Lua and text files, so strings like "LÖVE" or
    "→ 100 €" render without configuration."""
    if cfg.font_charset == "latin1":
        base = dfnt.LATIN1
    elif cfg.font_charset in ("ascii", None, ""):
        base = dfnt.ASCII
    else:
        base = dfnt.ASCII + cfg.font_charset     # an explicit list of characters
    extra = set()
    for src in sources:
        extra.update(ch for ch in src if ord(ch) >= 0x80 and ch.isprintable())
    extra -= set(base)
    extra.discard("\uFFFD")
    if len(extra) > MAX_EXTRA_GLYPHS:
        report.warn("the sources use %d different non-ASCII characters; only the first %d "
                    "(by code point) are added to the fonts" % (len(extra), MAX_EXTRA_GLYPHS))
        extra = set(sorted(extra)[:MAX_EXTRA_GLYPHS])
    if extra:
        report.add("chars %d non-ASCII characters from the sources: %s" % (
            len(extra), "".join(sorted(extra))[:60]))
    return base + "".join(sorted(extra))


class Config:
    def __init__(self):
        self.title = None
        self.subtitle = "made with love-nds"
        self.author = ""
        self.icon = None
        self.fonts = {}             # path -> [sizes]
        self.default_font_sizes = []
        self.font_charset = "ascii"
        self.images = {}            # path or glob -> options
        self.ignore = []
        self.audio = audio.Settings()
        self.strip_originals = False
        self.keep_font_files = False
        self.truecolor = False
        self.dsi_only = False       # runs only in DSi mode (more RAM), see build()


def _glob_match(path, patterns):
    name = path.split("/")[-1]
    return any(fnmatch.fnmatch(name, p) or fnmatch.fnmatch(path, p) for p in patterns)


def load_config(game_dir):
    """Read lovends.json, then fill gaps from conf.lua (simple patterns)."""
    c = Config()
    jpath = os.path.join(game_dir, "lovends.json")
    if os.path.exists(jpath):
        with open(jpath, encoding="utf-8") as f:
            j = json.load(f)
        for key in ("title", "subtitle", "author", "icon", "font_charset",
                    "strip_originals", "keep_font_files", "truecolor", "dsi_only"):
            if key in j:
                setattr(c, key, j[key])
        c.fonts = {k: list(v) for k, v in j.get("fonts", {}).items()}
        c.default_font_sizes = list(j.get("default_font_sizes", []))
        c.images = dict(j.get("images", {}))
        c.audio = audio.Settings(j.get("audio"))
        c.ignore = list(j.get("ignore", []))
    conf = os.path.join(game_dir, "conf.lua")
    if os.path.exists(conf) and c.title is None:
        with open(conf, encoding="utf-8", errors="replace") as f:
            src = f.read()
        m = re.search(r"\.window\.title\s*=\s*([\"'])(.*?)\1", src) or \
            re.search(r"\.title\s*=\s*([\"'])(.*?)\1", src)
        if m:
            c.title = m.group(2)
    if c.title is None:
        c.title = os.path.basename(os.path.abspath(game_dir))
    return c


_NEWFONT_DEFAULT = re.compile(r"(?:newFont|setNewFont)\s*\(\s*(\d+)\s*[,)]")
_NEWFONT_FILE = re.compile(r"(?:newFont|setNewFont)\s*\(\s*([\"'])([^\"']+)\1\s*(?:,\s*(\d+))?\s*[,)]")


def scan_font_usage(lua_sources):
    """Font sizes used with literal arguments: (default sizes, {path: sizes})."""
    default, files = set(), {}
    for src in lua_sources:
        for m in _NEWFONT_DEFAULT.finditer(src):
            default.add(int(m.group(1)))
        for m in _NEWFONT_FILE.finditer(src):
            size = int(m.group(3)) if m.group(3) else 12
            files.setdefault(m.group(2), set()).add(size)
    return default, files


def _image_options(cfg, path):
    opts = {}
    for pattern, o in cfg.images.items():
        if path == pattern or fnmatch.fnmatch(path, pattern):
            opts.update(o)
    return opts


class Report:
    def __init__(self):
        self.lines = []
        self.warnings = []
        self.vram = 0
        self.has_audio = False
        self.cblocks = []           # inline C (inlinec.Block) from the Lua files

    def add(self, s):
        self.lines.append(s)

    def warn(self, s):
        self.warnings.append(s)


def stage(game_dir, cfg=None, report=None):
    """Convert a game directory. Returns {nitrofs path: bytes}."""
    cfg = cfg or load_config(game_dir)
    report = report or Report()
    files = {}
    lua_sources = []
    text_sources = []
    fonts_found = {}
    audio_found = {}
    if not os.path.exists(os.path.join(game_dir, "main.lua")):
        raise SystemExit("error: %s has no main.lua" % game_dir)

    for root, dirs, names in os.walk(game_dir):
        rel_root = os.path.relpath(root, game_dir).replace(os.sep, "/")
        rel_root = "" if rel_root == "." else rel_root
        dirs[:] = sorted(d for d in dirs if not _glob_match(d, IGNORE + cfg.ignore))
        for name in sorted(names):
            rel = (rel_root + "/" + name) if rel_root else name
            if _glob_match(rel, IGNORE + cfg.ignore):
                continue
            with open(os.path.join(root, name), "rb") as f:
                data = f.read()
            ext = os.path.splitext(name)[1].lower()
            keep = True
            if ext == ".lua":
                data = stage_inline_c(rel, data, report)
                lua_sources.append(data.decode("utf-8", errors="replace"))
            elif ext in TEXT_EXT:
                text_sources.append(data.decode("utf-8", errors="ignore"))
            elif ext in IMAGE_EXT:
                opts = _image_options(cfg, rel)
                try:
                    img = Image.open(os.path.join(root, name))
                    tex, notes = dtex.convert(img, truecolor=opts.get("truecolor", cfg.truecolor),
                                              alpha=opts.get("alpha", "auto"),
                                              dither=opts.get("dither", True))
                except (dtex.ConversionError, OSError) as e:
                    report.warn("%s: not converted (%s)" % (rel, e))
                else:
                    files[rel + ".dtex"] = tex.to_bytes()
                    report.vram += tex.vram_bytes()
                    report.add("image %-36s %s" % (rel, tex.describe()))
                    for n in notes:
                        report.warn("%s: %s" % (rel, n))
                    keep = not cfg.strip_originals
            elif ext in FONT_EXT:
                # The DS only uses the rendered atlases; TrueType files are
                # large, so they are left out unless asked for.
                fonts_found[rel] = os.path.join(root, name)
                keep = cfg.keep_font_files
            elif ext in AUDIO_EXT:
                audio_found[rel] = data         # converted after the walk (needs the Lua sources)
                keep = False
            elif ext in TRACKER_EXT:
                report.warn("%s: tracker modules (.xm .mod .it .s3m) are not supported; "
                            "convert it to ogg/wav, it is copied as-is" % rel)
            if keep:
                files[rel] = data

    if report.cblocks:
        try:
            inlinec.generate(report.cblocks)        # reports bad exports before compiling
        except inlinec.InlineCError as e:
            raise SystemExit("error: %s" % e)

    stage_audio(game_dir, cfg, audio_found, lua_sources, files, report)

    # Fonts: sizes from lovends.json plus literal sizes in the Lua code.
    used_default, used_files = scan_font_usage(lua_sources)
    charset = font_charset(cfg, [strip_lua_comments(x) for x in lua_sources] + text_sources,
                           report)
    for rel, full in sorted(fonts_found.items()):
        sizes = set(cfg.fonts.get(rel, [])) | used_files.get(rel, set())
        if not sizes:
            sizes = {12}
            report.warn("%s: no sizes found in the code or lovends.json; rendered at 12 px" % rel)
        for size in sorted(sizes):
            data, info = dfnt.render_ttf(full, size, charset)
            files["%s@%d.dfnt" % (rel, size)] = data
            report.add("font  %-36s %d px: %d glyphs, atlas %s, %d B VRAM when loaded"
                       % (rel, size, info["glyphs"], info["atlas"], info["vram"]))
            if info["missing"]:
                report.warn("%s: glyphs missing: %r" % (rel, info["missing"]))
    sizes = set(cfg.default_font_sizes) | used_default
    if charset != dfnt.ASCII:
        # The built-in 12 px font is ASCII-only: ship a 12 px default font with
        # the extra characters too (the runtime prefers it).
        sizes.add(DEFAULT_FONT_SIZE)
    for size in sorted(sizes):
        if size == DEFAULT_FONT_SIZE and charset == dfnt.ASCII:
            continue
        data, info = dfnt.render_ttf(dfnt.DEFAULT_TTF, size, charset)
        files[".lovends/default@%d.dfnt" % size] = data
        report.add("font  %-36s %d px: atlas %s" % ("(default)", size, info["atlas"]))
    for path in used_files:
        if path not in fonts_found:
            report.warn("code uses font %s, which is not in the project" % path)
    return files


def stage_inline_c(rel, data, report):
    """Cuts --[[C blocks out of a Lua file (docs/inline-c.md); they are
    compiled into the runtime instead of being shipped as text."""
    if b"[C" not in data:
        return data
    # latin-1 maps bytes 1:1, so everything outside the blocks is kept exactly
    lua, blocks = inlinec.extract(rel, data.decode("latin-1"))
    if not blocks:
        return data
    for b in blocks:
        b.code = b.code.encode("latin-1").decode("utf-8", errors="replace")
        report.add("c     %-36s line %d: C for module c.%s" % (rel, b.line - 1, b.module))
    report.cblocks += blocks
    return lua.encode("latin-1")


def stage_audio(game_dir, cfg, found, lua_sources, files, report):
    """Convert every audio file (docs/08-audio.md): short sounds to mono WAV,
    long ones to WavPack music streams."""
    if not found:
        return
    hints = audio.scan_source_hints(lua_sources)
    ram = 0
    streams = []
    for rel in sorted(found):
        data = found[rel]
        try:
            res = audio.convert(game_dir, rel, data, cfg.audio, hints)
        except (audio.AudioError, OSError) as e:
            report.warn("%s: not converted (%s); copied as-is, love.audio cannot play it" % (rel, e))
            files[rel] = data
            continue
        report.add(res.line)
        report.has_audio = True
        for w in res.warnings:
            report.warn(w)
        files.update(res.files)
        if (not res.drop_original or cfg.audio.keep_originals) and rel not in res.files:
            files[rel] = data
        ram += res.ram_bytes
        if any(p.endswith(".wv") for p in res.files):
            streams.append(rel)
    if ram > audio.STATIC_TOTAL_WARN:
        report.warn("the sound effects add up to %d KB of RAM if all are loaded at once "
                    "(the Lua heap and the game share 4 MB)" % (ram // 1024))
    if len(streams) > 1:
        report.add("audio %d music files; only one plays at a time" % len(streams))


def make_banner(game_dir, cfg):
    icon_path = os.path.join(game_dir, cfg.icon) if cfg.icon else None
    if icon_path and os.path.exists(icon_path):
        idx, pal = ndsrom.icon_from_image(Image.open(icon_path))
    else:
        idx, pal = ndsrom.icon_from_image(default_icon())
    return ndsrom.make_banner([cfg.title, cfg.subtitle, cfg.author], idx, pal)


def default_icon():
    """A 32x32 pink heart on transparent, drawn without external files."""
    img = Image.new("RGBA", (32, 32), (0, 0, 0, 0))
    px = img.load()
    for y in range(32):
        for x in range(32):
            # implicit heart curve (x^2 + y^2 - 1)^3 - x^2 y^3 <= 0
            u = (x - 15.5) / 12.0
            v = -(y - 14.0) / 12.0
            if (u * u + v * v - 1) ** 3 - u * u * v ** 3 <= 0:
                shade = 200 + int(55 * (1 - (y / 32.0)))
                px[x, y] = (min(255, shade), 70, 140, 255)
    return img


def build(game_dir, runtime_rom, out_path, cfg=None, stage_dir=None):
    cfg = cfg or load_config(game_dir)
    report = Report()
    files = stage(game_dir, cfg, report)
    if stage_dir:
        write_tree(files, stage_dir)
    if report.cblocks:
        lovends_dir = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
        try:
            runtime_rom = inlinec.build_runtime(lovends_dir, game_dir, report.cblocks, report)
        except inlinec.InlineCError as e:
            for line in report.lines:
                print(line)
            raise SystemExit("error: %s" % e)
        report.add("c     runtime with the inline C: %s" % runtime_rom)
    with open(runtime_rom, "rb") as f:
        rom = ndsrom.Rom.parse(f.read())
    if cfg.dsi_only:
        if not rom.twl:
            raise SystemExit("error: --dsi-only needs a runtime ROM with DSi sections; "
                             "%s has none" % os.path.basename(runtime_rom))
        if b"This game needs DSi mode" not in rom.arm9:
            report.warn("%s was built before DSi-only support: the game will not refuse DS "
                        "mode and keeps the 2 MB Lua heap. Rebuild the runtime and package "
                        "again" % os.path.basename(runtime_rom))
        # The runtime refuses to start in DS mode when this file exists;
        # the header's unit code tells DSi-aware loaders (TWiLight Menu++)
        # to start the game in DSi mode.
        files[".lovends/dsi-only"] = b"1\n"
        rom.unit_code = ndsrom.UNIT_DSI_ONLY
        report.add("dsi   DSi-only ROM: refuses DS mode, Lua heap up to ~12 MB")
    banner = make_banner(game_dir, cfg)
    if report.has_audio and b"LNDS-AUDIO-1" not in rom.arm9:
        report.warn("this game has sounds, but %s was built before audio support: its love.audio "
                    "will not work. Rebuild the runtime (install.bat, or runtime/build.sh) and "
                    "package again" % os.path.basename(runtime_rom))
    data = rom.build(files, banner)
    with open(out_path, "wb") as f:
        f.write(data)
    report.add("rom   %s: %d bytes, %d files, title %r" % (out_path, len(data), len(files), cfg.title))
    if report.vram > 256 * 1024:
        report.warn("all images together need %d KB of VRAM; only 256 KB exist, so load "
                    "them per scene" % (report.vram // 1024))
    return report


def write_tree(files, out_dir):
    for path, data in files.items():
        full = os.path.join(out_dir, *path.split("/"))
        os.makedirs(os.path.dirname(full), exist_ok=True)
        with open(full, "wb") as f:
            f.write(data)
