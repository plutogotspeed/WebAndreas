# Input

| Function | Signature | Returns |
| --- | --- | --- |
| [`isKeyDown`](#iskeydown) | `isKeyDown(vk)` | bool |
| [`isKeyJustPressed`](#iskeyjustpressed) | `isKeyJustPressed(vk)` | bool |
| [`wasKeyPressed`](#waskeypressed) | `wasKeyPressed(vk)` | bool |
| [`wasKeyReleased`](#waskeyreleased) | `wasKeyReleased(vk)` | bool |

## `isKeyDown`

```lua
isKeyDown(vk)
```
**Returns:** bool

True while the virtual key is held.

```lua
if isKeyDown(0x57) then end
```

## `isKeyJustPressed`

```lua
isKeyJustPressed(vk)
```
**Returns:** bool

True on the frame the key went down.

```lua
if isKeyJustPressed(0x70) then end
```

## `wasKeyPressed`

```lua
wasKeyPressed(vk)
```
**Returns:** bool

True on the frame the key was pressed.

```lua
if wasKeyPressed(0x76) then end
```

## `wasKeyReleased`

```lua
wasKeyReleased(vk)
```
**Returns:** bool

True on the frame the key was released.

```lua
if wasKeyReleased(0x76) then end
```

