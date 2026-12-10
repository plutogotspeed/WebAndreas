# Memory & script variables

| Function | Signature | Returns |
| --- | --- | --- |
| [`readMemory`](#readmemory) | `readMemory(address, size)` | int |
| [`writeMemory`](#writememory) | `writeMemory(address, size, value)` |  |
| [`getStructElement`](#getstructelement) | `getStructElement(address, offset)` | int |
| [`setStructElement`](#setstructelement) | `setStructElement(address, offset, value)` |  |
| [`getStructFloatElement`](#getstructfloatelement) | `getStructFloatElement(address, offset)` | float |
| [`setStructFloatElement`](#setstructfloatelement) | `setStructFloatElement(address, offset, value)` |  |
| [`getGameGlobal`](#getgameglobal) | `getGameGlobal(index)` | int |
| [`setGameGlobal`](#setgameglobal) | `setGameGlobal(index, value)` |  |
| [`getGameGlobalFloat`](#getgameglobalfloat) | `getGameGlobalFloat(index)` | float |
| [`setGameGlobalFloat`](#setgameglobalfloat) | `setGameGlobalFloat(index, value)` |  |

## `readMemory`

```lua
readMemory(address, size)
```
**Returns:** int

Reads 1, 2, 4 or 8 bytes.

```lua
local hp = readMemory(getCharPointer(ped) + 0x540, 4)
```

## `writeMemory`

```lua
writeMemory(address, size, value)
```

Writes 1, 2, 4 or 8 bytes.

```lua
writeMemory(ptr + 0x540, 4, 100)
```

## `getStructElement`

```lua
getStructElement(address, offset)
```
**Returns:** int

Reads an int32 at address + offset.

```lua
local v = getStructElement(ptr, 0x540)
```

## `setStructElement`

```lua
setStructElement(address, offset, value)
```

Writes an int32.

```lua
setStructElement(ptr, 0x540, 100)
```

## `getStructFloatElement`

```lua
getStructFloatElement(address, offset)
```
**Returns:** float

Reads a float.

```lua
local hp = getStructFloatElement(ptr, 0x540)
```

## `setStructFloatElement`

```lua
setStructFloatElement(address, offset, value)
```

Writes a float.

```lua
setStructFloatElement(ptr, 0x540, 100)
```

## `getGameGlobal`

```lua
getGameGlobal(index)
```
**Returns:** int

Reads a script global by index.

```lua
print(getGameGlobal(0))
```

## `setGameGlobal`

```lua
setGameGlobal(index, value)
```

Writes a script global.

```lua
setGameGlobal(0, 1)
```

## `getGameGlobalFloat`

```lua
getGameGlobalFloat(index)
```
**Returns:** float

Reads a script global as float.

```lua
print(getGameGlobalFloat(0))
```

## `setGameGlobalFloat`

```lua
setGameGlobalFloat(index, value)
```

Writes a script global as float.

```lua
setGameGlobalFloat(0, 1.5)
```

