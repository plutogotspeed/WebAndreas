-- WebAndreas Widescreen Fix.
-- Sets the game's widescreen option through port opcode 0x7F01 and removes the
-- cinematic letterbox with the real SCM opcode 0x02A3. The 3D camera then uses
-- the 16:9 aspect/FOV on a widescreen canvas instead of the 4:3 default.
script_name('Widescreen Fix')
script_author('WebAndreas')
script_version('1.0')
script_description('Widescreen aspect/FOV fix through opcodes')

local function apply()
    local width, height = getScreenResolution()
    if not width or width <= 0 or not height or height <= 0 then
        return
    end
    local widescreen = (width / height) >= 1.5
    runOpcode(0x7F01, {{"i", widescreen and 1 or 0}}, "")
    runOpcode(0x02A3, {{"i", 0}}, "")
    print(string.format('widescreen fix: %dx%d, wide=%s', width, height, tostring(widescreen)))
end

function main()
    wait(500)
    apply()
    wait(-1)
end
