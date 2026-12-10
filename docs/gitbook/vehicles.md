# Vehicles

| Function | Signature | Returns |
| --- | --- | --- |
| [`requestModel`](#requestmodel) | `requestModel(model)` |  |
| [`hasModelLoaded`](#hasmodelloaded) | `hasModelLoaded(model)` | bool |
| [`loadAllModelsNow`](#loadallmodelsnow) | `loadAllModelsNow()` |  |
| [`markModelAsNoLongerNeeded`](#markmodelasnolongerneeded) | `markModelAsNoLongerNeeded(model)` |  |
| [`createCar`](#createcar) | `createCar(model, x, y, z)` | vehicle |
| [`deleteCar`](#deletecar) | `deleteCar(car)` |  |
| [`doesVehicleExist`](#doesvehicleexist) | `doesVehicleExist(car)` | bool |
| [`getCarCoordinates`](#getcarcoordinates) | `getCarCoordinates(car)` | x, y, z |
| [`setCarCoordinates`](#setcarcoordinates) | `setCarCoordinates(car, x, y, z)` |  |
| [`storeCarCharIsIn`](#storecarcharisin) | `storeCarCharIsIn(ped)` | vehicle |
| [`getCarModel`](#getcarmodel) | `getCarModel(car)` | int |
| [`getVehicleType`](#getvehicletype) | `getVehicleType(car)` | int |
| [`getCarPointer`](#getcarpointer) | `getCarPointer(car)` | ptr |
| [`getCarPointerHandle`](#getcarpointerhandle) | `getCarPointerHandle(ptr)` | vehicle |
| [`getCarHealth`](#getcarhealth) | `getCarHealth(car)` | float |
| [`setCarHealth`](#setcarhealth) | `setCarHealth(car, hp)` |  |
| [`fixCar`](#fixcar) | `fixCar(car)` |  |
| [`explodeCar`](#explodecar) | `explodeCar(car)` |  |
| [`getCarSpeed`](#getcarspeed) | `getCarSpeed(car)` | float |
| [`getCarVelocity`](#getcarvelocity) | `getCarVelocity(car)` | x, y, z |
| [`setCarVelocity`](#setcarvelocity) | `setCarVelocity(car, x, y, z)` |  |
| [`getCarHeading`](#getcarheading) | `getCarHeading(car)` | radians |
| [`setCarHeading`](#setcarheading) | `setCarHeading(car, radians)` |  |
| [`getCarColours`](#getcarcolours) | `getCarColours(car)` | primary, secondary |
| [`setCarColours`](#setcarcolours) | `setCarColours(car, primary, secondary)` |  |
| [`isCarEngineOn`](#iscarengineon) | `isCarEngineOn(car)` | bool |
| [`setCarEngineOn`](#setcarengineon) | `setCarEngineOn(car, on)` |  |
| [`getCarOccupants`](#getcaroccupants) | `getCarOccupants(car)` | table |
| [`getCarTrailer`](#getcartrailer) | `getCarTrailer(car)` | vehicle |
| [`attachTrailerToCar`](#attachtrailertocar) | `attachTrailerToCar(car, trailer)` | bool |
| [`detachTrailerFromCar`](#detachtrailerfromcar) | `detachTrailerFromCar(trailer)` | bool |
| [`isCarUpsideDown`](#iscarupsidedown) | `isCarUpsideDown(car)` | bool |
| [`isCarOnAllWheels`](#iscaronallwheels) | `isCarOnAllWheels(car)` | bool |
| [`setCarVisible`](#setcarvisible) | `setCarVisible(car, visible)` |  |
| [`setCarCollision`](#setcarcollision) | `setCarCollision(car, enabled)` |  |

## `requestModel`

```lua
requestModel(model)
```

Requests a model for streaming.

```lua
requestModel(411)
```

## `hasModelLoaded`

```lua
hasModelLoaded(model)
```
**Returns:** bool

True when the model is loaded.

```lua
if hasModelLoaded(411) then end
```

## `loadAllModelsNow`

```lua
loadAllModelsNow()
```

Loads all requested models immediately.

```lua
loadAllModelsNow()
```

## `markModelAsNoLongerNeeded`

```lua
markModelAsNoLongerNeeded(model)
```

Releases a model request.

```lua
markModelAsNoLongerNeeded(411)
```

## `createCar`

```lua
createCar(model, x, y, z)
```
**Returns:** vehicle

Creates a car at a position.

```lua
local car = createCar(411, 2495, -1687, 13.5)
```

## `deleteCar`

```lua
deleteCar(car)
```

Deletes a vehicle.

```lua
deleteCar(car)
```

## `doesVehicleExist`

```lua
doesVehicleExist(car)
```
**Returns:** bool

True when the handle is a live vehicle.

```lua
print(doesVehicleExist(car))
```

## `getCarCoordinates`

```lua
getCarCoordinates(car)
```
**Returns:** x, y, z

Vehicle position.

```lua
local x, y, z = getCarCoordinates(car)
```

## `setCarCoordinates`

```lua
setCarCoordinates(car, x, y, z)
```

Teleports a vehicle.

```lua
setCarCoordinates(car, 2495, -1687, 13.5)
```

## `storeCarCharIsIn`

```lua
storeCarCharIsIn(ped)
```
**Returns:** vehicle

Vehicle handle for the ped.

```lua
local car = storeCarCharIsIn(ped)
```

## `getCarModel`

```lua
getCarModel(car)
```
**Returns:** int

Vehicle model id.

```lua
print(getCarModel(car))
```

## `getVehicleType`

```lua
getVehicleType(car)
```
**Returns:** int

Vehicle type: 0 car, 3 heli, 4 plane, 5 boat, 8 bike, 9 BMX, 10 trailer.

```lua
print(getVehicleType(car))
```

## `getCarPointer`

```lua
getCarPointer(car)
```
**Returns:** ptr

Native pointer for memory access.

```lua
print(getCarPointer(car))
```

## `getCarPointerHandle`

```lua
getCarPointerHandle(ptr)
```
**Returns:** vehicle

Handle from a native pointer.

```lua
local car = getCarPointerHandle(ptr)
```

## `getCarHealth`

```lua
getCarHealth(car)
```
**Returns:** float

Vehicle health.

```lua
print(getCarHealth(car))
```

## `setCarHealth`

```lua
setCarHealth(car, hp)
```

Sets vehicle health.

```lua
setCarHealth(car, 1000)
```

## `fixCar`

```lua
fixCar(car)
```

Repairs a vehicle.

```lua
fixCar(car)
```

## `explodeCar`

```lua
explodeCar(car)
```

Blows up a vehicle.

```lua
explodeCar(car)
```

## `getCarSpeed`

```lua
getCarSpeed(car)
```
**Returns:** float

Horizontal speed.

```lua
print(getCarSpeed(car))
```

## `getCarVelocity`

```lua
getCarVelocity(car)
```
**Returns:** x, y, z

Move velocity.

```lua
local vx, vy, vz = getCarVelocity(car)
```

## `setCarVelocity`

```lua
setCarVelocity(car, x, y, z)
```

Sets move velocity.

```lua
setCarVelocity(car, 0, 0, 0)
```

## `getCarHeading`

```lua
getCarHeading(car)
```
**Returns:** radians

Vehicle heading.

```lua
print(getCarHeading(car))
```

## `setCarHeading`

```lua
setCarHeading(car, radians)
```

Sets vehicle heading.

```lua
setCarHeading(car, 0)
```

## `getCarColours`

```lua
getCarColours(car)
```
**Returns:** primary, secondary

Vehicle colour ids.

```lua
local c1, c2 = getCarColours(car)
```

## `setCarColours`

```lua
setCarColours(car, primary, secondary)
```

Sets vehicle colours.

```lua
setCarColours(car, 1, 1)
```

## `isCarEngineOn`

```lua
isCarEngineOn(car)
```
**Returns:** bool

Engine state.

```lua
print(isCarEngineOn(car))
```

## `setCarEngineOn`

```lua
setCarEngineOn(car, on)
```

Starts or stops the engine.

```lua
setCarEngineOn(car, true)
```

## `getCarOccupants`

```lua
getCarOccupants(car)
```
**Returns:** table

Handles of the driver and passengers.

```lua
for i, ped in ipairs(getCarOccupants(car)) do end
```

## `getCarTrailer`

```lua
getCarTrailer(car)
```
**Returns:** vehicle

Trailer attached to a tractor, or 0.

```lua
local trailer = getCarTrailer(car)
```

## `attachTrailerToCar`

```lua
attachTrailerToCar(car, trailer)
```
**Returns:** bool

Attaches a trailer.

```lua
attachTrailerToCar(truck, trailer)
```

## `detachTrailerFromCar`

```lua
detachTrailerFromCar(trailer)
```
**Returns:** bool

Detaches a trailer.

```lua
detachTrailerFromCar(trailer)
```

## `isCarUpsideDown`

```lua
isCarUpsideDown(car)
```
**Returns:** bool

True when the vehicle is upside down.

```lua
print(isCarUpsideDown(car))
```

## `isCarOnAllWheels`

```lua
isCarOnAllWheels(car)
```
**Returns:** bool

True when all four wheels touch the ground.

```lua
print(isCarOnAllWheels(car))
```

## `setCarVisible`

```lua
setCarVisible(car, visible)
```

Shows or hides a vehicle.

```lua
setCarVisible(car, false)
```

## `setCarCollision`

```lua
setCarCollision(car, enabled)
```

Enables or disables vehicle collision.

```lua
setCarCollision(car, false)
```

