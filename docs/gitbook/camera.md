# Camera

| Function | Signature | Returns |
| --- | --- | --- |
| [`getCameraPosition`](#getcameraposition) | `getCameraPosition()` | x, y, z |
| [`getCameraFov`](#getcamerafov) | `getCameraFov()` | degrees |
| [`setCameraBehindPlayer`](#setcamerabehindplayer) | `setCameraBehindPlayer()` |  |
| [`restoreCameraJumpcut`](#restorecamerajumpcut) | `restoreCameraJumpcut()` |  |
| [`setCameraFade`](#setcamerafade) | `setCameraFade(seconds, out)` |  |
| [`shakeCamera`](#shakecamera) | `shakeCamera(power, x, y, z)` |  |

## `getCameraPosition`

```lua
getCameraPosition()
```
**Returns:** x, y, z

Active camera position.

```lua
local cx, cy, cz = getCameraPosition()
```

## `getCameraFov`

```lua
getCameraFov()
```
**Returns:** degrees

Active camera field of view.

```lua
print(getCameraFov())
```

## `setCameraBehindPlayer`

```lua
setCameraBehindPlayer()
```

Restores the follow camera.

```lua
setCameraBehindPlayer()
```

## `restoreCameraJumpcut`

```lua
restoreCameraJumpcut()
```

Restores the camera with a jump cut.

```lua
restoreCameraJumpcut()
```

## `setCameraFade`

```lua
setCameraFade(seconds, out)
```

Fades the screen out (true) or in (false).

```lua
setCameraFade(1.0, true)
```

## `shakeCamera`

```lua
shakeCamera(power, x, y, z)
```
**PORT extension**

Shakes the camera.

```lua
shakeCamera(1.0, x, y, z)
```

