-- WebAndreas Widescreen Fix.
-- Enables the game's widescreen option through port opcode 0x7F01: the 3D camera
-- then uses the 16:9 aspect/FOV instead of the default 4:3, and the cinematic
-- wide-screen flag is cleared. Port opcode 0x7F02 switches the HUD/UI aspect
-- fix on for wide canvases, so the radar, bars, text and menus use the same
-- height-based scale instead of being stretched across the wider screen.
-- Opcode 0x02A3 (SET_CINEMA_CAMERA 0) also drops any forced cinema camera.
-- The canvas aspect is re-checked so resizing the browser window re-applies it.
script_name('Widescreen Fix')
script_author('WebAndreas')
script_version('1.1')
script_description('Widescreen aspect/FOV fix through opcodes')

local wide = nil

local function apply(force)
    local width, height = getScreenResolution()
    if not width or width <= 0 or not height or height <= 0 then
        return
    end
    local enabled = (width / height) >= 1.5
    if not force and enabled == wide then
        return
    end
    wide = enabled
    runOpcode(0x7F01, {{"i", enabled and 1 or 0}}, "")
    runOpcode(0x7F02, {{"i", enabled and 1 or 0}}, "")
    runOpcode(0x02A3, {{"i", 0}}, "")
    print(string.format('widescreen fix: %dx%d, wide=%s', width, height, tostring(enabled)))
end

function main()
    wait(500)
    apply(true)
    while true do
        wait(2000)
        apply(false)
    end
end
