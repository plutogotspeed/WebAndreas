# Peds

| Function | Signature | Returns |
| --- | --- | --- |
| [`getCharCoordinates`](#getcharcoordinates) | `getCharCoordinates(ped)` | x, y, z |
| [`setCharCoordinates`](#setcharcoordinates) | `setCharCoordinates(ped, x, y, z)` |  |
| [`getCharHeading`](#getcharheading) | `getCharHeading(ped)` | radians |
| [`setCharHeading`](#setcharheading) | `setCharHeading(ped, radians)` |  |
| [`getCharHealth`](#getcharhealth) | `getCharHealth(ped)` | float |
| [`setCharHealth`](#setcharhealth) | `setCharHealth(ped, hp)` |  |
| [`getCharArmour`](#getchararmour) | `getCharArmour(ped)` | float |
| [`setCharArmour`](#setchararmour) | `setCharArmour(ped, armour)` |  |
| [`getCharMaxHealth`](#getcharmaxhealth) | `getCharMaxHealth(ped)` | float |
| [`setCharMaxHealth`](#setcharmaxhealth) | `setCharMaxHealth(ped, hp)` |  |
| [`getCharModel`](#getcharmodel) | `getCharModel(ped)` | int |
| [`setCharModel`](#setcharmodel) | `setCharModel(ped, model)` |  |
| [`isCharInAnyTrain`](#ischarinanytrain) | `isCharInAnyTrain(ped)` | bool |
| [`getCharSpeed`](#getcharspeed) | `getCharSpeed(ped)` | float |
| [`getCharVelocity`](#getcharvelocity) | `getCharVelocity(ped)` | x, y, z |
| [`setCharVelocity`](#setcharvelocity) | `setCharVelocity(ped, x, y, z)` |  |
| [`getCharBonePosition`](#getcharboneposition) | `getCharBonePosition(ped, bone)` | x, y, z |
| [`getCharWeapon`](#getcharweapon) | `getCharWeapon(ped)` | weapon id |
| [`getCharAmmo`](#getcharammo) | `getCharAmmo(ped)` | total, clip |
| [`giveWeaponToChar`](#giveweapontochar) | `giveWeaponToChar(ped, weapon, ammo)` | bool |
| [`setCurrentCharWeapon`](#setcurrentcharweapon) | `setCurrentCharWeapon(ped, weapon)` |  |
| [`isCharDead`](#ischardead) | `isCharDead(ped)` | bool |
| [`isCharOnFoot`](#ischaronfoot) | `isCharOnFoot(ped)` | bool |
| [`isCharInAnyCar`](#ischarinanycar) | `isCharInAnyCar(ped)` | bool |
| [`isCharInAnyBoat`](#ischarinanyboat) | `isCharInAnyBoat(ped)` | bool |
| [`isCharInAnyHeli`](#ischarinanyheli) | `isCharInAnyHeli(ped)` | bool |
| [`isCharInAnyPlane`](#ischarinanyplane) | `isCharInAnyPlane(ped)` | bool |
| [`isCharInAnyBike`](#ischarinanybike) | `isCharInAnyBike(ped)` | bool |
| [`getCharCar`](#getcharcar) | `getCharCar(ped)` | vehicle |
| [`setCharVisible`](#setcharvisible) | `setCharVisible(ped, visible)` |  |
| [`setCharCollision`](#setcharcollision) | `setCharCollision(ped, enabled)` |  |
| [`getCharPointer`](#getcharpointer) | `getCharPointer(ped)` | ptr |
| [`getCharPointerHandle`](#getcharpointerhandle) | `getCharPointerHandle(ptr)` | ped |

## `getCharCoordinates`

```lua
getCharCoordinates(ped)
```
**Returns:** x, y, z

Ped world position.

```lua
local x, y, z = getCharCoordinates(ped)
```

## `setCharCoordinates`

```lua
setCharCoordinates(ped, x, y, z)
```

Teleports a ped.

```lua
setCharCoordinates(ped, 2495, -1687, 13.5)
```

## `getCharHeading`

```lua
getCharHeading(ped)
```
**Returns:** radians

Ped heading.

```lua
local h = getCharHeading(ped)
```

## `setCharHeading`

```lua
setCharHeading(ped, radians)
```

Sets ped heading.

```lua
setCharHeading(ped, 0)
```

## `getCharHealth`

```lua
getCharHealth(ped)
```
**Returns:** float

Ped health.

```lua
print(getCharHealth(ped))
```

## `setCharHealth`

```lua
setCharHealth(ped, hp)
```

Sets ped health.

```lua
setCharHealth(ped, 100)
```

## `getCharArmour`

```lua
getCharArmour(ped)
```
**Returns:** float

Ped armour.

```lua
print(getCharArmour(ped))
```

## `setCharArmour`

```lua
setCharArmour(ped, armour)
```

Sets ped armour.

```lua
setCharArmour(ped, 100)
```

## `getCharMaxHealth`

```lua
getCharMaxHealth(ped)
```
**Returns:** float

Ped maximum health.

```lua
print(getCharMaxHealth(ped))
```

## `setCharMaxHealth`

```lua
setCharMaxHealth(ped, hp)
```

Sets maximum health.

```lua
setCharMaxHealth(ped, 200)
```

## `getCharModel`

```lua
getCharModel(ped)
```
**Returns:** int

Ped model id.

```lua
print(getCharModel(ped))
```

## `setCharModel`

```lua
setCharModel(ped, model)
```

Changes a ped model.

```lua
setCharModel(ped, 0)
```

## `isCharInAnyTrain`

```lua
isCharInAnyTrain(ped)
```
**Returns:** bool

True when on a train.

```lua
print(isCharInAnyTrain(ped))
```

## `getCharSpeed`

```lua
getCharSpeed(ped)
```
**Returns:** float

Horizontal move speed.

```lua
print(getCharSpeed(ped))
```

## `getCharVelocity`

```lua
getCharVelocity(ped)
```
**Returns:** x, y, z

Move velocity.

```lua
local vx, vy, vz = getCharVelocity(ped)
```

## `setCharVelocity`

```lua
setCharVelocity(ped, x, y, z)
```

Sets move velocity.

```lua
setCharVelocity(ped, 0, 0, 1)
```

## `getCharBonePosition`

```lua
getCharBonePosition(ped, bone)
```
**Returns:** x, y, z

World position of a bone; 8 is the head by default.

```lua
local hx, hy, hz = getCharBonePosition(ped, 8)
```

## `getCharWeapon`

```lua
getCharWeapon(ped)
```
**Returns:** weapon id

Currently selected weapon.

```lua
print(getCharWeapon(ped))
```

## `getCharAmmo`

```lua
getCharAmmo(ped)
```
**Returns:** total, clip

Ammo totals for the current weapon.

```lua
local total, clip = getCharAmmo(ped)
```

## `giveWeaponToChar`

```lua
giveWeaponToChar(ped, weapon, ammo)
```
**Returns:** bool

Gives a weapon and ammo.

```lua
giveWeaponToChar(ped, 31, 500)
```

## `setCurrentCharWeapon`

```lua
setCurrentCharWeapon(ped, weapon)
```

Selects a weapon.

```lua
setCurrentCharWeapon(ped, 31)
```

## `isCharDead`

```lua
isCharDead(ped)
```
**Returns:** bool

True when the ped is dead.

```lua
if isCharDead(ped) then end
```

## `isCharOnFoot`

```lua
isCharOnFoot(ped)
```
**Returns:** bool

True when the ped is not in a vehicle.

```lua
print(isCharOnFoot(ped))
```

## `isCharInAnyCar`

```lua
isCharInAnyCar(ped)
```
**Returns:** bool

True when in any car.

```lua
print(isCharInAnyCar(ped))
```

## `isCharInAnyBoat`

```lua
isCharInAnyBoat(ped)
```
**Returns:** bool

True when in a boat.

```lua
print(isCharInAnyBoat(ped))
```

## `isCharInAnyHeli`

```lua
isCharInAnyHeli(ped)
```
**Returns:** bool

True when in a helicopter.

```lua
print(isCharInAnyHeli(ped))
```

## `isCharInAnyPlane`

```lua
isCharInAnyPlane(ped)
```
**Returns:** bool

True when in a plane.

```lua
print(isCharInAnyPlane(ped))
```

## `isCharInAnyBike`

```lua
isCharInAnyBike(ped)
```
**Returns:** bool

True when on a bike or BMX.

```lua
print(isCharInAnyBike(ped))
```

## `getCharCar`

```lua
getCharCar(ped)
```
**Returns:** vehicle

Vehicle handle the ped is in, or 0.

```lua
local car = getCharCar(ped)
```

## `setCharVisible`

```lua
setCharVisible(ped, visible)
```

Shows or hides a ped.

```lua
setCharVisible(ped, false)
```

## `setCharCollision`

```lua
setCharCollision(ped, enabled)
```

Enables or disables ped collision.

```lua
setCharCollision(ped, false)
```

## `getCharPointer`

```lua
getCharPointer(ped)
```
**Returns:** ptr

Native pointer for memory access.

```lua
print(getCharPointer(ped))
```

## `getCharPointerHandle`

```lua
getCharPointerHandle(ptr)
```
**Returns:** ped

Handle from a native pointer.

```lua
local ped = getCharPointerHandle(ptr)
```

