# Opcodes

| Function | Signature | Returns |
| --- | --- | --- |
| [`runOpcode`](#runopcode) | `runOpcode(opcode, args, resultTypes)` | ... |
| [`Port opcode 0x7F01`](#port-opcode-0x7f01) | `runOpcode(0x7F01, {{"i", enabled}}, "")` |  |
| [`Port opcode 0x7F02`](#port-opcode-0x7f02) | `runOpcode(0x7F02, {{"i", enabled}}, "")` |  |

## `runOpcode`

```lua
runOpcode(opcode, args, resultTypes)
```
**Returns:** ... · **PORT extension**

Calls an SCM opcode through the game VM. args is a table of {type, value}; types: i, f, b, ped, car, obj, g, l. resultTypes is a string of i, f, b, ped, car, obj. Example: GET_CHAR_COORDINATES (0x00A0).

```lua
local x, y, z = runOpcode(0x00A0, {{"ped", playerPed}}, "fff")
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

Port opcode: toggles the HUD/UI aspect fix (height-based HUD, radar, text and menu scaling). On by default in this build; widescreen.lua enables it only on wide canvases.

```lua
runOpcode(0x7F02, {{"i", 1}}, "")
```

