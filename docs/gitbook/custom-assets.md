# Custom assets

| Function | Signature | Returns |
| --- | --- | --- |
| [`loadDff`](#loaddff) | `loadDff(path, modelId)` | bool |
| [`loadTxd`](#loadtxd) | `loadTxd(path, name)` | slot or false |
| [`setModelTxd`](#setmodeltxd) | `setModelTxd(modelId, name)` | bool |
| [`loadTxdForModel`](#loadtxdformodel) | `loadTxdForModel(path, modelId)` | bool |
| [`loadIfp`](#loadifp) | `loadIfp(path)` | bool |
| [`playIfpAnimation`](#playifpanimation) | `playIfpAnimation(ped, path, name)` | bool |
| [`getModelType`](#getmodeltype) | `getModelType(modelId)` | int |
| [`getModelRwType`](#getmodelrwtype) | `getModelRwType(modelId)` | int |
| [`streamer.addDff`](#streamer-adddff) | `streamer.addDff(path, modelId, opts)` | id |
| [`streamer.addTxd`](#streamer-addtxd) | `streamer.addTxd(path, name, opts)` | id |
| [`streamer.addTxdForModel`](#streamer-addtxdformodel) | `streamer.addTxdForModel(path, modelId, opts)` | id |
| [`streamer.addIfp`](#streamer-addifp) | `streamer.addIfp(path, opts)` | id |
| [`streamer.requestModel`](#streamer-requestmodel) | `streamer.requestModel(modelId, opts)` | id |
| [`streamer.isDone`](#streamer-isdone) | `streamer.isDone(id)` | bool |

## `loadDff`

```lua
loadDff(path, modelId)
```
**Returns:** bool · **PORT extension**

Loads a DFF clump from the game file system and replaces an existing clump model. Collision and handling stay those of the slot.

```lua
loadDff("models/generic/arrow.DFF", 3120)
```

## `loadTxd`

```lua
loadTxd(path, name)
```
**Returns:** slot or false · **PORT extension**

Loads a TXD into a named texture-dictionary slot.

```lua
local slot = loadTxd("models/generic/plant1.txd", "mytxd")
```

## `setModelTxd`

```lua
setModelTxd(modelId, name)
```
**Returns:** bool · **PORT extension**

Assigns a loaded TXD slot to a model.

```lua
setModelTxd(3120, "mytxd")
```

## `loadTxdForModel`

```lua
loadTxdForModel(path, modelId)
```
**Returns:** bool · **PORT extension**

Loads a TXD and assigns it to a model in one call.

```lua
loadTxdForModel("models/generic/plant1.txd", 3120)
```

## `loadIfp`

```lua
loadIfp(path)
```
**Returns:** bool · **PORT extension**

Loads a custom IFP animation file into the animation manager.

```lua
loadIfp("moonloader/custom.ifp")
```

## `playIfpAnimation`

```lua
playIfpAnimation(ped, path, name)
```
**Returns:** bool · **PORT extension**

Plays a named animation from a loaded IFP on a ped.

```lua
playIfpAnimation(playerPed, "anim/ped.ifp", "idle_stance")
```

## `getModelType`

```lua
getModelType(modelId)
```
**Returns:** int · **PORT extension**

Model info type: 1 atomic, 5 clump, 6 vehicle, 7 ped.

```lua
print(getModelType(3120))
```

## `getModelRwType`

```lua
getModelRwType(modelId)
```
**Returns:** int · **PORT extension**

RenderWare model type (rpATOMIC/rpCLUMP).

```lua
print(getModelRwType(3120))
```

## `streamer.addDff`

```lua
streamer.addDff(path, modelId, opts)
```
**Returns:** id · **PORT extension**

Requires streamer.lua. Prefetches the DFF chunks in the page and loads it when ready, one asset per frame. opts: onLoaded, onFailed, timeoutFrames.

```lua
streamer.addDff("moonloader/obj.dff", 3120, {onLoaded=function(r) print(r) end})
```

## `streamer.addTxd`

```lua
streamer.addTxd(path, name, opts)
```
**Returns:** id · **PORT extension**

Requires streamer.lua. Queues a TXD load after its chunks are prefetched.

```lua
streamer.addTxd("moonloader/obj.txd", "myobj")
```

## `streamer.addTxdForModel`

```lua
streamer.addTxdForModel(path, modelId, opts)
```
**Returns:** id · **PORT extension**

Requires streamer.lua. Queues a TXD load and model assignment.

```lua
streamer.addTxdForModel("moonloader/obj.txd", 3120)
```

## `streamer.addIfp`

```lua
streamer.addIfp(path, opts)
```
**Returns:** id · **PORT extension**

Requires streamer.lua. Queues a custom IFP load after prefetch.

```lua
streamer.addIfp("moonloader/custom.ifp")
```

## `streamer.requestModel`

```lua
streamer.requestModel(modelId, opts)
```
**Returns:** id · **PORT extension**

Requires streamer.lua. Requests a base-game model and polls hasModelLoaded without blocking the frame.

```lua
streamer.requestModel(411, {onLoaded=function(m) print(m) end})
```

## `streamer.isDone`

```lua
streamer.isDone(id)
```
**Returns:** bool · **PORT extension**

True after a streamer job loaded or failed.

```lua
if streamer.isDone(id) then end
```

