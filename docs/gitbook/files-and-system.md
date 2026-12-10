# Files & system

| Function | Signature | Returns |
| --- | --- | --- |
| [`fileExists`](#fileexists) | `fileExists(path)` | bool |
| [`readFile`](#readfile) | `readFile(path)` | string or nil |
| [`writeFile`](#writefile) | `writeFile(path, data)` | bool |

## `fileExists`

```lua
fileExists(path)
```
**Returns:** bool · **PORT extension**

Checks a path in the wasm file system.

```lua
if fileExists("data/handling.cfg") then end
```

## `readFile`

```lua
readFile(path)
```
**Returns:** string or nil · **PORT extension**

Reads a whole file (up to 32 MB).

```lua
local text = readFile("moonloader/config.txt")
```

## `writeFile`

```lua
writeFile(path, data)
```
**Returns:** bool · **PORT extension**

Writes a whole file.

```lua
writeFile("moonloader/out.txt", "hello")
```

