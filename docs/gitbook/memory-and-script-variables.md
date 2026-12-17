# Memory & script variables

| Function | Signature | Returns |
| --- | --- | --- |
| [`readMemory`](#readmemory) | `readMemory(address, size, virtualProtect)` | int |
| [`writeMemory`](#writememory) | `writeMemory(address, size, value, virtualProtect)` |  |
| [`setShaderUniform`](#setshaderuniform) | `setShaderUniform(name, value)` | bool |
| [`streamerPrefetch`](#streamerprefetch) | `streamerPrefetch(path)` | int |
| [`streamerStatus`](#streamerstatus) | `streamerStatus(slot)` | int |
| [`dumpMapperMisses`](#dumpmappermisses) | `dumpMapperMisses()` |  |
| [`getMapperMisses`](#getmappermisses) | `getMapperMisses()` | string |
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
readMemory(address, size, virtualProtect)
```
**Returns:** int · **PORT extension**

Reads 1, 2, 4 or 8 bytes through the unified classic-PC-address mapper. virtualProtect is accepted and ignored. Unmapped addresses return 0 and are logged once (see getMapperMisses).

```lua
local hp = readMemory(getCharPointer(ped) + 0x540, 4)
```

## `writeMemory`

```lua
writeMemory(address, size, value, virtualProtect)
```
**PORT extension**

Writes 1, 2, 4 or 8 bytes through the unified mapper. virtualProtect is accepted and ignored.

```lua
writeMemory(ptr + 0x540, 4, 100)
```

## `setShaderUniform`

```lua
setShaderUniform(name, value)
```
**Returns:** bool · **PORT extension**

Sets a renderer-facing uniform: timecycle_r/g/b/a, bloom, saturation, vibrance, contrast, gamma, hue, temperature/warmth, vignette, fov, aspect, weather, extra0..extra7. The renderer reads the state per frame (the built-in Vibrant Visuals mod uses this preset); scripts never call WebGL.

```lua
setShaderUniform("vibrance", 0.4)
```

## `streamerPrefetch`

```lua
streamerPrefetch(path)
```
**Returns:** int · **PORT extension**

Asks the page to prefetch an asset file into the chunk/HTTP cache while the game keeps running. Returns a shared status slot, or -1 when no page cache is attached. The streamer.lua module wraps this.

```lua
local slot = streamerPrefetch("moonloader/my-object.dff")
```

## `streamerStatus`

```lua
streamerStatus(slot)
```
**Returns:** int · **PORT extension**

Shared prefetch status: 0 loading, 1 ready, 2 failed. streamer.lua polls this to avoid blocking the frame.

```lua
print(streamerStatus(slot))
```

## `dumpMapperMisses`

```lua
dumpMapperMisses()
```
**PORT extension**

Prints the deduplicated unmapped-address/offset report to the page log.

```lua
dumpMapperMisses()
```

## `getMapperMisses`

```lua
getMapperMisses()
```
**Returns:** string · **PORT extension**

Returns the deduplicated mapper miss report.

```lua
print(getMapperMisses())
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

