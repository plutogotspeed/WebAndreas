-- WebAndreas sample GPS for the MoonLoader-compatible Lua runtime.
-- Import this file in MODS. F7 toggles the destination window, F6 toggles the route map.
script_name('WebAndreas GPS')
script_author('WebAndreas')
script_version('0.2')
script_description('Road-route GPS with a drawable route map')

local destinations = {
    {name = 'Grove Street', x = 2495.0, y = -1687.0, z = 13.5},
    {name = 'LS Airport', x = 1685.0, y = -2333.0, z = 13.5},
    {name = 'LS Stadium', x = 2775.0, y = -1880.0, z = 13.5},
    {name = 'Mount Chiliad', x = -2324.0, y = -1634.0, z = 483.0},
    {name = 'San Fierro', x = -1980.0, y = 300.0, z = 35.0},
    {name = 'Las Venturas', x = 2200.0, y = 1400.0, z = 25.0},
}

local selected
local route
local routeLength = 0
local routeStartX, routeStartY
local lastRouteTry = 0
local pathNodesLoaded = false
local showMenu = true
local showMap = true

local function distance2d(x1, y1, x2, y2)
    local dx, dy = x2 - x1, y2 - y1
    return math.sqrt(dx * dx + dy * dy)
end

local function cardinal(angle)
    local dirs = {'N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW'}
    local index = math.floor((angle + math.pi / 8) / (math.pi / 4)) % 8 + 1
    return dirs[index]
end

