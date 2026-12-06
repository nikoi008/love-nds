-- Lua 5.1 / LuaJIT compatibility (prelude shims and the two Lua core patches).
local T = require("tlib")
local t = {}

function t.unpack_and_friends()
    T.eq(select("#", unpack({ 1, 2, 3 })), 3, "unpack")
    T.eq(loadstring("return 1 + 1")(), 2, "loadstring")
    T.eq(table.getn({ 1, 2 }), 2, "table.getn")
    T.eq(table.maxn({ [1] = 1, [7] = 2 }), 7, "table.maxn")
    T.eq(math.pow(2, 10), 1024, "math.pow")
    T.eq(math.mod(7, 3), 1, "math.mod")
    T.near(math.atan2(1, 1), math.pi / 4, 1e-6, "math.atan2")
    T.near(math.log10(1000), 3, 1e-5, "math.log10")
    local m, e = math.frexp(8)
    T.near(m, 0.5, 1e-6, "frexp mantissa")
    T.eq(e, 4, "frexp exponent")
    T.near(math.ldexp(0.5, 4), 8, 1e-6, "ldexp")
end

function t.tostring_integral_floats_like_luajit()
    T.eq(tostring(10 / 2), "5", "tostring(10/2)")
    T.eq("score " .. 3.0, "score 3", "concat 3.0")
    T.eq(tostring(2.5), "2.5", "tostring(2.5)")
    T.eq(math.type(10 / 2), "float", "still a float")
end

function t.format_d_truncates_floats()
    T.eq(string.format("%d", 3.7), "3", "%d 3.7")
    T.eq(string.format("%d", -3.7), "-3", "%d -3.7")
    T.eq(string.format("%03d", 5.0), "005", "%03d 5.0")
    T.eq(string.format("%x", 255.9), "ff", "%x 255.9")
end

function t.bit_library()
    T.eq(bit.band(0xff, 0x0f), 0x0f, "band")
    T.eq(bit.bor(1, 2, 4), 7, "bor")
    T.eq(bit.bxor(5, 1), 4, "bxor")
    T.eq(bit.bnot(0), -1, "bnot")
    T.eq(bit.lshift(1, 31), -2147483648, "lshift wraps to int32")
    T.eq(bit.rshift(-1, 28), 15, "rshift is logical")
    T.eq(bit.arshift(-16, 2), -4, "arshift")
    T.eq(bit.rol(0x80000001, 1), 3, "rol")
    T.eq(bit.ror(3, 1), -2147483647, "ror")
    T.eq(bit.tohex(255), "000000ff", "tohex")
    T.eq(bit.tohex(-1, -4), "FFFF", "tohex upper")
    T.eq(bit.bswap(0x12345678), 0x78563412, "bswap")
    -- 2^32 + 512 is exactly representable in float32 (Lua numbers here).
    T.eq(bit.tobit(4294967808), 512, "tobit wraps modulo 2^32")
    T.eq(bit.tobit(2147483648), -2147483648, "tobit to signed")
    T.eq(require("bit"), bit, "require('bit')")
end

function t.setfenv_getfenv()
    local env = { x = 42 }
    local f = load("return x")
    setfenv(f, env)
    T.eq(f(), 42, "setfenv")
    T.eq(getfenv(f), env, "getfenv")
    T.eq(getfenv(0), _G, "getfenv(0)")
end

function t.require_love_modules()
    T.eq(require("love.graphics"), love.graphics, "love.graphics")
    T.eq(require("love"), love, "love")
    T.eq(require("utf8").char(72, 105), "Hi", "utf8")
    T.errors(function() require("ffi") end, "ffi", "require ffi")
end

function t.versions()
    T.eq(love._version, "11.5", "love._version")
    local major, minor = love.getVersion()
    T.eq(major * 100 + minor, 1105, "getVersion")
    T.ok(love.isVersionCompatible("11.4"), "11.4 compatible")
    T.ok(not love.isVersionCompatible("0.10.2"), "0.10 not compatible")
    T.eq(_VERSION, "Lua 5.4", "_VERSION")
end

return t
