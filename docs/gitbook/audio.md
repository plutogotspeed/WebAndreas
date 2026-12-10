# Audio

| Function | Signature | Returns |
| --- | --- | --- |
| [`playAudioStream`](#playaudiostream) | `playAudioStream(url, loop, volume)` | id |
| [`stopAudioStream`](#stopaudiostream) | `stopAudioStream(id)` |  |
| [`setAudioStreamVolume`](#setaudiostreamvolume) | `setAudioStreamVolume(id, volume)` |  |
| [`setAudioStreamPos`](#setaudiostreampos) | `setAudioStreamPos(id, x, y, z)` |  |
| [`setAudioListenerPos`](#setaudiolistenerpos) | `setAudioListenerPos(x, y, z)` |  |
| [`playFrontendSound`](#playfrontendsound) | `playFrontendSound(event, volume)` |  |

## `playAudioStream`

```lua
playAudioStream(url, loop, volume)
```
**Returns:** id

Plays an MP3/WAV/OGG URL (or data URI) through the page; returns a stream id.

```lua
local id = playAudioStream("game/moonloader/beep.wav", false, 0.5)
```

## `stopAudioStream`

```lua
stopAudioStream(id)
```

Stops and releases a custom stream.

```lua
stopAudioStream(id)
```

## `setAudioStreamVolume`

```lua
setAudioStreamVolume(id, volume)
```

Sets a stream volume (0-1).

```lua
setAudioStreamVolume(id, 0.25)
```

## `setAudioStreamPos`

```lua
setAudioStreamPos(id, x, y, z)
```

Makes a stream positional via a Web Audio panner.

```lua
setAudioStreamPos(id, x, y, z)
```

## `setAudioListenerPos`

```lua
setAudioListenerPos(x, y, z)
```

Moves the Web Audio listener used by positional streams.

```lua
setAudioListenerPos(cx, cy, cz)
```

## `playFrontendSound`

```lua
playFrontendSound(event, volume)
```
**PORT extension**

Plays a native frontend audio event through the game mixer.

```lua
playFrontendSound(1, 0.0)
```

