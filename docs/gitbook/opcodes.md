# Opcodes

| Function | Signature | Returns |
| --- | --- | --- |
| [`runOpcode`](#runopcode) | `runOpcode(opcode, args, resultTypes)` | ... |
| [`Opcode 00BF get time`](#opcode-00bf-get-time) | `runOpcode(0x00BF, {}, "ii")` | int, int |
| [`Opcode 00C0 set time`](#opcode-00c0-set-time) | `runOpcode(0x00C0, {{"i", hours}, {"i", minutes}}, "")` |  |
| [`Opcode 01B6 force weather`](#opcode-01b6-force-weather) | `runOpcode(0x01B6, {{"i", weather}}, "")` |  |
| [`Opcode 0337 set char visible`](#opcode-0337-set-char-visible) | `runOpcode(0x0337, {{"ped", ped}, {"i", visible}}, "")` |  |
| [`Opcode 00AA get car position`](#opcode-00aa-get-car-position) | `runOpcode(0x00AA, {{"c", car}}, "fff")` | float, float, float |
| [`Opcode 02E0 is char shooting`](#opcode-02e0-is-char-shooting) | `runOpcode(0x02E0, {{"ped", ped}}, "b")` | bool |
| [`Port opcode 0x7F01`](#port-opcode-0x7f01) | `runOpcode(0x7F01, {{"i", enabled}}, "")` |  |
| [`Port opcode 0x7F02`](#port-opcode-0x7f02) | `runOpcode(0x7F02, {{"i", enabled}}, "")` |  |
| [`CLEO 0A8C write_memory`](#cleo-0a8c-write-memory) | `runOpcode(0x0A8C, {{"i", address}, {"i", size}, {"i", value}, {"i", virtualProtect}}, "")` | bool |
| [`CLEO 0A8D read_memory`](#cleo-0a8d-read-memory) | `runOpcode(0x0A8D, {{"i", address}, {"i", size}, {"i", virtualProtect}}, "i")` | int |

## `runOpcode`

```lua
runOpcode(opcode, args, resultTypes)
```
**Returns:** ... · **PORT extension**

Calls an SCM opcode through the game VM. args is a table of {type, value}; types: i, f, b, ped, car, obj, g, l. resultTypes is a string of i, f, b, ped, car, obj. Example: GET_CHAR_COORDINATES (0x00A0).

```lua
local x, y, z = runOpcode(0x00A0, {{"ped", playerPed}}, "fff")
```

## `Opcode 00BF get time`

```lua
runOpcode(0x00BF, {}, "ii")
```
**Returns:** int, int · **PORT extension**

GET_TIME_OF_DAY: returns game clock hours and minutes.

```lua
local hours, minutes = runOpcode(0x00BF, {}, "ii")
```

## `Opcode 00C0 set time`

```lua
runOpcode(0x00C0, {{"i", hours}, {"i", minutes}}, "")
```
**PORT extension**

SET_TIME_OF_DAY: sets the game clock.

```lua
runOpcode(0x00C0, {{"i", 12}, {"i", 0}}, "")
```

## `Opcode 01B6 force weather`

```lua
runOpcode(0x01B6, {{"i", weather}}, "")
```
**PORT extension**

FORCE_WEATHER_NOW: sets current and next weather immediately.

```lua
runOpcode(0x01B6, {{"i", 1}}, "")
```

## `Opcode 0337 set char visible`

```lua
runOpcode(0x0337, {{"ped", ped}, {"i", visible}}, "")
```
**PORT extension**

SET_CHAR_VISIBLE: shows or hides a ped.

```lua
runOpcode(0x0337, {{"ped", playerPed}, {"i", 0}}, "")
```

## `Opcode 00AA get car position`

```lua
runOpcode(0x00AA, {{"c", car}}, "fff")
```
**Returns:** float, float, float · **PORT extension**

GET_CAR_COORDINATES: returns the vehicle position.

```lua
local x, y, z = runOpcode(0x00AA, {{"c", car}}, "fff")
```

## `Opcode 02E0 is char shooting`

```lua
runOpcode(0x02E0, {{"ped", ped}}, "b")
```
**Returns:** bool · **PORT extension**

IS_CHAR_SHOOTING: true while the ped is firing.

```lua
local firing = runOpcode(0x02E0, {{"ped", playerPed}}, "b")
```

## `Port opcode 0x7F01`

```lua
runOpcode(0x7F01, {{"i", enabled}}, "")
```
**PORT extension**

Port opcode: sets the game widescreen option and clears cinematic bars. Used by widescreen.lua.

```lua
runOpcode(0x7F01, {{"i", 1}}, "")
```

## `Port opcode 0x7F02`

```lua
runOpcode(0x7F02, {{"i", enabled}}, "")
```
**PORT extension**

Port opcode: toggles the HUD/UI aspect fix (height-based HUD, radar, text and menu scaling). Off by default; the MODS Widescreen toggle (or widescreen.lua) enables it only on wide canvases.

```lua
runOpcode(0x7F02, {{"i", 1}}, "")
```

## `CLEO 0A8C write_memory`

```lua
runOpcode(0x0A8C, {{"i", address}, {"i", size}, {"i", value}, {"i", virtualProtect}}, "")
```
**Returns:** bool · **PORT extension**

CLEO write_memory: writes 1, 2, 4 or 8 bytes at a real PC address. virtualProtect is accepted and ignored. Native CLEO scripts use the same opcode.

```lua
runOpcode(0x0A8C, {{"i", 0xBA6793}, {"i", 1}, {"i", 1}, {"i", 1}}, "")
```

## `CLEO 0A8D read_memory`

```lua
runOpcode(0x0A8D, {{"i", address}, {"i", size}, {"i", virtualProtect}}, "i")
```
**Returns:** int · **PORT extension**

CLEO read_memory: reads 1, 2, 4 or 8 bytes from a real PC address. Native CLEO scripts use the same opcode.

```lua
local value = runOpcode(0x0A8D, {{"i", 0xBA6793}, {"i", 1}, {"i", 1}}, "i")
```

