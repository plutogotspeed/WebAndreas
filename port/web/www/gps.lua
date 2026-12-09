-- WebAndreas sample GPS for the MoonLoader-compatible Lua runtime.
-- Import this file in MODS, then toggle the destination window with F7.
script_name('WebAndreas GPS')
script_author('WebAndreas')
script_version('0.1')
script_description('Destination HUD and compass using the port ImGui overlay')

local destinations = {
    {name = 'Grove Street', x = 2495.0, y = -1687.0, z = 13.5},
    {name = 'LS Airport', x = 1685.0, y = -2333.0, z = 13.5},
    {name = 'Mount Chiliad', x = -2324.0, y = -1634.0, z = 483.0},
    {name = 'San Fierro', x = -1980.0, y = 300.0, z = 35.0},
    {name = 'Las Venturas', x = 2200.0, y = 1400.0, z = 25.0},
    {name = 'Area 69', x = 200.0, y = 1900.0, z = 20.0},
}

local selected
local showMenu = true

local function cardinal(angle)
    local dirs = {'N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW'}
    local index = math.floor((angle + math.pi / 8) / (math.pi / 4)) % 8 + 1
    return dirs[index]
end

imgui.OnDraw(function()
    local ped = playerPed
    if not ped then
        return
    end
    local x, y, z = getCharCoordinates(ped)
    if not x then
        return
    end

    if selected then
        local destination = destinations[selected]
        local dx = destination.x - x
        local dy = destination.y - y
        local distance = math.sqrt(dx * dx + dy * dy)
        local bearing = math.atan2(dx, dy)
        if bearing < 0 then
            bearing = bearing + math.pi * 2
        end
        local heading = getCharHeading(ped) or 0
        local relative = bearing - heading
        while relative < -math.pi do
            relative = relative + math.pi * 2
        end
        while relative > math.pi do
            relative = relative - math.pi * 2
        end
        local turn = 'straight'
        if relative > 0.3 then
            turn = 'right'
        elseif relative < -0.3 then
            turn = 'left'
        end

        imgui.SetNextWindowPos(300, 20)
        imgui.SetNextWindowSize(360, 96)
        if imgui.Begin('GPS') then
            imgui.Text(destination.name)
            imgui.Text(string.format('%.0f m  %s', distance, cardinal(bearing)))
            imgui.Text(string.format('Turn %s (%.0f deg)', turn, math.deg(relative)))
        end
        imgui.End()
    end

    if showMenu then
        imgui.SetNextWindowPos(300, 130)
        imgui.SetNextWindowSize(360, 270)
        if imgui.Begin('GPS destinations') then
            for index, destination in ipairs(destinations) do
                if imgui.Button(destination.name) then
                    selected = index
                end
            end
            if imgui.Button('Clear') then
                selected = nil
            end
            imgui.Text('F7 toggles this window')
        end
        imgui.End()
    end
end)

function main()
    while true do
        if wasKeyPressed(0x76) then -- F7
            showMenu = not showMenu
        end
        wait(0)
    end
end
