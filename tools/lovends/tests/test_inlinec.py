"""Inline C (--[[C blocks in Lua files) extraction and code generation."""

import os
import shutil
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.join(os.path.dirname(__file__), ".."))
from lnds import inlinec, project  # noqa: E402

RUNTIME_SRC = os.path.join(os.path.dirname(__file__), "..", "..", "..", "runtime", "source")


class Extract(unittest.TestCase):
    def test_block_is_cut_and_lines_kept(self):
        src = "local a = 1\n--[[C\nexport int f(int x) { return x; }\n]]\nlocal b = 2\n"
        lua, blocks = inlinec.extract("main.lua", src)
        self.assertEqual(lua.count("\n"), src.count("\n"))
        self.assertEqual(lua.splitlines()[4], "local b = 2")
        self.assertEqual(len(blocks), 1)
        self.assertEqual(blocks[0].module, "main")
        self.assertEqual(blocks[0].line, 3)

    def test_module_names(self):
        self.assertEqual(inlinec.module_name("main.lua"), "main")
        self.assertEqual(inlinec.module_name("lib/vec.lua"), "lib.vec")
        self.assertEqual(inlinec.module_name("lib/init.lua"), "lib")
        _, blocks = inlinec.extract("a.lua", "--[[C fastmath\nexport int f(void) { return 1; }\n]]")
        self.assertEqual(blocks[0].module, "fastmath")

    def test_level_brackets_allow_double_bracket_in_c(self):
        src = "--[==[C\nexport int f(int i) { int a[2] = {0, 1}; int b[2] = {1, 0}; return a[b[i]]; }\n]==]\n"
        lua, blocks = inlinec.extract("main.lua", src)
        self.assertIn("a[b[i]]", blocks[0].code)
        self.assertEqual(lua.strip(), "")

    def test_ordinary_comments_are_left_alone(self):
        src = "--[[Comment\n]]\n--[[C is fun]]\n-- [[C\n"
        lua, blocks = inlinec.extract("main.lua", src)
        self.assertEqual(blocks, [])
        self.assertEqual(lua, src)


class Generate(unittest.TestCase):
    def gen(self, code, path="main.lua"):
        _, blocks = inlinec.extract(path, "--[[C\n" + code + "\n]]\n")
        return inlinec.generate(blocks)

    def test_wrappers(self):
        files = self.gen("export float f(int a, double b, bool c, const char *s) { return 0; }\n"
                         "export void g(void) {}\n"
                         "export int raw(lua_State *L) { return 0; }\n"
                         "static int helper(int x) { return x; }\n")
        c = files["lnds_cmod_main.c"]
        self.assertIn("static float f(int a", c)
        self.assertIn("int a1 = (int)luaL_checkinteger(L, 1);", c)
        self.assertIn("double a2 = (double)luaL_checknumber(L, 2);", c)
        self.assertIn("bool a3 = lua_toboolean(L, 3);", c)
        self.assertIn("const char *a4 = luaL_checkstring(L, 4);", c)
        self.assertIn("lua_pushnumber(L, (lua_Number)f(a1, a2, a3, a4));", c)
        self.assertIn('{"raw", raw}', c)
        self.assertNotIn('"helper"', c)
        self.assertIn('lua_setfield(L, -2, "c.main");', files["lnds_cmods.c"])

    def test_unsupported_type(self):
        with self.assertRaisesRegex(inlinec.InlineCError, r"main.lua:2: type 'int \*'"):
            self.gen("export int f(int *p) { return 0; }")

    def test_no_exports(self):
        with self.assertRaisesRegex(inlinec.InlineCError, "exports no functions"):
            self.gen("static int f(void) { return 0; }")

    def test_blocks_of_one_module_are_merged(self):
        _, b1 = inlinec.extract("main.lua", "--[[C m\nexport int f(void) { return 1; }\n]]")
        _, b2 = inlinec.extract("other.lua", "--[[C m\nexport int g(void) { return 2; }\n]]")
        files = inlinec.generate(b1 + b2)
        self.assertEqual(sorted(files), ["lnds_cmod_m.c", "lnds_cmods.c"])
        self.assertIn('#line 2 "other.lua"', files["lnds_cmod_m.c"])

    @unittest.skipUnless(shutil.which("cc"), "no C compiler")
    def test_compile_errors_point_into_the_lua_file(self):
        files = self.gen("export int f(int x)\n{\n    return x +;\n}")
        d = tempfile.mkdtemp()
        try:
            for name, text in files.items():
                with open(os.path.join(d, name), "w") as f:
                    f.write(text)
            p = subprocess.run(["cc", "-fsyntax-only", "-I", RUNTIME_SRC,
                                os.path.join(d, "lnds_cmod_main.c")],
                               stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
            self.assertNotEqual(p.returncode, 0)
            self.assertIn("main.lua:4:", p.stdout.decode())
        finally:
            shutil.rmtree(d)


class Stage(unittest.TestCase):
    def test_stage_strips_blocks(self):
        d = tempfile.mkdtemp()
        try:
            with open(os.path.join(d, "main.lua"), "w") as f:
                f.write("--[[C\nexport int f(void) { return 1; }\n]]\nprint(1)\n")
            report = project.Report()
            files = project.stage(d, None, report)
            self.assertEqual(files["main.lua"], b"\n\n\nprint(1)\n")
            self.assertEqual(len(report.cblocks), 1)
        finally:
            shutil.rmtree(d)


if __name__ == "__main__":
    unittest.main()
