-- love.event: push/poll ordering and values.
local T = require("tlib")
local t = {}

function t.push_poll_fifo()
    love.event.clear()
    local tbl = {}
    love.event.push("custom", 1, "two", tbl, nil, true)
    love.event.push("second")
    local seen = {}
    for name, a, b, c, d, e in love.event.poll() do
        seen[#seen + 1] = { name, a, b, c, d, e }
    end
    T.eq(#seen, 2, "two events")
    T.eq(seen[1][1], "custom", "first name")
    T.eq(seen[1][2], 1, "number arg"); T.eq(seen[1][3], "two", "string arg")
    T.eq(seen[1][4], tbl, "table arg kept by reference")
    T.eq(seen[1][5], nil, "nil arg"); T.eq(seen[1][6], true, "boolean arg")
    T.eq(seen[2][1], "second", "second name")
end

function t.queue_overflow_reports()
    love.event.clear()
    local accepted = 0
    for _ = 1, 100 do
        if love.event.push("x") then accepted = accepted + 1 end
    end
    T.eq(accepted, 64, "ring holds 64 events")
    love.event.clear()
    T.eq(love.event.poll()(), nil, "clear empties the queue")
end

function t.too_many_args()
    T.errors(function() love.event.push("a", 1, 2, 3, 4, 5, 6, 7) end, "at most 6", "7 args")
end

-- Runs after a frame of love.run: pushed events reach love.handlers.
local got
local t_after = {}
function t_after.custom_event_reaches_handler()
    T.eq(got, "ping", "love.handlers.myevent ran during love.run")
end
t.after_frame = t_after

-- Called by main.lua after all suites ran (they clear the queue).
function t.arm()
    love.handlers.myevent = function(v) got = v end
    love.event.push("myevent", "ping")
end

return t
