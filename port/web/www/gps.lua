-- WebAndreas GPS for the MoonLoader-compatible Lua runtime.
-- Set a waypoint on the game's map (the T key or the right mouse button); the route is drawn
-- over the real minimap with the game's own radar projection. F6 toggles the route, F7 the panel.
script_name('WebAndreas GPS')
script_author('WebAndreas')
script_version('0.4')
script_description('Map route to the map waypoint, drawn inside the minimap and pause map')

local route
local routeLength = 0
local routeStartX, routeStartY
local targetX, targetY, targetZ
local lastTry = 0
local pathNodesLoaded = false
local showPanel = true
local showRoute = true
local drawStartIndex = 1
local remainingMeters = 0

local function distance2d(x1, y1, x2, y2)
    local dx, dy = x2 - x1, y2 - y1
    return math.sqrt(dx * dx + dy * dy)
end

-- The native route buffer holds the part still ahead; the full route stays for the distance and reroute checks.
local function refreshMapRoute()
    if showRoute and route then
        local remaining = {}
        for i = drawStartIndex, #route do
            remaining[#remaining + 1] = route[i]
        end
        setMapRoute(remaining)
    else
        clearMapRoute()
    end
end

local function cardinal(angle)
    local dirs = {'N', 'NE', 'E', 'SE', 'S', 'SW', 'W', 'NW'}
    local index = math.floor((angle + math.pi / 8) / (math.pi / 4)) % 8 + 1
    return dirs[index]
end

local function pointDistanceToRoute(x, y)
    if not route then
        return nil
    end
    local best, bestIndex = 1.0e30, 1
    for i = 1, #route do
        local point = route[i]
        local distance = distance2d(x, y, point.x, point.y)
        if distance < best then
            best, bestIndex = distance, i
        end
    end
    return best, bestIndex
end

local function computeRoute()
    local set, x, y, z = getTargetBlipCoordinates()
    if not set then
        route = nil
        routeLength = 0
        drawStartIndex = 1
        targetX, targetY, targetZ = nil, nil, nil
        clearMapRoute()
        return
    end
    local ped = playerPed
    if not ped then
        return
    end
    local px, py, pz = getCharCoordinates(ped)
    if not px then
        return
    end

    lastTry = getGameTimer()
    targetX, targetY, targetZ = x, y, z
    if not pathNodesLoaded then
        loadPathNodes()
        pathNodesLoaded = true
    end

    local path = findPath(px, py, pz, x, y, z, 400)
    if not path or #path < 2 then
        route = nil
        routeLength = 0
        drawStartIndex = 1
        clearMapRoute()
        return
    end
    if distance2d(path[1].x, path[1].y, px, py) > distance2d(path[#path].x, path[#path].y, px, py) then
        local reversed = {}
        for i = #path, 1, -1 do
            reversed[#reversed + 1] = path[i]
        end
        path = reversed
    end
    route = path
    routeStartX, routeStartY = px, py
    routeLength = 0
    for i = 2, #route do
        routeLength = routeLength + distance2d(route[i - 1].x, route[i - 1].y, route[i].x, route[i].y)
    end
    drawStartIndex = 1
    refreshMapRoute()
end

local function remainingDistance(x, y)
    if not route then
        if targetX then
            return distance2d(x, y, targetX, targetY)
        end
        return nil
    end
    local best, bestIndex = 1.0e30, 1
    for i = 1, #route do
        local point = route[i]
        local distance = distance2d(x, y, point.x, point.y)
        if distance < best then
            best, bestIndex = distance, i
        end
    end
    local total = best
    for i = bestIndex + 1, #route do
        total = total + distance2d(route[i - 1].x, route[i - 1].y, route[i].x, route[i].y)
    end
    local last = route[#route]
    total = total + distance2d(last.x, last.y, targetX, targetY)
    return total
end

local function drawPanel()
    if not showPanel or not targetX then
        return
    end
    local ped = playerPed
    if not ped then
        return
    end
    local px, py = getCharCoordinates(ped)
    if not px then
        return
    end
    local screenWidth = getScreenResolution()
    local bearing = math.atan2(targetX - px, targetY - py)
    if bearing < 0 then
        bearing = bearing + math.pi * 2
    end

    imgui.SetNextWindowPos(screenWidth * 0.5 - 190, 16)
    imgui.SetNextWindowSize(380, 84)
    if imgui.Begin('GPS') then
        imgui.Text(string.format('%.0f m   %s', remainingMeters or 0, cardinal(bearing)))
        if route then
            imgui.Text(string.format('%d route nodes, %.0f m total', #route - drawStartIndex + 1, routeLength))
        else
            imgui.Text('No road route to that waypoint yet')
        end
        imgui.Text('Map waypoint sets the target   F6 route   F7 panel')
    end
    imgui.End()
end

imgui.OnDrawFrame(function()
    if not playerPed then
        return
    end
    drawPanel()
end)

function main()
    local tick = 0
    local lastX, lastY
    local offRouteCached
    while true do
        if wasKeyPressed(0x76) then
            showPanel = not showPanel
        end
        if wasKeyPressed(0x75) then
            showRoute = not showRoute
            refreshMapRoute()
        end

        local set, x, y, z = getTargetBlipCoordinates()
        if set then
            if not targetX or distance2d(targetX, targetY, x, y) > 8.0 then
                route = nil
                routeLength = 0
                drawStartIndex = 1
                remainingMeters = 0
                offRouteCached = nil
                clearMapRoute()
                targetX, targetY, targetZ = x, y, z
                lastTry = 0
            end
            local px, py = getCharCoordinates(playerPed)
            if px then
                tick = tick + 1
                local moved = not lastX or distance2d(lastX, lastY, px, py) > 8.0
                -- The route is a few hundred nodes long; scan it a few times a second, not every frame.
                if route and (moved or tick % 15 == 0) then
                    local offRoute, nearest = pointDistanceToRoute(px, py)
                    offRouteCached = offRoute
                    remainingMeters = remainingDistance(px, py) or 0
                    -- Drop the part of the line already driven: the buffer starts at the node just behind the player.
                    if showRoute and nearest and offRoute and offRoute < 50.0 then
                        local start = nearest > 1 and nearest - 1 or nearest
                        if start > drawStartIndex then
                            drawStartIndex = start
                            refreshMapRoute()
                        end
                    end
                    lastX, lastY = px, py
                end
                local needsRoute = route == nil or (offRouteCached and offRouteCached > 120.0)
                if needsRoute and getGameTimer() - lastTry > 4000 then
                    computeRoute()
                    offRouteCached = nil
                end
            end
        elseif targetX then
            route = nil
            routeLength = 0
            remainingMeters = 0
            offRouteCached = nil
            clearMapRoute()
            targetX, targetY, targetZ = nil, nil, nil
        end
        wait(0)
    end
end
