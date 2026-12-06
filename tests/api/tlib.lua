-- Minimal test library for the love-nds API suite.
local T = {}

local passed, failed = 0, 0
local failures = {}
local current = "?"

local function fmt(v)
    if type(v) == "string" then return string.format("%q", v) end
    return tostring(v)
end

local function fail(msg, level)
    error({ tlib_failure = msg }, (level or 1) + 1)
end

function T.eq(got, want, what)
    if got ~= want then
        fail(string.format("%s: got %s, want %s", what or "value", fmt(got), fmt(want)), 2)
    end
end

function T.near(got, want, eps, what)
    if type(got) ~= "number" or math.abs(got - want) > (eps or 1e-4) then
        fail(string.format("%s: got %s, want %s +- %s", what or "value", fmt(got), fmt(want), fmt(eps or 1e-4)), 2)
    end
end

function T.ok(v, what)
    if not v then fail((what or "condition") .. " is false", 2) end
end

-- fn must raise an error whose message contains `pattern` (plain text).
function T.errors(fn, pattern, what)
    local ok, err = pcall(fn)
    if ok then fail((what or "call") .. " did not raise an error", 2) end
    err = tostring(type(err) == "table" and err.tlib_failure or err)
    if pattern and not err:find(pattern, 1, true) then
        fail(string.format("%s: error %q does not mention %q", what or "call", err, pattern), 2)
    end
end

function T.run_suite(name, tests)
    local names = {}
    for k in pairs(tests) do
        if type(tests[k]) == "function" and k ~= "arm" then names[#names + 1] = k end
    end
    table.sort(names)
    for _, k in ipairs(names) do
        current = name .. "." .. k
        local ok, err = pcall(tests[k])
        if ok then
            passed = passed + 1
        else
            failed = failed + 1
            local msg = type(err) == "table" and err.tlib_failure or tostring(err)
            failures[#failures + 1] = current .. ": " .. msg
            print("FAIL " .. current .. ": " .. msg)
        end
    end
end

function T.failed() return failed end

function T.summary()
    local lines = { string.format("API tests: %d passed, %d failed", passed, failed) }
    for i = 1, math.min(#failures, 12) do lines[#lines + 1] = failures[i] end
    return table.concat(lines, "\n")
end

return T
