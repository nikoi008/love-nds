"""Inline C in Lua files (docs/inline-c.md).

A game's .lua files may contain C in long comments:

    --[[C
    export int add(int a, int b) { return a + b; }
    ]]

    local c = require("c.main")         -- module named after the file
    print(c.add(2, 3))

At package time lovends cuts the blocks out of the Lua files, generates one C
file per module (with Lua wrappers for the `export` functions), compiles them
into the ARM9 runtime with BlocksDS and packages the game into that ROM.
The DS itself never compiles anything.
"""

import hashlib
import os
import re
import shutil
import subprocess

# --[[C            module named after the file (main.lua -> c.main)
# --[==[C name     module c.name; use =-levels when the C contains "]]"
_BLOCK = re.compile(r"^([ \t]*)--\[(=*)\[C(?:[ \t]+([A-Za-z_][\w.]*))?[ \t]*\r?\n(.*?)\]\2\]",
                    re.S | re.M)
_EXPORT = re.compile(r"^([ \t]*)export([ \t]+)([^;{}()]*?)\b([A-Za-z_]\w*)\s*\(([^()]*)\)\s*\{",
                     re.M)

# C type (const removed, spaces normalised) -> (kind, C cast)
INT_TYPES = {"int", "unsigned", "unsigned int", "short", "unsigned short", "long",
             "unsigned long", "char", "signed char", "unsigned char",
             "int8_t", "uint8_t", "int16_t", "uint16_t", "int32_t", "uint32_t",
             "size_t", "lua_Integer"}
NUM_TYPES = {"float", "double", "lua_Number"}


class InlineCError(Exception):
    pass


class Block:
    def __init__(self, path, line, module, code):
        self.path = path            # game-relative .lua path
        self.line = line            # 1-based line of the first C line
        self.module = module
        self.code = code


class Export:
    def __init__(self, name, ret, params, path, line):
        self.name, self.ret, self.params = name, ret, params
        self.path, self.line = path, line


def module_name(rel_path):
    """main.lua -> main, lib/vec.lua -> lib.vec, lib/init.lua -> lib."""
    name = rel_path[:-4] if rel_path.endswith(".lua") else rel_path
    name = name.replace("/", ".")
    if name.endswith(".init"):
        name = name[:-5]
    return name


def extract(rel_path, src):
    """Returns (lua source without the C, [Block]). Each block is replaced by
    the same number of empty lines, so Lua line numbers do not change."""
    blocks = []

    def repl(m):
        start_line = src.count("\n", 0, m.start()) + 1
        name = m.group(3) or module_name(rel_path)
        code = m.group(4)
        blocks.append(Block(rel_path, start_line + 1, name, code))
        return "\n" * m.group(0).count("\n")

    out = _BLOCK.sub(repl, src)
    return out, blocks


def _norm_type(t):
    t = re.sub(r"\bconst\b", " ", t)
    t = re.sub(r"\s*\*\s*", "*", t)
    return " ".join(t.split())


def _kind(ctype, where, is_return=False):
    t = _norm_type(ctype)
    if t in INT_TYPES:
        return "int"
    if t in NUM_TYPES:
        return "num"
    if t == "bool":
        return "bool"
    if t == "char*":
        return "str"
    if is_return and t == "void":
        return "void"
    raise InlineCError("%s: type %r is not supported for exported functions; use int, float, "
                       "double, bool, const char *, or write it as int f(lua_State *L)"
                       % (where, ctype.strip()))


def _split_param(p, where):
    p = p.strip()
    m = re.match(r"^(.*?)([A-Za-z_]\w*)$", p)
    if not m or not m.group(1).strip():
        raise InlineCError("%s: parameter %r needs a type and a name" % (where, p))
    return m.group(1), m.group(2)


def find_exports(block):
    """Parses `export` function definitions. Returns (code with export ->
    static, [Export])."""
    exports = []

    def repl(m):
        line = block.line + block.code.count("\n", 0, m.start())
        where = "%s:%d" % (block.path, line)
        ret, name, params = m.group(3), m.group(4), m.group(5).strip()
        if _norm_type(ret) == "int" and re.fullmatch(r"lua_State\s*\*\s*\w+", params):
            exports.append(Export(name, "raw", [], block.path, line))
        else:
            kinds = []
            if params not in ("", "void"):
                for p in params.split(","):
                    ptype, _ = _split_param(p, where)
                    kinds.append((_kind(ptype, where), _norm_type(ptype)))
            exports.append(Export(name, (_kind(ret, where, True), _norm_type(ret)), kinds,
                                  block.path, line))
        # same length, so columns in compiler messages stay right
        return m.group(0).replace("export" + m.group(2), "static" + m.group(2), 1)

    code = _EXPORT.sub(repl, block.code)
    return code, exports


