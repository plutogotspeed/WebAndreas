# Script, events & metadata

| Function | Signature | Returns |
| --- | --- | --- |
| [`wait`](#wait) | `wait(ms)` |  |
| [`print`](#print) | `print(...)` |  |
| [`script_name`](#script-name) | `script_name(name)` |  |
| [`script_author`](#script-author) | `script_author(name)` |  |
| [`script_authors`](#script-authors) | `script_authors(...)` |  |
| [`script_version`](#script-version) | `script_version(version)` |  |
| [`script_description`](#script-description) | `script_description(text)` |  |
| [`script_moonloader`](#script-moonloader) | `script_moonloader(version)` |  |
| [`script_properties`](#script-properties) | `script_properties(...)` |  |
| [`script_url`](#script-url) | `script_url(url)` |  |
| [`thisScript`](#thisscript) | `thisScript()` | handle |
| [`addEventHandler`](#addeventhandler) | `addEventHandler(name, fn)` |  |
| [`removeEventHandler`](#removeeventhandler) | `removeEventHandler(name, fn)` |  |
| [`lua_thread.create`](#lua-thread-create) | `lua_thread.create(fn)` | id |
| [`onScriptTerminate`](#onscriptterminate) | `addEventHandler("onScriptTerminate", fn)` |  |
| [`onExitScript`](#onexitscript) | `addEventHandler("onExitScript", fn)` |  |
| [`isGameWindowForeground`](#isgamewindowforeground) | `isGameWindowForeground()` | bool |
| [`getMoonloaderVersion`](#getmoonloaderversion) | `getMoonloaderVersion()` | int |
| [`getGameVersion`](#getgameversion) | `getGameVersion()` | int |
| [`isGameVersionOriginal`](#isgameversionoriginal) | `isGameVersionOriginal()` | bool |
| [`isCleoLoaded`](#iscleoloaded) | `isCleoLoaded()` | bool |
| [`isOpcodesAvailable`](#isopcodesavailable) | `isOpcodesAvailable()` | bool |
| [`isSampLoaded`](#issamploaded) | `isSampLoaded()` | bool |
| [`isSampfuncsLoaded`](#issampfuncsloaded) | `isSampfuncsLoaded()` | bool |
| [`isSampAvailable`](#issampavailable) | `isSampAvailable()` | bool |
| [`getWorkingDirectory`](#getworkingdirectory) | `getWorkingDirectory()` | string |
| [`getGameDirectory`](#getgamedirectory) | `getGameDirectory()` | string |
| [`getScreenResolution`](#getscreenresolution) | `getScreenResolution()` | w, h |

## `wait`

```lua
wait(ms)
```

Suspends the current script coroutine for ms milliseconds.

```lua
wait(1000)
```

## `print`

```lua
print(...)
```

Writes the arguments to the page log with the script name.

```lua
print("hello", playerPed)
```

## `script_name`

```lua
script_name(name)
```

Sets the script name shown in logs.

```lua
script_name("My mod")
```

## `script_author`

```lua
script_author(name)
```

Sets the script author.

```lua
script_author("you")
```

## `script_authors`

```lua
script_authors(...)
```

Sets multiple authors.

```lua
script_authors("a", "b")
```

## `script_version`

```lua
script_version(version)
```

Sets the script version string.

```lua
script_version("1.0")
```

## `script_description`

```lua
script_description(text)
```

Sets the script description.

```lua
script_description("Example mod")
```

## `script_moonloader`

```lua
script_moonloader(version)
```

Declares the MoonLoader version needed.

```lua
script_moonloader(26)
```

## `script_properties`

```lua
script_properties(...)
```

Declares script properties.

```lua
script_properties("WORK_AFTER_GAME")
```

## `script_url`

```lua
script_url(url)
```

Sets the script URL.

```lua
script_url("https://example.com")
```

## `thisScript`

```lua
thisScript()
```
**Returns:** handle

Returns the current script handle.

```lua
local me = thisScript()
```

## `addEventHandler`

```lua
addEventHandler(name, fn)
```

Adds an event handler. onWindowMessage is supported.

```lua
addEventHandler("onWindowMessage", function(m, w) end)
```

## `removeEventHandler`

```lua
removeEventHandler(name, fn)
```

Removes a handler added with addEventHandler.

```lua
removeEventHandler("onWindowMessage", fn)
```

## `lua_thread.create`

```lua
lua_thread.create(fn)
```
**Returns:** id

Runs fn in a child coroutine sharing the script globals; wait() works inside it.

```lua
lua_thread.create(function() while true do wait(1000) end end)
```

## `onScriptTerminate`

```lua
addEventHandler("onScriptTerminate", fn)
```

Called when the script main function ends or errors. Do not wait in it.

```lua
addEventHandler("onScriptTerminate", function() print("bye") end)
```

## `onExitScript`

```lua
addEventHandler("onExitScript", fn)
```

Called alongside onScriptTerminate when the script stops.

```lua
addEventHandler("onExitScript", function() end)
```

## `isGameWindowForeground`

```lua
isGameWindowForeground()
```
**Returns:** bool

True when the game window has focus.

```lua
if isGameWindowForeground() then end
```

## `getMoonloaderVersion`

```lua
getMoonloaderVersion()
```
**Returns:** int

MoonLoader compatibility version.

```lua
print(getMoonloaderVersion())
```

## `getGameVersion`

```lua
getGameVersion()
```
**Returns:** int

Game version number.

```lua
print(getGameVersion())
```

## `isGameVersionOriginal`

```lua
isGameVersionOriginal()
```
**Returns:** bool

True for an original 1.0 US executable.

```lua
print(isGameVersionOriginal())
```

## `isCleoLoaded`

```lua
isCleoLoaded()
```
**Returns:** bool

Always false: the CLEO runtime is not part of this build.

```lua
if not isCleoLoaded() then end
```

## `isOpcodesAvailable`

```lua
isOpcodesAvailable()
```
**Returns:** bool

True: the Lua opcode surface and the runOpcode bridge are available.

```lua
print(isOpcodesAvailable())
```

## `isSampLoaded`

```lua
isSampLoaded()
```
**Returns:** bool

Always false: SA-MP is not present in this single-player port.

```lua
print(isSampLoaded())
```

## `isSampfuncsLoaded`

```lua
isSampfuncsLoaded()
```
**Returns:** bool

Always false.

```lua
print(isSampfuncsLoaded())
```

## `isSampAvailable`

```lua
isSampAvailable()
```
**Returns:** bool

Always false.

```lua
print(isSampAvailable())
```

## `getWorkingDirectory`

```lua
getWorkingDirectory()
```
**Returns:** string

The game working directory inside the wasm file system.

```lua
print(getWorkingDirectory())
```

## `getGameDirectory`

```lua
getGameDirectory()
```
**Returns:** string

The game install directory inside the wasm file system.

```lua
print(getGameDirectory())
```

## `getScreenResolution`

```lua
getScreenResolution()
```
**Returns:** w, h

Canvas resolution in pixels.

```lua
local w, h = getScreenResolution()
```

