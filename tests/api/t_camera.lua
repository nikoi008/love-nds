-- love.nds.camera (a love-nds extension). In the host build the camera is
-- simulated (colour bars and a moving square); no real camera is used.
local T = require("tlib")
local cam = love.nds.camera
local t = {}

function t.closed_state()
    T.eq(type(cam), "table", "love.nds.camera exists")
    T.ok(cam.isAvailable(), "available in the host build")
    T.ok(not cam.isOpen(), "closed")
    T.ok(not cam.isRunning(), "not running")
    T.eq(cam.getCanvas(), nil, "no canvas")
    T.eq(cam.getCamera(), nil, "no camera")
    T.ok(not cam.select("inner"), "select needs open")
    T.errors(function() cam.open("front") end, "invalid option", "bad camera name")
end

function t.open_select_stop_close()
    local c = assert(cam.open("inner"))
    T.eq(c:type(), "Canvas", "open returns a Canvas")
    T.eq(c:getWidth() .. "x" .. c:getHeight(), "256x192", "size")
    T.ok(cam.isOpen() and cam.isRunning(), "open and running")
    T.eq(cam.getCamera(), "inner", "inner")
    T.ok(rawequal(cam.getCanvas(), c), "getCanvas")
    T.errors(function() love.graphics.newCanvas(256, 192) end, "Out of canvas memory",
             "the camera canvas takes 96 KB of the 128 KB canvas slot")
    T.ok(cam.select("outer"), "select")
    T.eq(cam.getCamera(), "outer", "outer")
    cam.stop()
    T.ok(cam.isOpen() and not cam.isRunning(), "stopped")
    T.ok(cam.start(), "start again")
    cam.close()
    T.ok(not cam.isOpen(), "closed")
    T.eq(cam.getCanvas(), nil, "no canvas after close")
    love.graphics.draw(c)                       -- still a usable canvas
    c:release()
end

function t.drawing_on_a_stopped_camera_canvas()
    local c = assert(cam.open())
    cam.stop()
    love.graphics.setCanvas(c)
    love.graphics.setColor(1, 0, 0)
    love.graphics.circle("fill", 128, 96, 20)
    love.graphics.setCanvas()
    love.graphics.setColor(1, 1, 1)
    cam.close()
    c:release()
end

function t.released_canvas_stops_the_camera()
    local c = assert(cam.open())
    c:release()
    love.graphics.present()                     -- the update notices
    T.ok(not cam.isRunning(), "stopped")
    T.ok(not cam.start(), "cannot start into a released canvas")
    cam.close()
end

-- After a few frames of love.run, with the camera opened by arm().
local after = {}

function after.frames_arrive()
    T.ok(cam.isRunning(), "running")
    T.ok(cam.getFrameCount() > 0, "frames arrived (" .. cam.getFrameCount() .. ")")
    cam.close()
end

t.after_frame = after

function t.arm()
    assert(cam.open("outer"))
end

return t
