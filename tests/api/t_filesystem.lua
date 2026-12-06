-- love.filesystem over the packaged game files (fixtures in data/).
local T = require("tlib")
local fs = love.filesystem
local t = {}

function t.read_whole_and_partial()
    local s, n = fs.read("data/hello.txt")
    T.eq(s, "hello\nworld\r\nlast", "contents")
    T.eq(n, 17, "size")
    T.eq((fs.read("data/hello.txt", 5)), "hello", "partial")
    T.eq((fs.read("string", "data/hello.txt", 2)), "he", "container form")
    local none, err = fs.read("data/missing.txt")
    T.eq(none, nil, "missing file")
    T.ok(err:find("missing.txt", 1, true), "error names the file")
    T.errors(function() fs.read("data", "data/hello.txt") end, "FileData", "data container")
end

function t.lines_strip_endings()
    local got = {}
    for line in fs.lines("data/hello.txt") do got[#got + 1] = line end
    T.eq(table.concat(got, "|"), "hello|world|last", "lines")
    T.errors(function() fs.lines("nope.txt") end, "nope.txt", "lines on a missing file")
end

function t.get_info()
    local i = fs.getInfo("data/hello.txt")
    T.eq(i.type, "file", "type"); T.eq(i.size, 17, "size")
    T.eq(fs.getInfo("data").type, "directory", "directory")
    T.eq(fs.getInfo("data/hello.txt", "directory"), nil, "type filter")
    T.eq(fs.getInfo("nothing"), nil, "missing")
    local tbl = {}
    T.eq(fs.getInfo("data/hello.txt", tbl), tbl, "fills the given table")
    T.eq(fs.getInfo("/data/./hello.txt").type, "file", "path normalisation")
    T.eq(fs.getInfo("../main.lua"), nil, "'..' is rejected")
end

function t.legacy_queries()
    T.ok(fs.exists("main.lua"), "exists")
    T.ok(fs.isFile("main.lua"), "isFile")
    T.ok(fs.isDirectory("data"), "isDirectory")
    T.eq(fs.getSize("data/hello.txt"), 17, "getSize")
end

function t.directory_items_sorted()
    local items = fs.getDirectoryItems("data")
    T.eq(table.concat(items, ","), "hello.txt,sub", "items")
    T.eq(#fs.getDirectoryItems("does-not-exist"), 0, "missing directory")
end

function t.require_and_load()
    local mod = require("data.sub.mod")
    T.eq(mod.answer, 42, "require dotted module")
    T.eq(require("data.sub"), "init loaded", "?/init.lua")
    local chunk = fs.load("data/sub/mod.lua")
    T.eq(chunk().answer, 42, "load")
    local ok, err = fs.load("data/missing.lua")
    T.eq(ok, nil, "load missing")
    T.ok(type(err) == "string", "load error")
    local ok2, err2 = pcall(require, "data.nothere")
    T.ok(not ok2 and err2:find("data/nothere.lua", 1, true), "require error lists the tried path")
end

function t.error_locations_use_game_paths()
    local ok, err = pcall(require, "data.sub.bad")
    T.ok(not ok, "bad module fails")
    T.ok(err:find("data/sub/bad.lua:2:", 1, true), "syntax error location: " .. tostring(err))
end

function t.newfile_reads()
    local f = fs.newFile("data/hello.txt", "r")
    T.eq(f:getSize(), 17, "size")
    T.eq(f:read(5), "hello", "read 5")
    T.eq(f:tell(), 5, "tell")
    T.ok(not f:isEOF(), "not eof")
    f:seek(0)
    T.eq(f:read(), "hello\nworld\r\nlast", "read all")
    T.ok(f:isEOF(), "eof")
    f:close()
    local w, err = f:open("x")
    T.eq(w, false, "invalid mode refused")
    T.ok(err:find("mode", 1, true), "message")
end

-- Saving needs the SD card (on the DS) or the -w directory (host). Without
-- it every write fails softly, as in LÖVE.
local has_sd = fs.getSaveDirectory() ~= ""

function t.saving_fails_softly_without_sd()
    if has_sd then return end
    local ok, err = fs.write("save.txt", "x")
    T.eq(ok, false, "write returns false")
    T.eq(type(err), "string", "with a message")
    local f = fs.newFile("save.txt", "w")
    T.eq(f, nil, "newFile in write mode fails")
end

function t.save_write_read_append_remove()
    if not has_sd then return end
    fs.setIdentity("lnds-test")
    T.ok(fs.getSaveDirectory():find("lnds-test", 1, true), "save dir has the identity")
    T.eq(fs.getInfo("t_save.txt"), nil, "starts absent")
    T.eq(fs.write("t_save.txt", "hello"), true, "write")
    T.eq(fs.read("t_save.txt"), "hello", "read back")
    T.eq(fs.getInfo("t_save.txt").size, 5, "size")
    T.eq(fs.append("t_save.txt", " world"), true, "append")
    T.eq(fs.read("t_save.txt"), "hello world", "appended")
    T.eq(fs.write("t_save.txt", "abcdef", 3), true, "write with size")
    T.eq(fs.read("t_save.txt"), "abc", "truncated and sized")
    T.eq(fs.remove("t_save.txt"), true, "remove")
    T.eq(fs.getInfo("t_save.txt"), nil, "gone")
    local ok, err = fs.remove("t_save.txt")
    T.eq(ok, false, "removing a missing file fails"); T.eq(type(err), "string", "message")
end

function t.save_directories_and_listing()
    if not has_sd then return end
    fs.setIdentity("lnds-test")
    T.eq(fs.createDirectory("slots/a"), true, "mkdir -p")
    T.ok(fs.isDirectory("slots/a"), "isDirectory")
    T.eq(fs.write("slots/a/s1.dat", "1"), true, "write into it")
    T.eq(fs.write("slots/b/s2.dat", "2"), true, "write creates parents")
    local list = fs.getDirectoryItems("slots")
    T.eq(table.concat(list, ","), "a,b", "listing is sorted")
    local data = fs.getDirectoryItems("data")
    T.ok(#data > 0, "game files still listed")
    local ok = fs.remove("slots")
    T.eq(ok, false, "non-empty directory is not removed")
    T.eq(fs.remove("slots/a/s1.dat"), true); T.eq(fs.remove("slots/a"), true)
    T.eq(fs.remove("slots/b/s2.dat"), true); T.eq(fs.remove("slots/b"), true)
    T.eq(fs.remove("slots"), true, "empty directory removed")
    T.eq(fs.write("../escape.txt", "x"), false, "'..' is rejected")
end

function t.save_overrides_game_file()
    if not has_sd then return end
    fs.setIdentity("lnds-test")
    T.eq(fs.write("data/hello.txt", "mine"), true, "write over a packaged name")
    T.eq(fs.read("data/hello.txt"), "mine", "save dir wins")
    T.eq(fs.remove("data/hello.txt"), true)
    T.eq(fs.remove("data"), true)
    T.eq(fs.read("data/hello.txt"), "hello\nworld\r\nlast", "packaged file visible again")
end

function t.newfile_write_modes()
    if not has_sd then return end
    fs.setIdentity("lnds-test")
    local f = assert(fs.newFile("t_file.txt", "w"))
    T.eq(f:write("one\n"), true, "write")
    T.eq(f:write("two\n"), true, "write again")
    T.eq(f:close(), true, "close flushes")
    T.eq(fs.read("t_file.txt"), "one\ntwo\n", "contents")
    local g = assert(fs.newFile("t_file.txt", "a"))
    g:write("three\n"); g:close()
    local got = {}
    for l in fs.lines("t_file.txt") do got[#got + 1] = l end
    T.eq(table.concat(got, "|"), "one|two|three", "appended")
    local r = fs.newFile("t_file.txt", "r")
    local ok = r:write("x")
    T.eq(ok, false, "cannot write in read mode")
    T.eq(fs.remove("t_file.txt"), true)
end

function t.identity()
    fs.setIdentity("mygame")
    T.eq(fs.getIdentity(), "mygame", "identity")
    T.eq(fs.isFused(), true, "fused")
end

return t
