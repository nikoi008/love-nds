-- Inline C example and test (docs/inline-c.md).
--
-- The --[[C block below is C, not Lua. lovends cuts it out when the game is
-- packaged, compiles it into the runtime with BlocksDS, and the functions
-- marked `export` become the module c.main (named after this file).
--
--   build.bat tests\inlinec        (needs BlocksDS, see the docs page)

--[[C
// Counts the steps of the 3x+1 sequence for every start value up to
// `limit`: a tight integer loop, the kind of work C does much faster.
export int collatz_total(int limit)
{
    int total = 0;
    for (int n = 1; n <= limit; n++)
    {
        uint32_t x = (uint32_t)n;
        while (x != 1)
        {
            x = (x & 1) ? 3 * x + 1 : x >> 1;
            total++;
        }
    }
    return total;
}

export float length(float x, float y)
{
    return sqrtf(x * x + y * y);
}

export bool is_even(int n)
{
    return (n & 1) == 0;
}

export const char *where(void)
{
#ifdef __NDS__
    return "C on the DS (ARM9)";
#else
    return "C in the host test build";
#endif
}

// Full control: a function taking the lua_State gets the Lua C API.
// sum(t) adds up the numbers in an array.
export int sum(lua_State *L)
{
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_Integer n = luaL_len(L, 1);
    lua_Number s = 0;
    for (lua_Integer i = 1; i <= n; i++)
    {
        lua_rawgeti(L, 1, i);
        s += lua_tonumber(L, -1);
        lua_pop(L, 1);
    }
    lua_pushnumber(L, s);
    return 1;
}
]]

-- In LÖVE on a PC there is no C module: fall back to Lua there.
local ok, c = pcall(require, "c.main")
if not ok then c = nil end

local function collatz_total_lua(limit)
    local total = 0
    for n = 1, limit do
        local x = n
        while x ~= 1 do
            if x % 2 == 1 then x = 3 * x + 1 else x = x // 2 end
            total = total + 1
        end
    end
    return total
end

local LIMIT = 100
local frames, lua_time, c_time = 0, 0, 0
local lua_result, c_result = 0, 0

local function selftest()
    print("inline C: " .. c.where())
    print(("inline C: collatz_total(%d) lua=%d c=%d"):format(LIMIT, collatz_total_lua(LIMIT),
        c.collatz_total(LIMIT)))
    print("inline C: length(3, 4) = " .. c.length(3, 4))
    print("inline C: is_even(10) = " .. tostring(c.is_even(10)) .. ", is_even(7) = " .. tostring(c.is_even(7)))
    print("inline C: sum({1, 2, 3.5}) = " .. c.sum({1, 2, 3.5}))
    local _, err = pcall(c.length, "x", 1)
    print("inline C: bad argument gives: " .. tostring(err))
    local same = collatz_total_lua(LIMIT) == c.collatz_total(LIMIT) and c.length(3, 4) == 5
        and c.is_even(10) and not c.is_even(7) and c.sum({1, 2, 3.5}) == 6.5
        and tostring(err):find("number expected") ~= nil
    print("inline C: " .. (same and "all checks passed" or "CHECKS FAILED"))
end

function love.load()
    if c then selftest() end
end

function love.update(dt)
    frames = frames + 1
    local t0 = love.timer.getTime()
    lua_result = collatz_total_lua(LIMIT)
    local t1 = love.timer.getTime()
    if c then c_result = c.collatz_total(LIMIT) end
    local t2 = love.timer.getTime()
    lua_time = lua_time + (t1 - t0)
    c_time = c_time + (t2 - t1)
end

function love.draw()
    love.graphics.print("Inline C example", 8, 8)
    if not c then
        love.graphics.print("No C module: build with lovends\nand BlocksDS.", 8, 32)
        return
    end
    love.graphics.print(c.where(), 8, 28)
    love.graphics.print(("3x+1 steps for 1..%d, every frame:"):format(LIMIT), 8, 56)
    love.graphics.print(("Lua: %d  %.0f us/frame"):format(lua_result, lua_time / frames * 1e6), 8, 76)
    love.graphics.print(("C:   %d  %.0f us/frame"):format(c_result, c_time / frames * 1e6), 8, 96)
    if c_time > 0 then
        love.graphics.print(("C is %.0fx faster"):format(lua_time / c_time), 8, 120)
    end
end