def _c_ident(name):
    return re.sub(r"\W", "_", name)


def _wrapper(e):
    w = "lnds_c_%s" % e.name
    if e.ret == "raw":
        return None
    lines = ["static int %s(lua_State *L)" % w, "{"]
    args = []
    for i, (kind, ctype) in enumerate(e.params, 1):
        if kind == "int":
            lines.append("    %s a%d = (%s)luaL_checkinteger(L, %d);" % (ctype, i, ctype, i))
        elif kind == "num":
            lines.append("    %s a%d = (%s)luaL_checknumber(L, %d);" % (ctype, i, ctype, i))
        elif kind == "bool":
            lines.append("    bool a%d = lua_toboolean(L, %d);" % (i, i))
        else:
            lines.append("    const char *a%d = luaL_checkstring(L, %d);" % (i, i))
        args.append("a%d" % i)
    call = "%s(%s)" % (e.name, ", ".join(args))
    kind, ctype = e.ret
    if kind == "void":
        lines += ["    %s;" % call, "    return 0;"]
    elif kind == "int":
        lines += ["    lua_pushinteger(L, (lua_Integer)%s);" % call, "    return 1;"]
    elif kind == "num":
        lines += ["    lua_pushnumber(L, (lua_Number)%s);" % call, "    return 1;"]
    elif kind == "bool":
        lines += ["    lua_pushboolean(L, %s ? 1 : 0);" % call, "    return 1;"]
    else:
        lines += ["    lua_pushstring(L, %s);" % call, "    return 1;"]
    lines.append("}")
    return "\n".join(lines)


def generate(blocks):
    """Returns {file name: C source} for the blocks: one file per module and
    lnds_cmods.c, which adds every module to package.preload as c.<name>."""
    modules = {}
    for b in blocks:
        modules.setdefault(b.module, []).append(b)
    files = {}
    openers = []
    for name in sorted(modules):
        ident = _c_ident(name)
        parts = ["// Generated by lovends from the inline C in %s. Do not edit: change the .lua file."
                 % ", ".join(sorted({b.path for b in modules[name]})),
                 '#include "lnds/inlinec.h"', ""]
        exports = []
        for b in modules[name]:
            code, ex = find_exports(b)
            exports += ex
            parts.append('#line %d "%s"' % (b.line, b.path))
            parts.append(code)
        if not exports:
            raise InlineCError("%s: the C for module c.%s exports no functions (write `export` "
                               "before a function definition)" % (modules[name][0].path, name))
        seen = {}
        for e in exports:
            if e.name in seen:
                raise InlineCError("%s:%d: %s is exported twice in c.%s"
                                   % (e.path, e.line, e.name, name))
            seen[e.name] = e
        gen = "lnds_cmod_%s.c" % ident
        # lines so far, plus this directive: the next line is number n + 2
        parts.append('#line %d "%s"' % ("\n".join(parts).count("\n") + 3, gen))
        for e in exports:
            w = _wrapper(e)
            if w:
                parts += [w, ""]
        parts.append("static const luaL_Reg lnds_c_fns[] = {")
        for e in exports:
            parts.append('    {"%s", %s},' % (e.name, e.name if e.ret == "raw" else "lnds_c_" + e.name))
        parts += ["    {NULL, NULL}", "};", "",
                  "int lnds_cmod_open_%s(lua_State *L)" % ident, "{",
                  "    luaL_newlib(L, lnds_c_fns);", "    return 1;", "}", ""]
        files[gen] = "\n".join(parts)
        openers.append((name, ident))
    reg = ["// Generated by lovends: the game's inline C modules.",
           '#include "lnds/inlinec.h"', ""]
    reg += ["int lnds_cmod_open_%s(lua_State *L);" % i for _, i in openers]
    reg += ["", "void lnds_open_cmods(lua_State *L)", "{",
            "    luaL_getsubtable(L, LUA_REGISTRYINDEX, LUA_PRELOAD_TABLE);"]
    for name, ident in openers:
        reg += ["    lua_pushcfunction(L, lnds_cmod_open_%s);" % ident,
                '    lua_setfield(L, -2, "c.%s");' % name]
    reg += ["    lua_pop(L, 1);", "}", ""]
    files["lnds_cmods.c"] = "\n".join(reg)
    return files


