# Blips & map

| Function | Signature | Returns |
| --- | --- | --- |
| [`getRadarRect`](#getradarrect) | `getRadarRect()` | left, top, width, height, round |
| [`worldToRadarScreen`](#worldtoradarscreen) | `worldToRadarScreen(x, y)` | sx, sy, inside |
| [`getTargetBlipCoordinates`](#gettargetblipcoordinates) | `getTargetBlipCoordinates()` | set, x, y, z |
| [`setTargetBlipCoordinates`](#settargetblipcoordinates) | `setTargetBlipCoordinates(x, y, z)` | bool |
| [`placeWaypoint`](#placewaypoint) | `placeWaypoint(x, y, z)` | bool |
| [`removeWaypoint`](#removewaypoint) | `removeWaypoint()` | bool |
| [`setMapRoute`](#setmaproute) | `setMapRoute(points)` |  |
| [`clearMapRoute`](#clearmaproute) | `clearMapRoute()` |  |
| [`addBlipForCoord`](#addblipforcoord) | `addBlipForCoord(x, y, z)` | blip |
| [`addBlipForChar`](#addblipforchar) | `addBlipForChar(ped)` | blip |
| [`addBlipForCar`](#addblipforcar) | `addBlipForCar(car)` | blip |
| [`addBlipForObject`](#addblipforobject) | `addBlipForObject(object)` | blip |
| [`removeBlip`](#removeblip) | `removeBlip(blip)` |  |
| [`changeBlipColour`](#changeblipcolour) | `changeBlipColour(blip, colour)` |  |
| [`changeBlipScale`](#changeblipscale) | `changeBlipScale(blip, scale)` |  |
| [`setBlipSprite`](#setblipsprite) | `setBlipSprite(blip, sprite)` |  |
| [`setBlipDisplay`](#setblipdisplay) | `setBlipDisplay(blip, flag)` |  |
| [`changeBlipDisplay`](#changeblipdisplay) | `changeBlipDisplay(blip, flag)` |  |
| [`setCoordBlipAppearance`](#setcoordblipappearance) | `setCoordBlipAppearance(blip, appearance)` |  |
| [`setBlipCoordinates`](#setblipcoordinates) | `setBlipCoordinates(blip, x, y, z)` | bool |

## `getRadarRect`

```lua
getRadarRect()
```
**Returns:** left, top, width, height, round · **PORT extension**

Radar or frontend-map rectangle in screen pixels.

```lua
local l, t, w, h, round = getRadarRect()
```

## `worldToRadarScreen`

```lua
worldToRadarScreen(x, y)
```
**Returns:** sx, sy, inside · **PORT extension**

Projects a world point through CRadar.

```lua
local sx, sy, inside = worldToRadarScreen(x, y)
```

## `getTargetBlipCoordinates`

```lua
getTargetBlipCoordinates()
```
**Returns:** set, x, y, z

The waypoint set on the map.

```lua
local set, x, y, z = getTargetBlipCoordinates()
```

## `setTargetBlipCoordinates`

```lua
setTargetBlipCoordinates(x, y, z)
```
**Returns:** bool

Sets the map waypoint.

```lua
setTargetBlipCoordinates(1685, -2333, 0)
```

## `placeWaypoint`

```lua
placeWaypoint(x, y, z)
```
**Returns:** bool

Sets the map waypoint (alias).

```lua
placeWaypoint(1685, -2333, 0)
```

## `removeWaypoint`

```lua
removeWaypoint()
```
**Returns:** bool

Removes the map waypoint.

```lua
removeWaypoint()
```

## `setMapRoute`

```lua
setMapRoute(points)
```
**PORT extension**

Draws a world-space route on the minimap and full map.

```lua
setMapRoute({{x=1,y=2},{x=3,y=4}})
```

## `clearMapRoute`

```lua
clearMapRoute()
```
**PORT extension**

Clears the native route line.

```lua
clearMapRoute()
```

## `addBlipForCoord`

```lua
addBlipForCoord(x, y, z)
```
**Returns:** blip

Adds a coordinate blip.

```lua
local blip = addBlipForCoord(x, y, z)
```

## `addBlipForChar`

```lua
addBlipForChar(ped)
```
**Returns:** blip

Adds a ped blip.

```lua
local blip = addBlipForChar(ped)
```

## `addBlipForCar`

```lua
addBlipForCar(car)
```
**Returns:** blip

Adds a vehicle blip.

```lua
local blip = addBlipForCar(car)
```

## `addBlipForObject`

```lua
addBlipForObject(object)
```
**Returns:** blip

Adds an object blip.

```lua
local blip = addBlipForObject(object)
```

## `removeBlip`

```lua
removeBlip(blip)
```

Removes a blip.

```lua
removeBlip(blip)
```

## `changeBlipColour`

```lua
changeBlipColour(blip, colour)
```

Changes a blip colour.

```lua
changeBlipColour(blip, 4)
```

## `changeBlipScale`

```lua
changeBlipScale(blip, scale)
```

Changes a blip size.

```lua
changeBlipScale(blip, 2)
```

## `setBlipSprite`

```lua
setBlipSprite(blip, sprite)
```

Changes a blip sprite.

```lua
setBlipSprite(blip, 41)
```

## `setBlipDisplay`

```lua
setBlipDisplay(blip, flag)
```

Changes where a blip is displayed.

```lua
setBlipDisplay(blip, 2)
```

## `changeBlipDisplay`

```lua
changeBlipDisplay(blip, flag)
```

Alias of setBlipDisplay.

```lua
changeBlipDisplay(blip, 2)
```

## `setCoordBlipAppearance`

```lua
setCoordBlipAppearance(blip, appearance)
```

Changes coordinate blip appearance.

```lua
setCoordBlipAppearance(blip, 1)
```

## `setBlipCoordinates`

```lua
setBlipCoordinates(blip, x, y, z)
```
**Returns:** bool

Moves a coordinate blip.

```lua
setBlipCoordinates(blip, x, y, z)
```

