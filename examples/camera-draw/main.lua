-- love-nds example: take a photo with the DSi camera and draw on it.
--
-- Runs on the touch screen (the photo is where the stylus is); the top
-- screen shows the help.
--
--   camera view:  A or tap   take the photo        L / R  inner / outer camera
--   drawing:      stylus     draw                  X      next colour
--                 Y          brush size            L      eraser on / off
--                 SELECT     clear the drawing     B      back to the camera
--
-- love.nds.camera is a love-nds extension (DSi mode only, so lovends.json
-- makes this a DSi-only ROM). open() returns a 256x192 Canvas that the camera
-- keeps updating; stop() freezes it. The strokes are kept as a list and drawn
-- over the photo every frame, so the eraser and "clear" never damage the
-- photo. A very long drawing has its oldest strokes baked into the canvas
-- (drawn into it once), to stay inside the DS's polygon budget.

local cam = love.nds.camera
local photo                         -- the camera's canvas
local mode = "camera"               -- "camera" | "draw" | "error"
local message

local colours = {
    { 1, 1, 1 }, { 0.1, 0.1, 0.1 }, { 1, 0.2, 0.2 }, { 1, 0.85, 0.1 },
    { 0.2, 0.85, 0.3 }, { 0.25, 0.55, 1 }, { 1, 0.4, 0.85 },
}
local colour = 3
local sizes = { 2, 4, 8, 14 }
local size = 2
local eraser = false

local strokes = {}                  -- { colour = {r,g,b}, size = n, pts = {x1,y1,x2,y2,...} }
local points = 0                    -- points in `strokes`
local BAKE_AT = 600                 -- bake the oldest strokes above this many points
local current                       -- the stroke being drawn
local last_x, last_y

local function help()
    local lines = {
        "\x1b[2J  love-nds camera + draw\n\n",
    }
    if mode == "camera" then
        lines[#lines + 1] = "  A or tap   take the photo\n  L / R      inner / outer camera\n\n"
        lines[#lines + 1] = "  camera: " .. (cam.getCamera() or "-") .. "\n"
    elseif mode == "draw" then
        lines[#lines + 1] = "  stylus  draw\n  X       next colour\n  Y       brush size\n"
        lines[#lines + 1] = "  L       eraser on/off\n  SELECT  clear drawing\n  B       new photo\n\n"
        lines[#lines + 1] = ("  brush %d px%s\n  strokes %d (%d points)\n"):format(
            sizes[size], eraser and ", ERASER" or "", #strokes, points)
    else
        lines[#lines + 1] = "  " .. tostring(message) .. "\n"
    end
    love.nds.console(table.concat(lines))
end

local function open_camera(which)
    local c, err = cam.open(which)
    if not c then
        mode, message = "error", err
    else
        photo, mode = c, "camera"
    end
    help()
end

function love.load()
    love.nds.setMainScreen("bottom")            -- draw where the stylus is
    love.graphics.setBackgroundColor(0, 0, 0)
    if not cam.isAvailable() then
        mode, message = "error", "The camera needs DSi mode."
        help()
        return
    end
    open_camera("outer")
end

local function take_photo()
    cam.stop()                                  -- the canvas keeps the last frame
    strokes, points, current = {}, 0, nil
    mode = "draw"
    help()
end

local function retake()
    strokes, points, current = {}, 0, nil
    cam.start()
    mode = "camera"
    help()
end

-- Draw strokes (with the current graphics state as target).
local function draw_stroke(s)
    local g = love.graphics
    g.setColor(s.colour)
    local p, r = s.pts, s.size
    g.setLineWidth(r)
    if #p >= 4 then g.line(p) end
    for i = 1, #p, 2 do                         -- square dabs fill the joints
        g.rectangle("fill", p[i] - r / 2, p[i + 1] - r / 2, r, r)
    end
end

-- Draw the oldest strokes into the photo itself and forget them.
local function bake()
    love.graphics.setCanvas(photo)
    while points > BAKE_AT / 2 and #strokes > 1 do
        local s = table.remove(strokes, 1)
        draw_stroke(s)
        points = points - #s.pts // 2
    end
    love.graphics.setCanvas()
    love.graphics.setColor(1, 1, 1)
    love.graphics.setLineWidth(1)
end

local function erase_at(x, y)
    local r = sizes[size] + 6
    for i = #strokes, 1, -1 do
        local p = strokes[i].pts
        for k = 1, #p, 2 do
            if math.abs(p[k] - x) <= r and math.abs(p[k + 1] - y) <= r then
                points = points - #p // 2
                table.remove(strokes, i)
                break
            end
        end
    end
end

local function add_point(x, y)
    if not current then return end
    local p = current.pts
    local n = #p
    if n >= 2 and math.abs(p[n - 1] - x) + math.abs(p[n] - y) < 2 then return end
    p[n + 1], p[n + 2] = x, y
    points = points + 1
end

function love.mousepressed(x, y)
    if mode == "camera" then
        take_photo()
    elseif mode == "draw" then
        if eraser then
            erase_at(x, y)
        else
            current = { colour = colours[colour], size = sizes[size], pts = {} }
            strokes[#strokes + 1] = current
            add_point(x, y)
        end
        last_x, last_y = x, y
    end
end

function love.mousemoved(x, y)
    if mode ~= "draw" or not last_x then return end
    if eraser then erase_at(x, y) else add_point(x, y) end
    last_x, last_y = x, y
end

function love.mousereleased()
    current, last_x, last_y = nil, nil, nil
    if mode == "draw" then help() end
end

function love.keypressed(key)
    if mode == "camera" then
        if key == "x" then take_photo()                                 -- A
        elseif key == "q" then cam.select("inner"); help()              -- L
        elseif key == "w" then cam.select("outer"); help()              -- R
        end
    elseif mode == "draw" then
        if key == "s" then colour = colour % #colours + 1; eraser = false -- X
        elseif key == "a" then size = size % #sizes + 1                 -- Y
        elseif key == "q" then eraser = not eraser                      -- L
        elseif key == "escape" then strokes, points, current = {}, 0, nil -- SELECT
        elseif key == "z" then retake(); return                         -- B
        end
        help()
    end
end

function love.update()
    if mode == "draw" and points > BAKE_AT and not current then bake() end
end

function love.draw()
    local g = love.graphics
    if mode == "error" then
        g.setColor(1, 1, 1)
        g.printf(tostring(message), 16, 80, 224, "center")
        return
    end
    g.setColor(1, 1, 1)
    g.draw(photo, 0, 0)
    if mode == "camera" then
        g.setColor(1, 1, 1, 0.8)
        g.print("tap or A: take photo", 8, 176)
        return
    end
    for _, s in ipairs(strokes) do draw_stroke(s) end
    g.setLineWidth(1)
    -- tool indicator in the top-left corner
    g.setColor(0, 0, 0, 0.6)
    g.rectangle("fill", 2, 2, 30, 16)
    if eraser then
        g.setColor(1, 1, 1)
        g.print("ers", 5, 3)
    else
        g.setColor(colours[colour])
        local r = sizes[size]
        g.rectangle("fill", 17 - r / 2, 10 - r / 2, r, r)
    end
end
