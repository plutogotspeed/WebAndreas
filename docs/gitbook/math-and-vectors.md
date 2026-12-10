# Math & vectors

| Function | Signature | Returns |
| --- | --- | --- |
| [`distanceBetweenCoords`](#distancebetweencoords) | `distanceBetweenCoords(x1, y1, z1, x2, y2, z2)` | float |
| [`getDistanceBetweenCoords`](#getdistancebetweencoords) | `getDistanceBetweenCoords(x1, y1, z1, x2, y2, z2)` | float |
| [`getHeadingFromCoords`](#getheadingfromcoords) | `getHeadingFromCoords(x1, y1, x2, y2)` | radians |
| [`getCoordsFromHeading`](#getcoordsfromheading) | `getCoordsFromHeading(x, y, heading, distance)` | x, y |
| [`vector3`](#vector3) | `vector3(x, y, z)` | table |
| [`vector2`](#vector2) | `vector2(x, y)` | table |
| [`worldToScreen`](#worldtoscreen) | `worldToScreen(x, y, z)` | sx, sy, visible |

## `distanceBetweenCoords`

```lua
distanceBetweenCoords(x1, y1, z1, x2, y2, z2)
```
**Returns:** float

3D distance between two points.

```lua
print(distanceBetweenCoords(0, 0, 0, 3, 4, 0))
```

## `getDistanceBetweenCoords`

```lua
getDistanceBetweenCoords(x1, y1, z1, x2, y2, z2)
```
**Returns:** float

Alias of distanceBetweenCoords.

```lua
print(getDistanceBetweenCoords(x1, y1, z1, x2, y2, z2))
```

## `getHeadingFromCoords`

```lua
getHeadingFromCoords(x1, y1, x2, y2)
```
**Returns:** radians

GTA heading from point 1 to point 2.

```lua
local h = getHeadingFromCoords(x, y, tx, ty)
```

## `getCoordsFromHeading`

```lua
getCoordsFromHeading(x, y, heading, distance)
```
**Returns:** x, y

Point distance metres along a heading.

```lua
local x2, y2 = getCoordsFromHeading(x, y, h, 10)
```

## `vector3`

```lua
vector3(x, y, z)
```
**Returns:** table

Creates {x, y, z}.

```lua
local v = vector3(1, 2, 3)
```

## `vector2`

```lua
vector2(x, y)
```
**Returns:** table

Creates {x, y}.

```lua
local v = vector2(1, 2)
```

## `worldToScreen`

```lua
worldToScreen(x, y, z)
```
**Returns:** sx, sy, visible · **PORT extension**

Projects a world point to screen pixels with the game camera.

```lua
local sx, sy, on = worldToScreen(x, y, z)
```

