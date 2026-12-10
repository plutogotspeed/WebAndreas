# Rendering helpers

| Function | Signature | Returns |
| --- | --- | --- |
| [`renderDrawLine`](#renderdrawline) | `renderDrawLine(x1, y1, x2, y2, width, argb)` |  |
| [`renderDrawBox`](#renderdrawbox) | `renderDrawBox(x, y, w, h, argb)` |  |
| [`renderDrawRect`](#renderdrawrect) | `renderDrawRect(x, y, w, h, argb)` |  |
| [`renderDrawBoxWithBorder`](#renderdrawboxwithborder) | `renderDrawBoxWithBorder(x, y, w, h, argb, border, borderArgb)` |  |
| [`renderDrawPolygon`](#renderdrawpolygon) | `renderDrawPolygon(x, y, w, h, corners, rotation, argb)` |  |
| [`renderGetFontDrawTextLength`](#rendergetfontdrawtextlength) | `renderGetFontDrawTextLength(font, text)` | float |
| [`renderGetFontDrawHeight`](#rendergetfontdrawheight) | `renderGetFontDrawHeight(font)` | float |
| [`renderFontDrawText`](#renderfontdrawtext) | `renderFontDrawText(font, text, x, y, argb)` |  |
| [`renderCreateFont`](#rendercreatefont) | `renderCreateFont(path, size)` | int |
| [`renderLoadFont`](#renderloadfont) | `renderLoadFont(path, size)` | int |
| [`renderReleaseFont`](#renderreleasefont) | `renderReleaseFont(font)` |  |
| [`renderSetRenderState`](#rendersetrenderstate) | `renderSetRenderState(...)` |  |
| [`renderBegin`](#renderbegin) | `renderBegin(...)` |  |
| [`renderEnd`](#renderend) | `renderEnd()` |  |
| [`renderColor`](#rendercolor) | `renderColor(argb)` |  |
| [`renderVertex`](#rendervertex) | `renderVertex(x, y)` |  |
| [`renderSetTexCoord`](#rendersettexcoord) | `renderSetTexCoord(u, v)` |  |
| [`renderBindTexture`](#renderbindtexture) | `renderBindTexture(texture)` |  |
| [`renderDrawTexture`](#renderdrawtexture) | `renderDrawTexture(texture, x, y, w, h)` |  |
| [`renderReleaseTexture`](#renderreleasetexture) | `renderReleaseTexture(texture)` |  |
| [`renderLoadTextureFromFile`](#renderloadtexturefromfile) | `renderLoadTextureFromFile(path)` | 0 |
| [`renderLoadTextureFromFileInMemory`](#renderloadtexturefromfileinmemory) | `renderLoadTextureFromFileInMemory(data)` | 0 |
| [`renderGetTextureStruct`](#rendergettexturestruct) | `renderGetTextureStruct(texture)` | 0 |
| [`renderGetTextureSprite`](#rendergettexturesprite) | `renderGetTextureSprite(texture)` | 0 |
| [`renderGetTextureSize`](#rendergettexturesize) | `renderGetTextureSize(texture)` | 0, 0 |
| [`renderGetFontCharWidth`](#rendergetfontcharwidth) | `renderGetFontCharWidth(font, ch)` | 0 |
| [`renderGetFontCharIndexAt`](#rendergetfontcharindexat) | `renderGetFontCharIndexAt(font, x)` | 0 |

## `renderDrawLine`

```lua
renderDrawLine(x1, y1, x2, y2, width, argb)
```

Draws a line with ImGui.

```lua
renderDrawLine(10, 10, 100, 100, 2, 0xFFFF0000)
```

## `renderDrawBox`

```lua
renderDrawBox(x, y, w, h, argb)
```

Filled rectangle.

```lua
renderDrawBox(10, 10, 100, 40, 0x80000000)
```

## `renderDrawRect`

```lua
renderDrawRect(x, y, w, h, argb)
```

Alias of renderDrawBox.

```lua
renderDrawRect(10, 10, 100, 40, 0x80000000)
```

## `renderDrawBoxWithBorder`

```lua
renderDrawBoxWithBorder(x, y, w, h, argb, border, borderArgb)
```

Filled rectangle with a border.

```lua
renderDrawBoxWithBorder(10, 10, 100, 40, 0x80000000, 1, 0xFFFFFFFF)
```

## `renderDrawPolygon`

```lua
renderDrawPolygon(x, y, w, h, corners, rotation, argb)
```

Regular polygon.

```lua
renderDrawPolygon(50, 50, 20, 20, 6, 0, 0xFFFF0000)
```

## `renderGetFontDrawTextLength`

```lua
renderGetFontDrawTextLength(font, text)
```
**Returns:** float

Measured text width.

```lua
local w = renderGetFontDrawTextLength(1, "hello")
```

## `renderGetFontDrawHeight`

```lua
renderGetFontDrawHeight(font)
```
**Returns:** float

Text line height.

```lua
local h = renderGetFontDrawHeight(1)
```

## `renderFontDrawText`

```lua
renderFontDrawText(font, text, x, y, argb)
```

Draws text with ImGui.

```lua
renderFontDrawText(1, "hello", 10, 10, 0xFFFFFFFF)
```

## `renderCreateFont`

```lua
renderCreateFont(path, size)
```
**Returns:** int

Loads a TTF/OTF from the game file system and returns its ImGui font id. Call at script start.

```lua
local font = renderCreateFont("moonloader/font.ttf", 24)
```

## `renderLoadFont`

```lua
renderLoadFont(path, size)
```
**Returns:** int

Alias of renderCreateFont for custom fonts.

```lua
local font = renderLoadFont("moonloader/font.ttf", 24)
```

## `renderReleaseFont`

```lua
renderReleaseFont(font)
```

Compatibility stub.

```lua
renderReleaseFont(font)
```

## `renderSetRenderState`

```lua
renderSetRenderState(...)
```

Compatibility stub.

```lua
renderSetRenderState(0, 0)
```

## `renderBegin`

```lua
renderBegin(...)
```

Compatibility stub.

```lua
renderBegin(0)
```

## `renderEnd`

```lua
renderEnd()
```

Compatibility stub.

```lua
renderEnd()
```

## `renderColor`

```lua
renderColor(argb)
```

Compatibility stub.

```lua
renderColor(0xFFFFFFFF)
```

## `renderVertex`

```lua
renderVertex(x, y)
```

Compatibility stub.

```lua
renderVertex(1, 1)
```

## `renderSetTexCoord`

```lua
renderSetTexCoord(u, v)
```

Compatibility stub.

```lua
renderSetTexCoord(0, 0)
```

## `renderBindTexture`

```lua
renderBindTexture(texture)
```

Compatibility stub.

```lua
renderBindTexture(tex)
```

## `renderDrawTexture`

```lua
renderDrawTexture(texture, x, y, w, h)
```

Compatibility stub.

```lua
renderDrawTexture(tex, 0, 0, 100, 100)
```

## `renderReleaseTexture`

```lua
renderReleaseTexture(texture)
```

Compatibility stub.

```lua
renderReleaseTexture(tex)
```

## `renderLoadTextureFromFile`

```lua
renderLoadTextureFromFile(path)
```
**Returns:** 0

Stub in this build.

```lua
local tex = renderLoadTextureFromFile("a.png")
```

## `renderLoadTextureFromFileInMemory`

```lua
renderLoadTextureFromFileInMemory(data)
```
**Returns:** 0

Stub in this build.

```lua
local tex = renderLoadTextureFromFileInMemory(data)
```

## `renderGetTextureStruct`

```lua
renderGetTextureStruct(texture)
```
**Returns:** 0

Stub in this build.

```lua
local s = renderGetTextureStruct(tex)
```

## `renderGetTextureSprite`

```lua
renderGetTextureSprite(texture)
```
**Returns:** 0

Stub in this build.

```lua
local s = renderGetTextureSprite(tex)
```

## `renderGetTextureSize`

```lua
renderGetTextureSize(texture)
```
**Returns:** 0, 0

Stub in this build.

```lua
local w, h = renderGetTextureSize(tex)
```

## `renderGetFontCharWidth`

```lua
renderGetFontCharWidth(font, ch)
```
**Returns:** 0

Stub in this build.

```lua
print(renderGetFontCharWidth(1, "A"))
```

## `renderGetFontCharIndexAt`

```lua
renderGetFontCharIndexAt(font, x)
```
**Returns:** 0

Stub in this build.

```lua
print(renderGetFontCharIndexAt(1, 10))
```

