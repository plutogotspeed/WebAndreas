# Pathfinding

| Function | Signature | Returns |
| --- | --- | --- |
| [`getClosestCarNode`](#getclosestcarnode) | `getClosestCarNode(x, y, z)` | x, y, z |
| [`getClosestCharNode`](#getclosestcharnode) | `getClosestCharNode(x, y, z)` | x, y, z |
| [`getClosestCarNodeWithHeading`](#getclosestcarnodewithheading) | `getClosestCarNodeWithHeading(x, y, z)` | x, y, z, heading |
| [`getNthClosestCarNode`](#getnthclosestcarnode) | `getNthClosestCarNode(x, y, z, n)` | x, y, z |
| [`getNthClosestCarNodeWithHeading`](#getnthclosestcarnodewithheading) | `getNthClosestCarNodeWithHeading(x, y, z, n)` | x, y, z, heading |
| [`loadPathNodes`](#loadpathnodes) | `loadPathNodes([first, last])` | int |
| [`findPath`](#findpath) | `findPath(x1, y1, z1, x2, y2, z2, maxNodes)` | table |

## `getClosestCarNode`

```lua
getClosestCarNode(x, y, z)
```
**Returns:** x, y, z

Closest car path node.

```lua
local x, y, z = getClosestCarNode(2495, -1687, 13.5)
```

## `getClosestCharNode`

```lua
getClosestCharNode(x, y, z)
```
**Returns:** x, y, z

Closest ped path node.

```lua
local x, y, z = getClosestCharNode(2495, -1687, 13.5)
```

## `getClosestCarNodeWithHeading`

```lua
getClosestCarNodeWithHeading(x, y, z)
```
**Returns:** x, y, z, heading

Closest car node and its heading.

```lua
local x, y, z, h = getClosestCarNodeWithHeading(x, y, z)
```

## `getNthClosestCarNode`

```lua
getNthClosestCarNode(x, y, z, n)
```
**Returns:** x, y, z

Nth closest car node.

```lua
local x, y, z = getNthClosestCarNode(x, y, z, 10)
```

## `getNthClosestCarNodeWithHeading`

```lua
getNthClosestCarNodeWithHeading(x, y, z, n)
```
**Returns:** x, y, z, heading

Nth closest car node and heading.

```lua
local x, y, z, h = getNthClosestCarNodeWithHeading(x, y, z, 10)
```

## `loadPathNodes`

```lua
loadPathNodes([first, last])
```
**Returns:** int · **PORT extension**

Loads all 64 map path regions (or a range).

```lua
loadPathNodes()
```

## `findPath`

```lua
findPath(x1, y1, z1, x2, y2, z2, maxNodes)
```
**Returns:** table · **PORT extension**

Road route between two points.

```lua
local route = findPath(x, y, z, 1685, -2333, 0, 400)
```

