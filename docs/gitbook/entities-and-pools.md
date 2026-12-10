# Entities & pools

| Function | Signature | Returns |
| --- | --- | --- |
| [`getAllPeds`](#getallpeds) | `getAllPeds()` | table |
| [`getAllChars`](#getallchars) | `getAllChars()` | table |
| [`getAllVehicles`](#getallvehicles) | `getAllVehicles()` | table |
| [`getAllCars`](#getallcars) | `getAllCars()` | table |
| [`getAllObjects`](#getallobjects) | `getAllObjects()` | table |
| [`getPedPoolSize`](#getpedpoolsize) | `getPedPoolSize()` | int |
| [`getVehiclePoolSize`](#getvehiclepoolsize) | `getVehiclePoolSize()` | int |
| [`getObjectPoolSize`](#getobjectpoolsize) | `getObjectPoolSize()` | int |
| [`isCharValid`](#ischarvalid) | `isCharValid(ped)` | bool |
| [`isCarValid`](#iscarvalid) | `isCarValid(car)` | bool |
| [`isObjectValid`](#isobjectvalid) | `isObjectValid(object)` | bool |
| [`getEntityType`](#getentitytype) | `getEntityType(handle)` | int |
| [`getObjectPointer`](#getobjectpointer) | `getObjectPointer(object)` | ptr |
| [`getObjectPointerHandle`](#getobjectpointerhandle) | `getObjectPointerHandle(ptr)` | object |
| [`createObject`](#createobject) | `createObject(model, x, y, z)` | object |
| [`deleteObject`](#deleteobject) | `deleteObject(object)` |  |
| [`getObjectCoordinates`](#getobjectcoordinates) | `getObjectCoordinates(object)` | x, y, z |
| [`setObjectCoordinates`](#setobjectcoordinates) | `setObjectCoordinates(object, x, y, z)` |  |
| [`getObjectModel`](#getobjectmodel) | `getObjectModel(object)` | int |
| [`getObjectHealth`](#getobjecthealth) | `getObjectHealth(object)` | float |
| [`setObjectHealth`](#setobjecthealth) | `setObjectHealth(object, hp)` |  |
| [`getObjectRotation`](#getobjectrotation) | `getObjectRotation(object)` | radians |
| [`setObjectRotation`](#setobjectrotation) | `setObjectRotation(object, radians)` |  |
| [`setObjectVisible`](#setobjectvisible) | `setObjectVisible(object, visible)` |  |
| [`setObjectCollision`](#setobjectcollision) | `setObjectCollision(object, enabled)` |  |

## `getAllPeds`

```lua
getAllPeds()
```
**Returns:** table · **PORT extension**

Every live ped handle.

```lua
local peds = getAllPeds()
```

## `getAllChars`

```lua
getAllChars()
```
**Returns:** table · **PORT extension**

Alias of getAllPeds.

```lua
local chars = getAllChars()
```

## `getAllVehicles`

```lua
getAllVehicles()
```
**Returns:** table · **PORT extension**

Every live vehicle handle.

```lua
local cars = getAllVehicles()
```

## `getAllCars`

```lua
getAllCars()
```
**Returns:** table · **PORT extension**

Alias of getAllVehicles.

```lua
local cars = getAllCars()
```

## `getAllObjects`

```lua
getAllObjects()
```
**Returns:** table · **PORT extension**

Every live object handle.

```lua
local objects = getAllObjects()
```

## `getPedPoolSize`

```lua
getPedPoolSize()
```
**Returns:** int · **PORT extension**

Total ped pool slots.

```lua
print(getPedPoolSize())
```

## `getVehiclePoolSize`

```lua
getVehiclePoolSize()
```
**Returns:** int · **PORT extension**

Total vehicle pool slots.

```lua
print(getVehiclePoolSize())
```

## `getObjectPoolSize`

```lua
getObjectPoolSize()
```
**Returns:** int · **PORT extension**

Total object pool slots.

```lua
print(getObjectPoolSize())
```

## `isCharValid`

```lua
isCharValid(ped)
```
**Returns:** bool · **PORT extension**

True when the handle is a live ped.

```lua
if isCharValid(ped) then end
```

## `isCarValid`

```lua
isCarValid(car)
```
**Returns:** bool · **PORT extension**

True when the handle is a live vehicle.

```lua
if isCarValid(car) then end
```

## `isObjectValid`

```lua
isObjectValid(object)
```
**Returns:** bool · **PORT extension**

True when the handle is a live object.

```lua
if isObjectValid(object) then end
```

## `getEntityType`

```lua
getEntityType(handle)
```
**Returns:** int · **PORT extension**

Entity type: 1 building, 2 vehicle, 3 ped, 4 object.

```lua
print(getEntityType(car))
```

## `getObjectPointer`

```lua
getObjectPointer(object)
```
**Returns:** ptr

Native pointer for memory access.

```lua
print(getObjectPointer(object))
```

## `getObjectPointerHandle`

```lua
getObjectPointerHandle(ptr)
```
**Returns:** object

Handle from a native pointer.

```lua
local object = getObjectPointerHandle(ptr)
```

## `createObject`

```lua
createObject(model, x, y, z)
```
**Returns:** object

Creates a world object at a position.

```lua
local object = createObject(3120, x, y, z)
```

## `deleteObject`

```lua
deleteObject(object)
```

Removes and deletes an object.

```lua
deleteObject(object)
```

## `getObjectCoordinates`

```lua
getObjectCoordinates(object)
```
**Returns:** x, y, z

Object position.

```lua
local x, y, z = getObjectCoordinates(object)
```

## `setObjectCoordinates`

```lua
setObjectCoordinates(object, x, y, z)
```

Moves an object.

```lua
setObjectCoordinates(object, x, y, z)
```

## `getObjectModel`

```lua
getObjectModel(object)
```
**Returns:** int

Object model id.

```lua
print(getObjectModel(object))
```

## `getObjectHealth`

```lua
getObjectHealth(object)
```
**Returns:** float

Object health.

```lua
print(getObjectHealth(object))
```

## `setObjectHealth`

```lua
setObjectHealth(object, hp)
```

Sets object health.

```lua
setObjectHealth(object, 1000)
```

## `getObjectRotation`

```lua
getObjectRotation(object)
```
**Returns:** radians

Object heading.

```lua
print(getObjectRotation(object))
```

## `setObjectRotation`

```lua
setObjectRotation(object, radians)
```

Sets object heading.

```lua
setObjectRotation(object, 0)
```

## `setObjectVisible`

```lua
setObjectVisible(object, visible)
```

Shows or hides an object.

```lua
setObjectVisible(object, false)
```

## `setObjectCollision`

```lua
setObjectCollision(object, enabled)
```

Enables or disables object collision.

```lua
setObjectCollision(object, false)
```

