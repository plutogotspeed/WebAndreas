# Time & clocks

| Function | Signature | Returns |
| --- | --- | --- |
| [`getGameTimer`](#getgametimer) | `getGameTimer()` | ms |
| [`gameClock`](#gameclock) | `gameClock()` | h, m |
| [`localClock`](#localclock) | `localClock()` | h, m, s |
| [`getTimeOfDay`](#gettimeofday) | `getTimeOfDay()` | h, m |
| [`setTimeOfDay`](#settimeofday) | `setTimeOfDay(h, m)` |  |

## `getGameTimer`

```lua
getGameTimer()
```
**Returns:** ms

Milliseconds since the game started.

```lua
local now = getGameTimer()
```

## `gameClock`

```lua
gameClock()
```
**Returns:** h, m

In-game clock hours and minutes.

```lua
local h, m = gameClock()
```

## `localClock`

```lua
localClock()
```
**Returns:** h, m, s

Local real clock.

```lua
local h, m, s = localClock()
```

## `getTimeOfDay`

```lua
getTimeOfDay()
```
**Returns:** h, m

Game time of day.

```lua
local h, m = getTimeOfDay()
```

## `setTimeOfDay`

```lua
setTimeOfDay(h, m)
```

Sets the game clock.

```lua
setTimeOfDay(12, 0)
```

