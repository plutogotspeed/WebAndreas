# ImGui

| Function | Signature | Returns |
| --- | --- | --- |
| [`imgui.OnDraw`](#imgui-ondraw) | `imgui.OnDraw(function() ... end)` |  |
| [`imgui.OnDrawFrame`](#imgui-ondrawframe) | `imgui.OnDrawFrame(fn)` |  |
| [`imgui.OnFrame`](#imgui-onframe) | `imgui.OnFrame(fn)` |  |
| [`imgui.Begin`](#imgui-begin) | `imgui.Begin(name)` | bool |
| [`imgui.End`](#imgui-end) | `imgui.End()` |  |
| [`imgui.Text`](#imgui-text) | `imgui.Text(text)` |  |
| [`imgui.TextColored`](#imgui-textcolored) | `imgui.TextColored(argb, text)` |  |
| [`imgui.Button`](#imgui-button) | `imgui.Button(label)` | bool |
| [`imgui.Checkbox`](#imgui-checkbox) | `imgui.Checkbox(label, ImBool)` | bool |
| [`imgui.SliderFloat`](#imgui-sliderfloat) | `imgui.SliderFloat(label, ImFloat, min, max)` | bool |
| [`imgui.Separator`](#imgui-separator) | `imgui.Separator()` |  |
| [`imgui.SameLine`](#imgui-sameline) | `imgui.SameLine()` |  |
| [`imgui.Spacing`](#imgui-spacing) | `imgui.Spacing()` |  |
| [`imgui.SetNextWindowPos`](#imgui-setnextwindowpos) | `imgui.SetNextWindowPos(x, y)` |  |
| [`imgui.SetNextWindowSize`](#imgui-setnextwindowsize) | `imgui.SetNextWindowSize(w, h)` |  |
| [`imgui.ImVec2`](#imgui-imvec2) | `imgui.ImVec2(x, y)` | ImVec2 |
| [`imgui.ImBool`](#imgui-imbool) | `imgui.ImBool(value)` | ImBool |
| [`imgui.ImFloat`](#imgui-imfloat) | `imgui.ImFloat(value)` | ImFloat |
| [`imgui.ImBuffer`](#imgui-imbuffer) | `imgui.ImBuffer(text)` | ImBuffer |
| [`imgui.BeginChild`](#imgui-beginchild) | `imgui.BeginChild(name, w, h, border)` | bool |
| [`imgui.EndChild`](#imgui-endchild) | `imgui.EndChild()` |  |
| [`imgui.Selectable`](#imgui-selectable) | `imgui.Selectable(label, selected)` | bool |
| [`imgui.Columns`](#imgui-columns) | `imgui.Columns(count)` |  |
| [`imgui.NextColumn`](#imgui-nextcolumn) | `imgui.NextColumn()` |  |
| [`imgui.InputText`](#imgui-inputtext) | `imgui.InputText(label, ImBuffer)` | bool |

## `imgui.OnDraw`

```lua
imgui.OnDraw(function() ... end)
```

Registers a callback run every ImGui frame.

```lua
imgui.OnDraw(function() imgui.Text("hi") end)
```

## `imgui.OnDrawFrame`

```lua
imgui.OnDrawFrame(fn)
```

Alias of imgui.OnDraw (mimgui style).

```lua
imgui.OnDrawFrame(function() end)
```

## `imgui.OnFrame`

```lua
imgui.OnFrame(fn)
```

Alias of imgui.OnDraw.

```lua
imgui.OnFrame(function() end)
```

## `imgui.Begin`

```lua
imgui.Begin(name)
```
**Returns:** bool

Starts an ImGui window; pair with imgui.End().

```lua
if imgui.Begin("My mod") then end
```

## `imgui.End`

```lua
imgui.End()
```

Ends the current window.

```lua
imgui.End()
```

## `imgui.Text`

```lua
imgui.Text(text)
```

Draws text.

```lua
imgui.Text("hello")
```

## `imgui.TextColored`

```lua
imgui.TextColored(argb, text)
```

Draws coloured text.

```lua
imgui.TextColored(0xFFFFFFFF, "hello")
```

## `imgui.Button`

```lua
imgui.Button(label)
```
**Returns:** bool

Button; true on click.

```lua
if imgui.Button("Click") then end
```

## `imgui.Checkbox`

```lua
imgui.Checkbox(label, ImBool)
```
**Returns:** bool

Checkbox bound to an ImBool.

```lua
if imgui.Checkbox("On", enabled) then end
```

## `imgui.SliderFloat`

```lua
imgui.SliderFloat(label, ImFloat, min, max)
```
**Returns:** bool

Slider bound to an ImFloat.

```lua
imgui.SliderFloat("Speed", speed, 0, 10)
```

## `imgui.Separator`

```lua
imgui.Separator()
```

Horizontal separator.

```lua
imgui.Separator()
```

## `imgui.SameLine`

```lua
imgui.SameLine()
```

Continues on the same line.

```lua
imgui.SameLine()
```

## `imgui.Spacing`

```lua
imgui.Spacing()
```

Vertical spacing.

```lua
imgui.Spacing()
```

## `imgui.SetNextWindowPos`

```lua
imgui.SetNextWindowPos(x, y)
```

Sets window position.

```lua
imgui.SetNextWindowPos(20, 20)
```

## `imgui.SetNextWindowSize`

```lua
imgui.SetNextWindowSize(w, h)
```

Sets window size.

```lua
imgui.SetNextWindowSize(380, 120)
```

## `imgui.ImVec2`

```lua
imgui.ImVec2(x, y)
```
**Returns:** ImVec2

Creates a vector object.

```lua
local v = imgui.ImVec2(10, 20)
```

## `imgui.ImBool`

```lua
imgui.ImBool(value)
```
**Returns:** ImBool

Creates a mutable boolean.

```lua
local b = imgui.ImBool(false)
```

## `imgui.ImFloat`

```lua
imgui.ImFloat(value)
```
**Returns:** ImFloat

Creates a mutable float.

```lua
local f = imgui.ImFloat(1.0)
```

## `imgui.ImBuffer`

```lua
imgui.ImBuffer(text)
```
**Returns:** ImBuffer

Creates an input text buffer.

```lua
local buf = imgui.ImBuffer("text")
```

## `imgui.BeginChild`

```lua
imgui.BeginChild(name, w, h, border)
```
**Returns:** bool

Child window.

```lua
imgui.BeginChild("rows", 200, 100, false)
```

## `imgui.EndChild`

```lua
imgui.EndChild()
```

Ends a child window.

```lua
imgui.EndChild()
```

## `imgui.Selectable`

```lua
imgui.Selectable(label, selected)
```
**Returns:** bool

Selectable row.

```lua
if imgui.Selectable("Row", false) then end
```

## `imgui.Columns`

```lua
imgui.Columns(count)
```

Starts columns.

```lua
imgui.Columns(2)
```

## `imgui.NextColumn`

```lua
imgui.NextColumn()
```

Moves to the next column.

```lua
imgui.NextColumn()
```

## `imgui.InputText`

```lua
imgui.InputText(label, ImBuffer)
```
**Returns:** bool

Text input bound to an ImBuffer.

```lua
imgui.InputText("Name", buf)
```

