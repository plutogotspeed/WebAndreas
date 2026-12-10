# Opcodes

| Function | Signature | Returns |
| --- | --- | --- |
| [`runOpcode`](#runopcode) | `runOpcode(opcode, args, resultTypes)` | ... |

## `runOpcode`

```lua
runOpcode(opcode, args, resultTypes)
```
**Returns:** ... · **PORT extension**

Calls an SCM opcode through the game VM. args is a table of {type, value}; types: i, f, b, ped, car, obj, g, l. resultTypes is a string of i, f, b, ped, car, obj. Example: GET_CHAR_COORDINATES (0x00A0).

```lua
local x, y, z = runOpcode(0x00A0, {{"ped", playerPed}}, "fff")
```