local function computeRoute()
    if not selected then
        route = nil
        routeLength = 0
        return
    end
    local ped = playerPed
    if not ped then
        return
    end
    local x, y, z = getCharCoordinates(ped)
    if not x then
        return
    end
    lastRouteTry = getGameTimer()
    if not pathNodesLoaded then
        loadPathNodes()
        pathNodesLoaded = true
    end
    local path = findPath(x, y, z, selected.x, selected.y, selected.z, 1024)
    if not path or #path < 2 then
        route = nil
        routeLength = 0
        return
    end
    if distance2d(path[1].x, path[1].y, x, y) > distance2d(path[#path].x, path[#path].y, x, y) then
        local reversed = {}
        for i = #path, 1, -1 do
            reversed[#reversed + 1] = path[i]
        end
        path = reversed
    end
    route = path
    routeStartX, routeStartY = x, y
    routeLength = 0
    for i = 2, #route do
        routeLength = routeLength + distance2d(route[i - 1].x, route[i - 1].y, route[i].x, route[i].y)
    end
end

local function nextRoutePoint(x, y)
    if not route then
        return nil
    end
    for _, point in ipairs(route) do
        if distance2d(x, y, point.x, point.y) > 25.0 then
            return point
        end
    end
    return route[#route]
end

local function drawRouteMap(panelX, panelY, panelWidth, panelHeight)
    if not route or #route < 2 then
        return
    end
    local ped = playerPed
    local px, py, pz = getCharCoordinates(ped)
    if not px then
        return
    end
    local minX, maxX, minY, maxY = selected.x, selected.x, selected.y, selected.y
    for _, point in ipairs(route) do
        minX = math.min(minX, point.x)
        maxX = math.max(maxX, point.x)
        minY = math.min(minY, point.y)
        maxY = math.max(maxY, point.y)
    end
    minX = math.min(minX, px)
    maxX = math.max(maxX, px)
    minY = math.min(minY, py)
    maxY = math.max(maxY, py)
    if maxX - minX < 100 then
        local center = (maxX + minX) / 2
        minX, maxX = center - 50, center + 50
    end
    if maxY - minY < 100 then
        local center = (maxY + minY) / 2
        minY, maxY = center - 50, center + 50
    end
    local margin = 18
    local scale = math.min((panelWidth - margin * 2) / (maxX - minX),
                           (panelHeight - margin * 2) / (maxY - minY))
    local offsetX = panelX + margin - minX * scale
    local offsetY = panelY + panelHeight - margin + minY * scale
    local function screenX(x)
        return offsetX + x * scale
    end
    local function screenY(y)
        return offsetY - y * scale
    end

    renderDrawBoxWithBorder(panelX, panelY, panelWidth, panelHeight, 0xB0101010, 1,
                            0xFF555555)
    for i = 2, #route do
        renderDrawLine(screenX(route[i - 1].x), screenY(route[i - 1].y),
                       screenX(route[i].x), screenY(route[i].y), 2, 0xFF00C8FF)
    end
    renderDrawBox(screenX(selected.x) - 4, screenY(selected.y) - 4, 8, 8, 0xFF00FF00)
    renderDrawBox(screenX(px) - 4, screenY(py) - 4, 8, 8, 0xFFFF4040)
    renderFontDrawText(1, string.format('ROUTE %.0f m', routeLength), panelX + 8, panelY + 8, 0xFFFFFFFF)
end

local function drawHud(px, py, pz)
    if not selected then
        return
    end
    local nextPoint = nextRoutePoint(px, py)
    local dx = selected.x - px
    local dy = selected.y - py
    local bearing = math.atan2(dx, dy)
    if bearing < 0 then
        bearing = bearing + math.pi * 2
    end
    local turn = ''
    if nextPoint then
        local ndx = nextPoint.x - px
        local ndy = nextPoint.y - py
        local nextBearing = math.atan2(ndx, ndy)
        local heading = getCharHeading(playerPed) or 0
        local relative = nextBearing - heading
        while relative < -math.pi do
            relative = relative + math.pi * 2
        end
        while relative > math.pi do
            relative = relative - math.pi * 2
        end
        if relative > 0.35 then
            turn = '  turn right'
        elseif relative < -0.35 then
            turn = '  turn left'
        end
    end
    local distance = route and routeLength or distance2d(px, py, selected.x, selected.y)
    if route then
        distance = 0
        local currentX, currentY = px, py
        for _, point in ipairs(route) do
            distance = distance + distance2d(currentX, currentY, point.x, point.y)
            currentX, currentY = point.x, point.y
        end
        distance = distance + distance2d(currentX, currentY, selected.x, selected.y)
    end
    imgui.SetNextWindowPos(300, 20)
    imgui.SetNextWindowSize(360, 92)
    if imgui.Begin('GPS') then
        imgui.Text(selected.name)
        imgui.Text(string.format('%.0f m  %s%s', distance, cardinal(bearing), turn))
        if route then
            imgui.Text(string.format('%d route nodes', #route))
        else
            imgui.Text('No route yet (move closer or recalculate)')
        end
    end
    imgui.End()
end

imgui.OnDrawFrame(function()
    local ped = playerPed
    if not ped then
        return
    end
    local px, py, pz = getCharCoordinates(ped)
    if not px then
        return
    end
    if showMap then
        drawRouteMap(20, 130, 400, 400)
    end
    drawHud(px, py, pz)
    if showMenu then
        imgui.SetNextWindowPos(440, 130)
        imgui.SetNextWindowSize(360, 300)
        if imgui.Begin('GPS destinations') then
            for _, destination in ipairs(destinations) do
                if imgui.Button(destination.name) then
                    selected = destination
                    route = nil
                    routeLength = 0
                    lastRouteTry = 0
                end
            end
            if imgui.Button('Recalculate') then
                route = nil
                lastRouteTry = 0
            end
            if imgui.Button('Clear') then
                selected = nil
                route = nil
                routeLength = 0
            end
            imgui.Text('F7 menu  F6 map')
        end
        imgui.End()
    end
end)

function main()
    local lastPlayerX, lastPlayerY
    while true do
        if wasKeyPressed(0x76) then
            showMenu = not showMenu
        end
        if wasKeyPressed(0x75) then
            showMap = not showMap
        end
        if selected then
            local x, y = getCharCoordinates(playerPed)
            if x then
                local needRoute = not route or not routeStartX or
                    distance2d(routeStartX, routeStartY, x, y) > 150 or
                    not lastPlayerX or distance2d(lastPlayerX, lastPlayerY, x, y) > 200
                if needRoute and getGameTimer() - lastRouteTry > 3000 then
                    computeRoute()
                end
                lastPlayerX, lastPlayerY = x, y
            end
        end
        wait(0)
    end
end
