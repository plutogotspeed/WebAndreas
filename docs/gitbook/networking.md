# Networking

| Function | Signature | Returns |
| --- | --- | --- |
| [`httpRequest`](#httprequest) | `httpRequest(method, url, body)` | body, status |
| [`httpGet`](#httpget) | `httpGet(url)` | body, status |
| [`httpPost`](#httppost) | `httpPost(url, body)` | body, status |
| [`wsConnect`](#wsconnect) | `wsConnect(url)` | id |
| [`wsSend`](#wssend) | `wsSend(id, text)` | bool |
| [`wsReceive`](#wsreceive) | `wsReceive(id)` | string or nil |
| [`wsState`](#wsstate) | `wsState(id)` | int |
| [`wsClose`](#wsclose) | `wsClose(id)` |  |

## `httpRequest`

```lua
httpRequest(method, url, body)
```
**Returns:** body, status · **PORT extension**

Synchronous HTTP request from the game worker. Blocks while in flight; CORS applies.

```lua
local body, status = httpRequest("GET", "https://example.com/api")
```

## `httpGet`

```lua
httpGet(url)
```
**Returns:** body, status · **PORT extension**

Synchronous GET helper.

```lua
local body, status = httpGet("gps.lua")
```

## `httpPost`

```lua
httpPost(url, body)
```
**Returns:** body, status · **PORT extension**

Synchronous POST helper.

```lua
local body, status = httpPost("https://example.com/api", "{}")
```

## `wsConnect`

```lua
wsConnect(url)
```
**Returns:** id · **PORT extension**

Opens a WebSocket; poll wsState/wsReceive.

```lua
local ws = wsConnect("wss://example.com/socket")
```

## `wsSend`

```lua
wsSend(id, text)
```
**Returns:** bool · **PORT extension**

Sends a text frame when the socket is open.

```lua
wsSend(ws, "hello")
```

## `wsReceive`

```lua
wsReceive(id)
```
**Returns:** string or nil · **PORT extension**

Takes the next queued text message.

```lua
local msg = wsReceive(ws)
```

## `wsState`

```lua
wsState(id)
```
**Returns:** int · **PORT extension**

0 closed, 1 connecting, 2 open, 3 error.

```lua
if wsState(ws) == 2 then end
```

## `wsClose`

```lua
wsClose(id)
```
**PORT extension**

Closes a WebSocket.

```lua
wsClose(ws)
```

