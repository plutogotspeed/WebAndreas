# Player

| Function | Signature | Returns |
| --- | --- | --- |
| [`printStringNow`](#printstringnow) | `printStringNow(text, time)` |  |
| [`printBig`](#printbig) | `printBig(text, time, style)` |  |
| [`printHelpString`](#printhelpstring) | `printHelpString(text)` |  |
| [`getPlayerChar`](#getplayerchar) | `getPlayerChar()` | ped |
| [`getPlayerMoney`](#getplayermoney) | `getPlayerMoney()` | int |
| [`givePlayerMoney`](#giveplayermoney) | `givePlayerMoney(amount)` |  |
| [`getPlayerHealth`](#getplayerhealth) | `getPlayerHealth()` | float |
| [`setPlayerHealth`](#setplayerhealth) | `setPlayerHealth(hp)` |  |
| [`getPlayerArmour`](#getplayerarmour) | `getPlayerArmour()` | float |
| [`setPlayerArmour`](#setplayerarmour) | `setPlayerArmour(armour)` |  |
| [`getPlayerModel`](#getplayermodel) | `getPlayerModel()` | int |
| [`getPlayerWantedLevel`](#getplayerwantedlevel) | `getPlayerWantedLevel()` | int |
| [`setPlayerWantedLevel`](#setplayerwantedlevel) | `setPlayerWantedLevel(level)` |  |
| [`clearWantedLevel`](#clearwantedlevel) | `clearWantedLevel()` |  |

## `printStringNow`

```lua
printStringNow(text, time)
```

Shows a short on-screen message.

```lua
printStringNow("Hello", 2000)
```

## `printBig`

```lua
printBig(text, time, style)
```

Shows a native big message.

```lua
printBig("WASTED", 2000, 0)
```

## `printHelpString`

```lua
printHelpString(text)
```

Shows a help box message.

```lua
printHelpString("Press F6 for GPS")
```

## `getPlayerChar`

```lua
getPlayerChar()
```
**Returns:** ped

The player ped handle.

```lua
local ped = getPlayerChar()
```

## `getPlayerMoney`

```lua
getPlayerMoney()
```
**Returns:** int

Current player money.

```lua
print(getPlayerMoney())
```

## `givePlayerMoney`

```lua
givePlayerMoney(amount)
```

Adds money (negative subtracts).

```lua
givePlayerMoney(5000)
```

## `getPlayerHealth`

```lua
getPlayerHealth()
```
**Returns:** float

Player health.

```lua
print(getPlayerHealth())
```

## `setPlayerHealth`

```lua
setPlayerHealth(hp)
```

Sets player health.

```lua
setPlayerHealth(100)
```

## `getPlayerArmour`

```lua
getPlayerArmour()
```
**Returns:** float

Player armour.

```lua
print(getPlayerArmour())
```

## `setPlayerArmour`

```lua
setPlayerArmour(armour)
```

Sets player armour.

```lua
setPlayerArmour(100)
```

## `getPlayerModel`

```lua
getPlayerModel()
```
**Returns:** int

Player model id.

```lua
print(getPlayerModel())
```

## `getPlayerWantedLevel`

```lua
getPlayerWantedLevel()
```
**Returns:** int

Current wanted stars.

```lua
print(getPlayerWantedLevel())
```

## `setPlayerWantedLevel`

```lua
setPlayerWantedLevel(level)
```

Sets wanted stars (0-6).

```lua
setPlayerWantedLevel(3)
```

## `clearWantedLevel`

```lua
clearWantedLevel()
```

Clears the wanted level and police pursuit.

```lua
clearWantedLevel()
```

