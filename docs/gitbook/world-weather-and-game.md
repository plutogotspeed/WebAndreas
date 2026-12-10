# World, weather & game

| Function | Signature | Returns |
| --- | --- | --- |
| [`getWeather`](#getweather) | `getWeather()` | int |
| [`setWeather`](#setweather) | `setWeather(id)` |  |
| [`forceWeather`](#forceweather) | `forceWeather(id)` |  |
| [`releaseWeather`](#releaseweather) | `releaseWeather()` |  |
| [`getGameSpeed`](#getgamespeed) | `getGameSpeed()` | float |
| [`setGameSpeed`](#setgamespeed) | `setGameSpeed(scale)` |  |
| [`getGroundZFor3dCoord`](#getgroundzfor3dcoord) | `getGroundZFor3dCoord(x, y, z)` | z, found |

## `getWeather`

```lua
getWeather()
```
**Returns:** int

Current weather id.

```lua
print(getWeather())
```

## `setWeather`

```lua
setWeather(id)
```

Forces weather immediately.

```lua
setWeather(8)
```

## `forceWeather`

```lua
forceWeather(id)
```

Forces the next weather type.

```lua
forceWeather(8)
```

## `releaseWeather`

```lua
releaseWeather()
```

Returns weather to normal progression.

```lua
releaseWeather()
```

## `getGameSpeed`

```lua
getGameSpeed()
```
**Returns:** float

Game time scale.

```lua
print(getGameSpeed())
```

## `setGameSpeed`

```lua
setGameSpeed(scale)
```

Changes game speed (0.1-10).

```lua
setGameSpeed(0.5)
```

## `getGroundZFor3dCoord`

```lua
getGroundZFor3dCoord(x, y, z)
```
**Returns:** z, found

Ground height under a point.

```lua
local z, hit = getGroundZFor3dCoord(x, y, z)
```

