# WebAndreas Lua API

The wasm port embeds a MoonLoader-compatible Lua 5.1 runtime. This GitBook is generated from the same catalogue as
the in-game **LUA API DOCS** page, so every function registered in the build is listed with its signature and an example.

Port extensions are marked **PORT**. Everything else uses the MoonLoader name; behaviour may be a subset of desktop
MoonLoader (no FFI, LuaJIT bytecode, SAMPFUNCS/SA-MP, D3D9 or native plugins).

## Getting started

A script is a `.lua` file in `moonloader/` with a `main` function:

```lua
script_name("Hello")
function main()
    print("loaded")
    while true do
        if wasKeyPressed(0x76) then
            print("F7")
        end
        wait(0)
    end
end
```

Use `wait(ms)` inside every loop. Entity handles are the values returned by `getPlayerChar`,
`createCar`, `getAllPeds` and the other entity functions.

## Opcode bridge

`runOpcode(opcode, args, resultTypes)` calls an SCM command through the game VM. The caller provides the types
because the VM has no signature table. Each argument is `{"type", value}`:

| Type | Meaning |
| --- | --- |
| `i` | 32-bit integer |
| `f` | 32-bit float |
| `b` | boolean (integer) |
| `ped` / `car` / `obj` | Moon entity handle, translated to a script handle |
| `g` / `l` | script global/local variable index |

Result letters are `i`, `f`, `b` (compare flag), `ped`, `car`, `obj`. Results keep the opcode’s native units:
GET_CHAR_HEADING (`0x0172`) is degrees with `"f"`; GET_CHAR_HEALTH (`0x0226`) is an int with `"i"`.

```lua
-- GET_CHAR_COORDINATES
local x, y, z = runOpcode(0x00A0, {{"ped", playerPed}}, "fff")

-- SET_CHAR_COORDINATES
runOpcode(0x00A1, {{"ped", playerPed}, {"f", x}, {"f", y}, {"f", z + 1}})
```

Not every command is safe outside a real script. Use ordinary getters, setters and actions; avoid GOTO, GOSUB,
WAIT and mission-control commands.

## Full reference

Use the pages in the table of contents. The catalogue is generated from `port/web/www/lua-api.js`; run
`node port/web/make-gitbook-docs.js docs/gitbook` after editing it.
