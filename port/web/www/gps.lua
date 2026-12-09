-- WebAndreas GPS for the MoonLoader-compatible Lua runtime.
-- Set a waypoint on the game's map (the T key or the right mouse button); the route is drawn
-- over the real minimap with the game's own radar projection. F6 toggles the route, F7 the panel.
script_name('WebAndreas GPS')
script_author('WebAndreas')
script_version('0.3')
script_description('Minimap route to the map waypoint, over the game\'s real road nodes')

local route
local routeLength = 0
local routeStartX, routeStartY
local targetX, targetY, targetZ
local lastTry = 0
local pathNodesLoaded = false
local showPanel = true
local showRoute = true

local function distance2d(x1, y1, x2, y2)
    local dx, dy = x2 - x1, y2 - y1
    return math.sqrt(dx * dx + dy * dy)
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
    local best = 1.0e30
    for i = 1, #route do
        local point = route[i]
        local distance = distance2d(x, y, point.x, point.y)
        if distance < best then
            best = distance
        end
    end
    return best
end

local function computeRoute()
    local set, x, y, z = getTargetBlipCoordinates()
    if not set then
        route = nil
        routeLength = 0
        targetX, targetY, targetZ = nil, nil, nil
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

-- Liang-Barsky: keep the part of a segment inside the radar (or map) rectangle.
local function clipSegment(x1, y1, x2, y2, left, top, right, bottom)
    local dx, dy = x2 - x1, y2 - y1
    local u1, u2 = 0.0, 1.0
    local p = {-dx, dx, -dy, dy}
    local q = {x1 - left, right - x1, y1 - top, bottom - y1}
    for i = 1, 4 do
        if p[i] == 0.0 then
            if q[i] < 0.0 then
                return nil
            end
        else
            local u = q[i] / p[i]
            if p[i] < 0.0 then
                if u > u2 then
                    return nil
                end
                if u > u1 then
                    u1 = u
                end
            else
                if u < u1 then
                    return nil
                end
                if u < u2 then
                    u2 = u
                end
            end
        end
    end
    return x1 + u1 * dx, y1 + u1 * dy, x1 + u2 * dx, y1 + u2 * dy
end

-- The HUD radar is masked to a rounded rectangle, close to an ellipse. A segment's inside
-- interval is the quadratic's roots when its endpoints are scaled into the ellipse.
local function clipSegmentEllipse(x1, y1, x2, y2, cx, cy, rx, ry)
    local dx, dy = x2 - x1, y2 - y1
    local fx, fy = (x1 - cx) / rx, (y1 - cy) / ry
    local gx, gy = dx / rx, dy / ry
    local a = gx * gx + gy * gy
    local b = 2.0 * (fx * gx + fy * gy)
    local c = fx * fx + fy * fy - 1.0
    if a == 0.0 then
        if c <= 0.0 then
            return x1, y1, x2, y2
        end
        return nil
    end
    local discriminant = b * b - 4.0 * a * c
    if discriminant < 0.0 then
        return nil
    end
    local root = math.sqrt(discriminant)
    local u1 = math.max(0.0, (-b - root) / (2.0 * a))
    local u2 = math.min(1.0, (-b + root) / (2.0 * a))
    if u1 > u2 then
        return nil
    end
    return x1 + u1 * dx, y1 + u1 * dy, x1 + u2 * dx, y1 + u2 * dy
end

local function drawRouteOnRadar()
    if not showRoute or not route or #route < 2 then
        return
    end
    local left, top, width, height, round = getRadarRect()
    if not left or width <= 0 or height <= 0 then
        return
    end
    local right, bottom = left + width, top + height
    local centreX, centreY = left + width * 0.5, top + height * 0.5
    local screenWidth = getScreenResolution()
    local lineWidth = math.max(2.0, screenWidth / 640.0 * 1.6)
    local margin = math.max(1.0, height * 0.05)

    local previousX, previousY = worldToRadarScreen(route[1].x, route[1].y)
    for i = 2, #route do
        local x2, y2 = worldToRadarScreen(route[i].x, route[i].y)
        local c1x, c1y, c2x, c2y
        if round then
            c1x, c1y, c2x, c2y = clipSegmentEllipse(previousX, previousY, x2, y2, centreX, centreY,
                                                   width * 0.5 - margin, height * 0.5 - margin)
        else
            c1x, c1y, c2x, c2y = clipSegment(previousX, previousY, x2, y2, left, top, right, bottom)
        end
        if c1x then
            renderDrawLine(c1x, c1y, c2x, c2y, lineWidth + 2.0, 0xB0000000)
            renderDrawLine(c1x, c1y, c2x, c2y, lineWidth, 0xFF00D8FF)
        end
        previousX, previousY = x2, y2
    end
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
    local remaining = remainingDistance(px, py)
    local bearing = math.atan2(targetX - px, targetY - py)
    if bearing < 0 then
        bearing = bearing + math.pi * 2
    end

    imgui.SetNextWindowPos(screenWidth * 0.5 - 190, 16)
    imgui.SetNextWindowSize(380, 84)
    if imgui.Begin('GPS') then
        imgui.Text(string.format('%.0f m   %s', remaining or 0, cardinal(bearing)))
        if route then
            imgui.Text(string.format('%d route nodes, %.0f m total', #route, routeLength))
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
    drawRouteOnRadar()
    drawPanel()
end)

function main()
    while true do
        if wasKeyPressed(0x76) then
            showPanel = not showPanel
        end
        if wasKeyPressed(0x75) then
            showRoute = not showRoute
        end

        local set, x, y, z = getTargetBlipCoordinates()
        if set then
            if not targetX or distance2d(targetX, targetY, x, y) > 8.0 then
                route = nil
                routeLength = 0
                targetX, targetY, targetZ = x, y, z
                lastTry = 0
            end
            local px, py = getCharCoordinates(playerPed)
            if px then
                local needsRoute = route == nil
                if not needsRoute then
                    local offRoute = pointDistanceToRoute(px, py)
                    needsRoute = offRoute == nil or offRoute > 120.0
                end
                if needsRoute and getGameTimer() - lastTry > 4000 then
                    computeRoute()
                end
            end
        elseif targetX then
            route = nil
            routeLength = 0
            targetX, targetY, targetZ = nil, nil, nil
        end
        wait(0)
    end
end
