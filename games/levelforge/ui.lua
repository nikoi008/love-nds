-- Tiny helpers for buttons drawn with love.graphics and tapped with the stylus.
local UI = {}

function UI.button(b, active)
    local g = love.graphics
    if active then g.setColor(0.95, 0.75, 0.2) else g.setColor(0.25, 0.3, 0.5) end
    g.rectangle("fill", b.x, b.y, b.w, b.h)
    g.setColor(0.05, 0.07, 0.15)
    g.rectangle("line", b.x + 0.5, b.y + 0.5, b.w - 1, b.h - 1)
    if active then g.setColor(0.1, 0.05, 0) else g.setColor(1, 1, 1) end
    local f = g.getFont()
    g.print(b.label, b.x + (b.w - f:getWidth(b.label)) // 2, b.y + (b.h - f:getHeight()) // 2)
    g.setColor(1, 1, 1)
end

function UI.hit(b, x, y)
    return x >= b.x and x < b.x + b.w and y >= b.y and y < b.y + b.h
end

-- text with a dark shadow
function UI.shadow(text, x, y)
    local g = love.graphics
    g.setColor(0, 0, 0, 0.7)
    g.print(text, x + 1, y + 1)
    g.setColor(1, 1, 1)
    g.print(text, x, y)
end

return UI