def write_sources(blocks, out_dir):
    """Writes the generated C into out_dir (replacing older generated files)
    and returns the file names. Unchanged files keep their time stamps, so
    make does not recompile them."""
    files = generate(blocks)
    os.makedirs(out_dir, exist_ok=True)
    for old in os.listdir(out_dir):
        if old.endswith(".c") and old not in files:
            os.remove(os.path.join(out_dir, old))
    for name, text in files.items():
        path = os.path.join(out_dir, name)
        data = text.encode("utf-8")
        if os.path.exists(path):
            with open(path, "rb") as f:
                if f.read() == data:
                    continue
        with open(path, "wb") as f:
            f.write(data)
    return sorted(files)


# --- building the runtime with the game's C -----------------------------------

def runtime_source_dir(lovends_dir):
    d = os.path.normpath(os.path.join(lovends_dir, "..", "..", "runtime"))
    return d if os.path.exists(os.path.join(d, "Makefile")) else None


def _to_msys(path):
    full = os.path.abspath(path)
    if len(full) > 1 and full[1] == ":":
        return "/" + full[0].lower() + full[2:].replace("\\", "/")
    return full.replace("\\", "/")


def find_shell():
    """The bash that runs runtime/build.sh: MSYS2's on Windows (MSYS2_ROOT or
    C:\\msys64, as install.bat), the system one elsewhere."""
    if os.name == "nt":
        root = os.environ.get("MSYS2_ROOT", r"C:\msys64")
        bash = os.path.join(root, "usr", "bin", "bash.exe")
        core = os.path.join(root, "opt", "wonderful", "thirdparty", "blocksds", "core")
        if os.path.exists(bash) and os.path.isdir(core):
            return [bash, "-lc"], core
        return None, core
    wonderful = os.environ.get("WONDERFUL_TOOLCHAIN", "/opt/wonderful")
    core = os.environ.get("BLOCKSDS", os.path.join(wonderful, "thirdparty", "blocksds", "core"))
    bash = shutil.which("bash")
    if bash and os.path.isdir(core):
        return [bash, "-c"], core
    return None, core


def build_runtime(lovends_dir, game_dir, blocks, report):
    """Compiles the blocks into the runtime with BlocksDS. Returns the path of
    the new runtime ROM; raises InlineCError with a readable message."""
    rt = runtime_source_dir(lovends_dir)
    if rt is None:
        raise InlineCError("inline C needs the love-nds runtime sources (runtime/ next to tools/), "
                           "and these were not found")
    shell, core = find_shell()
    if shell is None:
        raise InlineCError("inline C is compiled with BlocksDS, which was not found (looked in %s). "
                           "Install it (https://blocksds.skylyrac.net/docs/setup/) or remove the "
                           "--[[C blocks" % core)
    game_abs = os.path.abspath(game_dir)
    tag = re.sub(r"[^A-Za-z0-9_-]", "_", os.path.basename(game_abs)) + "-" + \
        hashlib.sha1(game_abs.encode("utf-8")).hexdigest()[:8]
    rel = "build/cmod/" + tag
    out_dir = os.path.join(rt, "build", "cmod", tag)
    write_sources(blocks, os.path.join(out_dir, "src"))
    cmd = "bash '%s/build.sh' CMOD_DIR=%s" % (_to_msys(rt), rel)
    report.add("c     compiling the inline C into the runtime (BlocksDS); the first time "
               "builds the whole runtime")
    proc = subprocess.run(shell + [cmd], stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    out = proc.stdout.decode("utf-8", errors="replace")
    rom = os.path.join(out_dir, "runtime.nds")
    if proc.returncode != 0 or not os.path.exists(rom):
        msgs = [ln for ln in out.splitlines() if "error" in ln or "warning" in ln
                or "undefined reference" in ln or "note:" in ln]
        raise InlineCError("the inline C did not compile:\n" + "\n".join(msgs or out.splitlines()[-30:]))
    for ln in out.splitlines():
        if "warning:" in ln:
            report.warn(ln.strip())
    return rom
