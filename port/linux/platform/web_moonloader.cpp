// Experimental MoonLoader-compatible Lua runtime for the web port.
//
// MoonLoader itself is a Windows x86 ASI plugin and cannot run in wasm. Its scripts are Lua, though, and most of the
// game-facing API is a thin wrapper over functions this decompilation already has, so the port can host its own Lua
// runtime and register a compatible subset of the MoonLoader globals. Scripts use `wait()` through coroutines; the
// game's frame loop resumes them from PortMoonLoaderUpdate.
//
// Stage 1 is deliberately small: loading, coroutine waits, printing, keys, clock, player coordinates/money, models and
// basic vehicle creation. Functions that need PC addresses (memory.*), SA-MP/SAMPFUNCS, D3D9/Dxut or native plugins are
// not present; a script that calls them stops with a Lua error in the page log instead of crashing the game.
#include <emscripten.h>
#include <emscripten/heap.h>
#include <algorithm>
#include <map>
#include <math.h>
#include <queue>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <string>
#include <time.h>
#include <vector>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

#include "platform.h"
#include "MemoryMapper.h"
#include "OpcodeBridge.h"
#include "skeleton/skeleton.h"
#include "Control/Script.h"
#include "Control/commands.h"
#include "Control/carctrl.h"
#include "Control/pathfind.h"
#include "Core/Camera.h"
#include "Core/Pools.h"
#include "Core/Wanted.h"
#include "ModelInfo/AtomicModelInfo.h"
#include "ModelInfo/ClumpModelInfo.h"
#include "ModelInfo/ModelInfo.h"
#include "ModelInfo/VehicleModelInfo.h"
#include "Objects/Object.h"
#include "Renderer/weather.h"
#include "RwStuff/TxdStore.h"
#include "Audio/AudioEngine.h"
#include "Animation/AnimManager.h"
#include "FrontEnd/Frontend.h"
#include "FrontEnd/Radar.h"
#include "Renderer/Sprite.h"
#include "Renderer/sprite2d.h"
#include "RwStuff/handy.h"
#include "Core/Clock.h"
#include "Core/Pad.h"
#include "Core/Timer.h"
#include "Core/World.h"
#include "Core/player.h"
#include "FrontEnd/hud.h"
#include "Peds/CopPed.h"
#include "Peds/Ped.h"
#include "Peds/PlayerPed.h"
#include "Objects/CutsceneObject.h"
#include "Vehicles/Heli.h"
#include "Renderer/Streaming.h"
#include "Text/messages.h"
#include "Vehicles/Vehicle.h"

extern "C" bool PortMoonLoaderKeyState(int code);
extern "C" int PortWindowCanvasWidth();
extern "C" int PortWindowCanvasHeight();
extern "C" void MoonImGuiRegister(lua_State *L);
extern "C" void MoonImGuiUnregister(lua_State *L);
void MoonMapGeneratedAddresses();

// HUD/UI aspect correction toggle (hud_aspect_fix.h redefines HUD_MULT_X). On by default: widescreen canvases otherwise
// stretch every HUD sprite/text and the radar by the window aspect. Opcode 0x7F02 toggles it.
bool gWaHudAspectFix = false;

namespace {

const int MAX_MOON_SCRIPTS = 24;
const int MAX_MOON_BYTES = 512 * 1024;
const int MOON_STAGE_CHUNK = 0;
const int MOON_STAGE_MAIN = 1;

struct MoonScript
{
    char file[128];
    char title[64];
    char authors[96];
    char version[40];
    char description[160];
    char url[128];
    lua_State *L;
    lua_State *thread;
    int threadRef;
    UInt32 resumeAt;
    lua_State *childThreads[8];
    int childRefs[8];
    UInt32 childResumeAt[8];
    bool childWaiting[8];
    int stage;
    bool started;
    bool waiting;
    bool running;
    bool finished;
    bool failed;
    size_t luaBytes;
    size_t luaPeak;
    size_t lastGcBytes;
    UInt32 lastGc;
};

MoonScript moonScripts[MAX_MOON_SCRIPTS];
int moonScriptCount;
bool moonLoaded;

// Per-script Lua allocator accounting: gives the GC a byte budget and bounds a runaway script so it fails with a Lua
// error (caught by lua_resume) instead of exhausting the 2 GB wasm heap and aborting the game.
const size_t MOON_LUA_MEMORY_LIMIT = 32u * 1024u * 1024u;
const UInt32 MOON_GC_PERIOD_MS = 3000;

void *MoonLuaAlloc(void *ud, void *ptr, size_t osize, size_t nsize)
{
    MoonScript *script = (MoonScript *)ud;
    if (!script)
        return NULL;
    if (nsize == 0) {
        if (ptr) {
            script->luaBytes = script->luaBytes >= osize ? script->luaBytes - osize : 0;
            free(ptr);
        }
        return NULL;
    }
    const size_t oldSize = ptr ? osize : 0;
    if (nsize > oldSize) {
        const size_t growth = nsize - oldSize;
        if (script->luaBytes > MOON_LUA_MEMORY_LIMIT || growth > MOON_LUA_MEMORY_LIMIT - script->luaBytes)
            return NULL;
    }
    void *newPtr = realloc(ptr, nsize);
    if (!newPtr)
        return NULL;
    script->luaBytes = script->luaBytes >= oldSize ? script->luaBytes - oldSize : 0;
    script->luaBytes += nsize;
    if (script->luaBytes > script->luaPeak)
        script->luaPeak = script->luaBytes;
    return newPtr;
}

bool MoonHasLiveChildren(MoonScript &script)
{
    for (int i = 0; i < 8; i++)
        if (script.childThreads[i])
            return true;
    return false;
}

// Releases a finished/failed script's Lua state. Its coroutines, registry references, event closures, ImGui draw
// callback and upvalues all become collectable; without this a dead script held its whole Lua heap until exit.
void MoonDestroyScript(MoonScript &script)
{
    lua_State *L = script.L;
    if (!L)
        return;
    MoonImGuiUnregister(L);
    script.L = NULL;
    script.thread = NULL;
    script.threadRef = 0;
    for (int i = 0; i < 8; i++) {
        script.childThreads[i] = NULL;
        script.childRefs[i] = 0;
        script.childWaiting[i] = false;
    }
    lua_close(L);
    script.luaBytes = 0;
    script.lastGcBytes = 0;
}

// Runs a full collection when garbage has accumulated or on a slow timer, on top of Lua's incremental GC (which is
// tuned below to collect earlier and do more work per step).
void MoonCollectScriptGarbage(MoonScript &script, UInt32 now)
{
    if (!script.L)
        return;
    const bool due = (UInt32)(now - script.lastGc) >= MOON_GC_PERIOD_MS;
    const bool pressure = script.luaBytes > script.lastGcBytes + 1024u * 1024u &&
                          script.luaBytes > 2u * 1024u * 1024u;
    if (!due && !pressure)
        return;
    lua_gc(script.L, LUA_GCCOLLECT, 0);
    script.lastGc = now;
    script.lastGcBytes = script.luaBytes;
}

bool moonKeyNow[2048];
bool moonKeyPrev[2048];
bool moonShiftNow;
bool moonShiftPrev;

char moonMetaKey;
char moonEventsKey;

MoonScript *MoonGetScript(lua_State *L)
{
    lua_pushlightuserdata(L, &moonMetaKey);
    lua_rawget(L, LUA_REGISTRYINDEX);
    MoonScript *script = (MoonScript *)lua_touserdata(L, -1);
    lua_pop(L, 1);
    return script;
}

// Game objects get handles in a reserved virtual range, not their wasm pointers: the scripts treat them as MoonLoader
// pointers, add struct offsets to them, and pass them to memory.read/write. A handle is base + slot * stride, so the
// offset inside the object survives translation while it can never collide with a wasm heap address or a PC address.
// Static PC globals can be registered with PortMoonLoaderMapAddress and are translated the same way.
const uint32_t MOON_HANDLE_BASE = 0xF0000000u;
const uint32_t MOON_HANDLE_STRIDE = 0x10000u;
const int MAX_MOON_HANDLES = 4096;

struct MoonHandle
{
    void *ptr;
    uint32_t base;
    bool live;
};

MoonHandle moonHandles[MAX_MOON_HANDLES];
int moonHandleCount;

uint32_t MoonHandleFor(void *ptr)
{
    if (!ptr)
        return 0;
    int freeSlot = -1;
    for (int i = 0; i < moonHandleCount; i++) {
        if (moonHandles[i].live) {
            if (moonHandles[i].ptr == ptr)
                return moonHandles[i].base;
        } else if (freeSlot < 0) {
            freeSlot = i;
        }
    }
    // Reuse released slots: entity pools churn over a long session, and without recycling the fixed 4096-entry table
    // fills with dead handles and every new entity gets handle 0.
    if (freeSlot >= 0) {
        MoonHandle &handle = moonHandles[freeSlot];
        handle.ptr = ptr;
        handle.base = MOON_HANDLE_BASE + (uint32_t)freeSlot * MOON_HANDLE_STRIDE;
        handle.live = true;
        return handle.base;
    }
    if (moonHandleCount >= MAX_MOON_HANDLES)
        return 0;
    MoonHandle &handle = moonHandles[moonHandleCount];
    handle.ptr = ptr;
    handle.base = MOON_HANDLE_BASE + (uint32_t)moonHandleCount * MOON_HANDLE_STRIDE;
    handle.live = true;
    moonHandleCount++;
    return handle.base;
}

uint32_t MoonHandleArg(lua_State *L, int index)
{
    // Lua 5.1 numbers are doubles; the top handle range has bit 31 set, so going through int64 first keeps the bit
    // pattern instead of relying on a negative double-to-unsigned conversion.
    return (uint32_t)(Int64)luaL_checknumber(L, index);
}

uintptr_t MoonAddressArg(lua_State *L, int index)
{
    return (uintptr_t)(UInt64)(Int64)luaL_checknumber(L, index);
}

void MoonReleaseHandle(void *ptr)
{
    for (int i = 0; i < moonHandleCount; i++) {
        if (moonHandles[i].live && moonHandles[i].ptr == ptr) {
            moonHandles[i].live = false;
            return;
        }
    }
}

void *MoonHandlePtr(uint32_t address)
{
    if (address < MOON_HANDLE_BASE)
        return NULL;
    const uint32_t slot = (address - MOON_HANDLE_BASE) / MOON_HANDLE_STRIDE;
    if (slot >= (uint32_t)moonHandleCount)
        return NULL;
    MoonHandle &handle = moonHandles[slot];
    if (!handle.live)
        return NULL;
    return (UInt8 *)handle.ptr + (address - handle.base);
}

bool MoonValidPed(CPed *ped)
{
    return ped && CPools::ms_pPedPool && CPools::GetPedPool().IsValidPtr(ped);
}

bool MoonValidVehicle(CVehicle *vehicle)
{
    return vehicle && CPools::ms_pVehiclePool && CPools::GetVehiclePool().IsValidPtr(vehicle);
}

bool MoonValidObject(CObject *object)
{
    return object && CPools::ms_pObjectPool && CPools::GetObjectPool().IsValidPtr(object);
}

bool MoonValidEntity(void *ptr)
{
    if (!ptr)
        return false;
    return MoonValidPed((CPed *)ptr) || MoonValidVehicle((CVehicle *)ptr) || MoonValidObject((CObject *)ptr);
}

// Entity arguments are validated against the live game pools: a handle whose ped/vehicle/object was removed by the
// game must read as NULL instead of dereferencing a freed pool slot.
CPed *MoonPedArg(lua_State *L, int index)
{
    CPed *ped = (CPed *)MoonHandlePtr(MoonHandleArg(L, index));
    return MoonValidPed(ped) ? ped : NULL;
}

CVehicle *MoonVehicleArg(lua_State *L, int index)
{
    CVehicle *vehicle = (CVehicle *)MoonHandlePtr(MoonHandleArg(L, index));
    return MoonValidVehicle(vehicle) ? vehicle : NULL;
}

CObject *MoonObjectArg(lua_State *L, int index)
{
    CObject *object = (CObject *)MoonHandlePtr(MoonHandleArg(L, index));
    return MoonValidObject(object) ? object : NULL;
}

void *MoonEntityArg(lua_State *L, int index)
{
    void *ptr = MoonHandlePtr(MoonHandleArg(L, index));
    return MoonValidEntity(ptr) ? ptr : NULL;
}

// The unified mapper's POOL_RESOLVER path. Handles are the port's equivalent of classic entity pointers: the base is
// virtual, but the struct offset survives translation (entity + 0x540 works).
extern "C" void *WaPlutoResolveHandle(uint32_t address, uint32_t size)
{
    if (address < MOON_HANDLE_BASE)
        return NULL;
    const uint32_t slot = (address - MOON_HANDLE_BASE) / MOON_HANDLE_STRIDE;
    if (slot >= (uint32_t)moonHandleCount)
        return NULL;
    MoonHandle &handle = moonHandles[slot];
    const size_t offset = (size_t)(address - handle.base);
    if (handle.live && MoonValidEntity(handle.ptr) && offset <= MOON_HANDLE_STRIDE &&
        size <= MOON_HANDLE_STRIDE - offset)
        return (UInt8 *)handle.ptr + offset;
    return NULL;
}

extern "C" uint32_t WaPlutoHandleForPed(void *ped)
{
    return MoonValidPed((CPed *)ped) ? MoonHandleFor(ped) : 0;
}

extern "C" uint32_t WaPlutoHandleForVehicle(void *vehicle)
{
    return MoonValidVehicle((CVehicle *)vehicle) ? MoonHandleFor(vehicle) : 0;
}

extern "C" void *WaPlutoPedFromHandle(uint32_t handle)
{
    CPed *ped = (CPed *)MoonHandlePtr(handle);
    return MoonValidPed(ped) ? ped : NULL;
}

extern "C" void *WaPlutoVehicleFromHandle(uint32_t handle)
{
    CVehicle *vehicle = (CVehicle *)MoonHandlePtr(handle);
    return MoonValidVehicle(vehicle) ? vehicle : NULL;
}

bool PortMoonLoaderMapAddress(uintptr_t original, void *wasm, size_t size)
{
    return WaMapperRegisterRaw((uint32_t)original, wasm, (uint32_t)size, "MoonLoader address") != 0;
}

// Original PC addresses of the globals MoonLoader scripts reach by hardcoded address. The values come from
// gta-reversed's StaticRef declarations (the PC 1.0 layout); each maps to this decompilation's own symbol. Scripts add
// the original field offsets inside a mapped range, so the struct copies must stay layout-compatible (they are).
void MoonMapCommonAddresses()
{
    PortMoonLoaderMapAddress(0xB7CD98, &CWorld::Players, sizeof(CWorld::Players));
    PortMoonLoaderMapAddress(0xB7CD74, &CWorld::PlayerInFocus, sizeof(CWorld::PlayerInFocus));
    PortMoonLoaderMapAddress(0xB7CD73, &CWorld::bDoingCarCollisions, sizeof(CWorld::bDoingCarCollisions));
    PortMoonLoaderMapAddress(0xB7CD72, &CWorld::bNoMoreCollisionTorque, sizeof(CWorld::bNoMoreCollisionTorque));
    PortMoonLoaderMapAddress(0xB7CD6E, &CWorld::bForceProcessControl, sizeof(CWorld::bForceProcessControl));
    PortMoonLoaderMapAddress(0xB7CD6D, &CWorld::bProcessCutsceneOnly, sizeof(CWorld::bProcessCutsceneOnly));
    PortMoonLoaderMapAddress(0xB7CD6C, &CWorld::bSecondShift, sizeof(CWorld::bSecondShift));
    PortMoonLoaderMapAddress(0xB7CD71, &CWorld::bIncludeDeadPeds, sizeof(CWorld::bIncludeDeadPeds));
    PortMoonLoaderMapAddress(0xB7CD70, &CWorld::bIncludeCarTyres, sizeof(CWorld::bIncludeCarTyres));
    PortMoonLoaderMapAddress(0xB7CD6F, &CWorld::bIncludeBikers, sizeof(CWorld::bIncludeBikers));
    PortMoonLoaderMapAddress(0xB7CD68, &CWorld::pIgnoreEntity, sizeof(CWorld::pIgnoreEntity));
    PortMoonLoaderMapAddress(0xB7CD64, &CWorld::fWeaponSpreadRate, sizeof(CWorld::fWeaponSpreadRate));
    PortMoonLoaderMapAddress(0xB7CD60, &CWorld::ms_iProcessLineNumCrossings, sizeof(CWorld::ms_iProcessLineNumCrossings));
    PortMoonLoaderMapAddress(0xB7CD78, &CWorld::ms_nCurrentScanCode, sizeof(CWorld::ms_nCurrentScanCode));

    PortMoonLoaderMapAddress(0xA49960, CTheScripts::ScriptSpace, sizeof(CTheScripts::ScriptSpace));

    PortMoonLoaderMapAddress(0xB70150, &CClock::ms_nGameClockSeconds, sizeof(CClock::ms_nGameClockSeconds));
    PortMoonLoaderMapAddress(0xB70152, &CClock::ms_nGameClockMinutes, sizeof(CClock::ms_nGameClockMinutes));
    PortMoonLoaderMapAddress(0xB70153, &CClock::ms_nGameClockHours, sizeof(CClock::ms_nGameClockHours));
    PortMoonLoaderMapAddress(0xB70154, &CClock::ms_nGameClockDays, sizeof(CClock::ms_nGameClockDays));
    PortMoonLoaderMapAddress(0xB70155, &CClock::ms_nGameClockMonths, sizeof(CClock::ms_nGameClockMonths));

    PortMoonLoaderMapAddress(0xB7CB84, &CTimer::m_snTimeInMilliseconds, sizeof(CTimer::m_snTimeInMilliseconds));
    PortMoonLoaderMapAddress(0xB7CB5C, &CTimer::ms_fTimeStep, sizeof(CTimer::ms_fTimeStep));
    PortMoonLoaderMapAddress(0xB7CB58, &CTimer::ms_fTimeStepNonClipped, sizeof(CTimer::ms_fTimeStepNonClipped));

    PortMoonLoaderMapAddress(0xB73190, &CPad::NewKeyState, sizeof(CPad::NewKeyState));
    PortMoonLoaderMapAddress(0xB72F20, &CPad::OldKeyState, sizeof(CPad::OldKeyState));

    PortMoonLoaderMapAddress(0xBAACC0, &CHud::m_BigMessage, sizeof(CHud::m_BigMessage));

    // The native widescreen bytes (PC 1.0): the menu preference and the camera's wide-screen flag. CLEO's 0A8C
    // write_memory reaches them through the address table, so a Lua mod can use the same address path as a native CLEO
    // script (the HUD scale fix remains a port-layer code change; the game has no HUD-scale variable).
    PortMoonLoaderMapAddress(0xBA6793, &FrontEndMenuManager.m_PrefsUseWideScreen,
                             sizeof(FrontEndMenuManager.m_PrefsUseWideScreen));
    PortMoonLoaderMapAddress(0xB6F065, &TheCamera.m_WideScreenOn, sizeof(TheCamera.m_WideScreenOn));

    // The rest of gta-reversed's StaticRefs whose class/member exists as a public static here, in a separate
    // translation unit so its many headers do not complicate the Lua code.
    MoonMapGeneratedAddresses();
}

UInt8 *MoonResolveAddress(uintptr_t address, size_t size)
{
    // All address translation is in MemoryMapper: handles (POOL_RESOLVER), raw/offset mappings, GET_SET scratch and
    // the deduplicated miss logger. Keeping this as a wrapper makes existing call sites use the unified table.
    return (UInt8 *)WaMapperResolve((uint32_t)address, (uint32_t)size);
}

// The mounted folder is Emscripten's FS; use it from JavaScript.
EM_JS(int, gtasa_moon_script_count, (), {
    const FS = Module['FS'];
    if (!FS)
        return 0;
    const found = [];
    const scan = (dir, depth) => {
        let names;
        try {
            names = FS.readdir(dir);
        } catch (error) {
            return;
        }
        for (const name of names) {
            if (name[0] === '.')
                continue;
            const path = dir + '/' + name;
            let info;
            try {
                info = FS.stat(path);
            } catch (error) {
                continue;
            }
            if (FS.isDir(info.mode)) {
                if (depth < 1 && !/^(lib|resources|data|config)$/i.test(name))
                    scan(path, depth + 1);
            } else if (/\.lua$/i.test(name)) {
                found.push(path);
            }
        }
    };
    scan('/game/moonloader', 0);
    if (!found.length)
        scan('/game/MoonLoader', 0);
    Module['moonScriptPaths'] = found;
    return found.length;
});

EM_JS(int, gtasa_moon_read_script, (int index, char *nameOut, int nameCap, void *dataOut, int dataCap), {
    const FS = Module['FS'];
    const paths = Module['moonScriptPaths'] || [];
    if (!FS || index < 0 || index >= paths.length)
        return -1;
    const fullPath = paths[index];
    const fileName = fullPath.substring(fullPath.lastIndexOf('/') + 1);
    let bytes;
    try {
        bytes = FS.readFile(fullPath);
    } catch (error) {
        return -2;
    }
    if (!bytes || bytes.length > dataCap)
        return -3;
    HEAPU8.set(bytes, dataOut);
    const encoded = new TextEncoder().encode(fileName);
    const nameLength = Math.min(encoded.length, nameCap - 1);
    HEAPU8.set(encoded.subarray(0, nameLength), nameOut);
    HEAPU8[nameOut + nameLength] = 0;
    return bytes.length;
});

int MoonVkToGameKey(int vk)
{
    if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9'))
        return vk;
    switch (vk) {
    case 0x20: return ' ';
    case 0x0D: return rsENTER;
    case 0x1B: return rsESC;
    case 0x08: return rsBACKSP;
    case 0x09: return rsTAB;
    case 0x21: return rsPGUP;
    case 0x22: return rsPGDN;
    case 0x23: return rsEND;
    case 0x24: return rsHOME;
    case 0x25: return rsLEFT;
    case 0x26: return rsUP;
    case 0x27: return rsRIGHT;
    case 0x28: return rsDOWN;
    case 0x2D: return rsINS;
    case 0x2E: return rsDEL;
    default: break;
    }
    if (vk >= 0x70 && vk <= 0x7B)
        return rsF1 + (vk - 0x70);
    return -1;
}

bool MoonKeyDown(int vk)
{
    if (vk == 0x10)
        return moonShiftNow;
    if (vk == 0x11)
        return moonKeyNow[rsLCTRL] || moonKeyNow[rsRCTRL];
    if (vk == 0x12)
        return moonKeyNow[rsLALT] || moonKeyNow[rsRALT];
    const int code = MoonVkToGameKey(vk);
    return code >= 0 && code < 2048 && moonKeyNow[code];
}

bool MoonKeyJustDown(int vk)
{
    if (vk == 0x10)
        return moonShiftNow && !moonShiftPrev;
    if (vk == 0x11)
        return (moonKeyNow[rsLCTRL] && !moonKeyPrev[rsLCTRL]) ||
               (moonKeyNow[rsRCTRL] && !moonKeyPrev[rsRCTRL]);
    if (vk == 0x12)
        return (moonKeyNow[rsLALT] && !moonKeyPrev[rsLALT]) ||
               (moonKeyNow[rsRALT] && !moonKeyPrev[rsRALT]);
    const int code = MoonVkToGameKey(vk);
    return code >= 0 && code < 2048 && moonKeyNow[code] && !moonKeyPrev[code];
}

bool MoonKeyJustUp(int vk)
{
    if (vk == 0x10)
        return !moonShiftNow && moonShiftPrev;
    if (vk == 0x11)
        return (moonKeyPrev[rsLCTRL] && !moonKeyNow[rsLCTRL]) ||
               (moonKeyPrev[rsRCTRL] && !moonKeyNow[rsRCTRL]);
    if (vk == 0x12)
        return (moonKeyPrev[rsLALT] && !moonKeyNow[rsLALT]) ||
               (moonKeyPrev[rsRALT] && !moonKeyNow[rsRALT]);
    const int code = MoonVkToGameKey(vk);
    return code >= 0 && code < 2048 && moonKeyPrev[code] && !moonKeyNow[code];
}

int lua_wait(lua_State *L)
{
    lua_Integer ms = luaL_optinteger(L, 1, 0);
    if (ms < 0)
        ms = 0;
    lua_pushinteger(L, ms);
    return lua_yield(L, 1);
}

int lua_thread_create(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    if (!script || !lua_isfunction(L, 1)) {
        lua_pushnil(L);
        return 1;
    }
    int slot = -1;
    for (int i = 0; i < 8; i++) {
        if (!script->childThreads[i]) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_State *child = lua_newthread(L);
    script->childThreads[slot] = child;
    script->childRefs[slot] = luaL_ref(L, LUA_REGISTRYINDEX);
    lua_pushvalue(L, 1);
    lua_xmove(L, child, 1);
    script->childResumeAt[slot] = 0;
    script->childWaiting[slot] = false;
    lua_pushinteger(L, slot + 1);
    return 1;
}

void MoonAppendValue(lua_State *L, int index, char *out, size_t cap)
{
    const char *text;
    if (lua_isstring(L, index))
        text = lua_tostring(L, index);
    else if (lua_isboolean(L, index))
        text = lua_toboolean(L, index) ? "true" : "false";
    else if (lua_isnil(L, index))
        text = "nil";
    else
        text = lua_typename(L, lua_type(L, index));
    if (!text)
        text = "?";
    size_t used = strlen(out);
    if (used < cap - 1)
        strncat(out, text, cap - 1 - used);
}

int lua_print(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    char line[1024];
    line[0] = 0;
    if (script && script->title[0]) {
        strncat(line, script->title, sizeof(line) - 1);
        strncat(line, ": ", sizeof(line) - strlen(line) - 1);
    }
    int count = lua_gettop(L);
    for (int i = 1; i <= count; i++) {
        if (i > 1)
            strncat(line, " ", sizeof(line) - strlen(line) - 1);
        MoonAppendValue(L, i, line, sizeof(line));
    }
    fprintf(stderr, "moon: %s\n", line);
    return 0;
}

int lua_script_name(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    if (script && lua_isstring(L, 1)) {
        strncpy(script->title, lua_tostring(L, 1), sizeof(script->title) - 1);
        script->title[sizeof(script->title) - 1] = 0;
    }
    return 0;
}

int lua_script_author(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    if (script && lua_isstring(L, 1)) {
        strncpy(script->authors, lua_tostring(L, 1), sizeof(script->authors) - 1);
        script->authors[sizeof(script->authors) - 1] = 0;
    }
    return 0;
}

int lua_script_authors(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    if (!script)
        return 0;
    script->authors[0] = 0;
    const int count = lua_gettop(L);
    for (int i = 1; i <= count; i++) {
        if (!lua_isstring(L, i))
            continue;
        if (script->authors[0])
            strncat(script->authors, ", ", sizeof(script->authors) - strlen(script->authors) - 1);
        strncat(script->authors, lua_tostring(L, i), sizeof(script->authors) - strlen(script->authors) - 1);
    }
    return 0;
}

int lua_script_version(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    if (script && lua_isstring(L, 1)) {
        strncpy(script->version, lua_tostring(L, 1), sizeof(script->version) - 1);
        script->version[sizeof(script->version) - 1] = 0;
    }
    return 0;
}

int lua_script_description(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    if (script && lua_isstring(L, 1)) {
        strncpy(script->description, lua_tostring(L, 1), sizeof(script->description) - 1);
        script->description[sizeof(script->description) - 1] = 0;
    }
    return 0;
}

int lua_script_moonloader(lua_State *L) { (void)L; return 0; }
int lua_script_properties(lua_State *L) { (void)L; return 0; }

int lua_script_url(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    if (script && lua_isstring(L, 1)) {
        strncpy(script->url, lua_tostring(L, 1), sizeof(script->url) - 1);
        script->url[sizeof(script->url) - 1] = 0;
    }
    return 0;
}

int lua_thisScript(lua_State *L)
{
    MoonScript *script = MoonGetScript(L);
    lua_newtable(L);
    if (script) {
        lua_pushstring(L, script->title[0] ? script->title : script->file);
        lua_setfield(L, -2, "name");
        lua_pushstring(L, script->file);
        lua_setfield(L, -2, "filename");
        lua_pushfstring(L, "/game/moonloader/%s", script->file);
        lua_setfield(L, -2, "path");
        lua_pushstring(L, script->description);
        lua_setfield(L, -2, "description");
        lua_pushstring(L, script->authors);
        lua_setfield(L, -2, "authors");
        lua_pushstring(L, script->version);
        lua_setfield(L, -2, "version");
        lua_pushstring(L, script->url);
        lua_setfield(L, -2, "url");
        lua_pushinteger(L, 0);
        lua_setfield(L, -2, "id");
    }
    return 1;
}

int lua_getWorkingDirectory(lua_State *L)
{
    lua_pushstring(L, "/game/moonloader");
    return 1;
}

int lua_getGameDirectory(lua_State *L)
{
    lua_pushstring(L, "/game");
    return 1;
}

int lua_getScreenResolution(lua_State *L)
{
    lua_pushinteger(L, PortWindowCanvasWidth());
    lua_pushinteger(L, PortWindowCanvasHeight());
    return 2;
}

int lua_isSampLoaded(lua_State *L) { lua_pushboolean(L, 0); return 1; }
int lua_isSampfuncsLoaded(lua_State *L) { lua_pushboolean(L, 0); return 1; }
int lua_isSampAvailable(lua_State *L) { lua_pushboolean(L, 0); return 1; }
int lua_isCleoLoaded(lua_State *L) { lua_pushboolean(L, 0); return 1; }
int lua_isOpcodesAvailable(lua_State *L) { lua_pushboolean(L, 1); return 1; }
int lua_isGameVersionOriginal(lua_State *L) { lua_pushboolean(L, 1); return 1; }

int lua_getMoonloaderVersion(lua_State *L)
{
    lua_pushinteger(L, 26);
    return 1;
}

int lua_getGameVersion(lua_State *L)
{
    lua_pushinteger(L, 1);   // major
    lua_pushinteger(L, 0);   // minor
    lua_pushinteger(L, 0);   // major revision
    lua_pushinteger(L, 0);   // minor revision
    lua_pushinteger(L, 1);   // game: 1 = SA
    lua_pushinteger(L, 0);   // region
    lua_pushboolean(L, 0);   // steam
    lua_pushboolean(L, 0);   // cracked
    return 8;
}

int lua_isKeyDown(lua_State *L)
{
    const int vk = luaL_checkint(L, 1);
    lua_pushboolean(L, MoonKeyDown(vk));
    return 1;
}

int lua_isKeyJustPressed(lua_State *L)
{
    const int vk = luaL_checkint(L, 1);
    lua_pushboolean(L, MoonKeyJustDown(vk));
    return 1;
}

int lua_wasKeyPressed(lua_State *L)
{
    const int vk = luaL_checkint(L, 1);
    lua_pushboolean(L, MoonKeyJustDown(vk));
    return 1;
}

int lua_wasKeyReleased(lua_State *L)
{
    const int vk = luaL_checkint(L, 1);
    lua_pushboolean(L, MoonKeyJustUp(vk));
    return 1;
}

int lua_getGameTimer(lua_State *L)
{
    lua_pushinteger(L, (lua_Integer)CTimer::GetTimeInMilliseconds());
    return 1;
}

int lua_gameClock(lua_State *L)
{
    lua_pushnumber(L, (lua_Number)CTimer::GetTimeInMilliseconds() / 1000.0);
    return 1;
}

int lua_localClock(lua_State *L)
{
    lua_pushnumber(L, (lua_Number)time(NULL));
    return 1;
}

int lua_getTimeOfDay(lua_State *L)
{
    lua_pushinteger(L, CClock::GetGameClockHours());
    lua_pushinteger(L, CClock::GetGameClockMinutes());
    return 2;
}

int lua_setTimeOfDay(lua_State *L)
{
    const int hours = luaL_checkint(L, 1);
    const int minutes = luaL_checkint(L, 2);
    CClock::SetGameClock((UInt8)(hours & 0xFF), (UInt8)(minutes & 0xFF), 0);
    return 0;
}

int lua_getCharCoordinates(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    if (!ped)
        return 0;
    CVector pos = ped->GetPosition();
    lua_pushnumber(L, pos.x);
    lua_pushnumber(L, pos.y);
    lua_pushnumber(L, pos.z);
    return 3;
}

int lua_setCharCoordinates(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const float x = (float)luaL_checknumber(L, 2);
    const float y = (float)luaL_checknumber(L, 3);
    const float z = (float)luaL_checknumber(L, 4);
    if (ped)
        ped->Teleport(CVector(x, y, z), false);
    return 0;
}

int lua_getCharHeading(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushnumber(L, ped ? ped->m_fCurrentHeading : 0.0f);
    return 1;
}

int lua_setCharHeading(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const float heading = (float)luaL_checknumber(L, 2);
    if (ped)
        ped->SetCurrentHeading(heading);
    return 0;
}

int lua_getCharHealth(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushinteger(L, ped ? (lua_Integer)ped->GetHealth() : 0);
    return 1;
}

int lua_setCharHealth(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const float health = (float)luaL_checknumber(L, 2);
    if (ped)
        ped->m_nHealth = health;
    return 0;
}

int lua_getPlayerChar(lua_State *L)
{
    (void)L;
    lua_pushinteger(L, (lua_Integer)MoonHandleFor(FindPlayerPed()));
    return 1;
}

int lua_getPlayerMoney(lua_State *L)
{
    (void)L;
    lua_pushinteger(L, CWorld::Players[CWorld::PlayerInFocus].Score);
    return 1;
}

int lua_givePlayerMoney(lua_State *L)
{
    const int amount = luaL_checkint(L, 1);
    CWorld::Players[CWorld::PlayerInFocus].Score += amount;
    return 0;
}

int lua_printStringNow(lua_State *L)
{
    const char *text = luaL_checkstring(L, 1);
    const int duration = luaL_optint(L, 2, 3000);
    static char buffer[512];
    strncpy(buffer, text, sizeof(buffer) - 1);
    buffer[sizeof(buffer) - 1] = 0;
    CMessages::AddMessageJumpQ(buffer, (UInt32)(duration > 0 ? duration : 0), 0, false);
    return 0;
}

int lua_printHelpString(lua_State *L)
{
    const char *text = luaL_checkstring(L, 1);
    static char buffer[512];
    strncpy(buffer, text, sizeof(buffer) - 1);
    buffer[sizeof(buffer) - 1] = 0;
    CHud::SetHelpMessage(buffer, true, false, false);
    return 0;
}

int lua_requestModel(lua_State *L)
{
    const int model = luaL_checkint(L, 1);
    CStreaming::RequestModel(model, STRFLAG_MISSION_REQUIRED | STRFLAG_FORCE_LOAD);
    return 0;
}

int lua_hasModelLoaded(lua_State *L)
{
    lua_pushboolean(L, CStreaming::HasModelLoaded(luaL_checkint(L, 1)) != 0);
    return 1;
}

int lua_loadAllModelsNow(lua_State *L)
{
    (void)L;
    CTimer::Suspend();
    CStreaming::LoadAllRequestedModels(false);
    CTimer::Resume();
    return 0;
}

int lua_markModelAsNoLongerNeeded(lua_State *L)
{
    CStreaming::SetMissionDoesntRequireModel(luaL_checkint(L, 1));
    return 0;
}

int lua_createCar(lua_State *L)
{
    const int model = luaL_checkint(L, 1);
    const float x = (float)luaL_checknumber(L, 2);
    const float y = (float)luaL_checknumber(L, 3);
    const float z = (float)luaL_checknumber(L, 4);
    CVehicle *vehicle = CCarCtrl::CreateCarForScript(model, CVector(x, y, z), false);
    lua_pushinteger(L, (lua_Integer)MoonHandleFor(vehicle));
    return 1;
}

int lua_deleteCar(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    if (vehicle) {
        CWorld::Remove(vehicle);
        CWorld::RemoveReferencesToDeletedObject(vehicle);
        delete vehicle;
        MoonReleaseHandle(vehicle);
    }
    return 0;
}

int lua_getCarCoordinates(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    if (!vehicle)
        return 0;
    CVector pos = vehicle->GetPosition();
    lua_pushnumber(L, pos.x);
    lua_pushnumber(L, pos.y);
    lua_pushnumber(L, pos.z);
    return 3;
}

int lua_setCarCoordinates(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    const float x = (float)luaL_checknumber(L, 2);
    const float y = (float)luaL_checknumber(L, 3);
    const float z = (float)luaL_checknumber(L, 4);
    if (vehicle)
        vehicle->Teleport(CVector(x, y, z), false);
    return 0;
}

int lua_storeCarCharIsIn(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    CVehicle *vehicle = NULL;
    if (ped && ped->m_nPedFlags.bInVehicle)
        vehicle = ped->m_pMyVehicle;
    lua_pushinteger(L, (lua_Integer)MoonHandleFor(vehicle));
    return 1;
}

int lua_isCharInAnyCar(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushboolean(L, ped && ped->m_nPedFlags.bInVehicle);
    return 1;
}

int lua_isCharOnFoot(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushboolean(L, ped && !ped->m_nPedFlags.bInVehicle);
    return 1;
}

int lua_getCharModel(lua_State *L)
{
    CEntity *entity = (CEntity *)MoonEntityArg(L, 1);
    lua_pushinteger(L, entity ? entity->GetModelIndex() : 0);
    return 1;
}

int lua_getCarModel(lua_State *L)
{
    CEntity *entity = (CEntity *)MoonEntityArg(L, 1);
    lua_pushinteger(L, entity ? entity->GetModelIndex() : 0);
    return 1;
}

int lua_doesVehicleExist(lua_State *L)
{
    lua_pushboolean(L, MoonVehicleArg(L, 1) != NULL);
    return 1;
}

int lua_isGameWindowForeground(lua_State *L)
{
    lua_pushboolean(L, true);
    return 1;
}

void MoonPushEvents(lua_State *L, bool create)
{
    lua_pushlightuserdata(L, &moonEventsKey);
    lua_rawget(L, LUA_REGISTRYINDEX);
    if (lua_istable(L, -1) || !create)
        return;
    lua_pop(L, 1);
    lua_newtable(L);
    lua_pushlightuserdata(L, &moonEventsKey);
    lua_pushvalue(L, -2);
    lua_rawset(L, LUA_REGISTRYINDEX);
}

int lua_addEventHandler(lua_State *L)
{
    if (!lua_isstring(L, 1) || !lua_isfunction(L, 2))
        return 0;
    MoonPushEvents(L, true);
    lua_pushvalue(L, 1);
    lua_pushvalue(L, 2);
    lua_settable(L, -3);
    lua_pop(L, 1);
    return 0;
}

int lua_removeEventHandler(lua_State *L)
{
    if (!lua_isstring(L, 1))
        return 0;
    MoonPushEvents(L, false);
    if (lua_istable(L, -1)) {
        lua_pushvalue(L, 1);
        lua_pushnil(L);
        lua_settable(L, -3);
    }
    lua_pop(L, 1);
    return 0;
}

void MoonDispatchWindowMessage(int msg, int wparam)
{
    for (int i = 0; i < moonScriptCount; i++) {
        MoonScript &script = moonScripts[i];
        lua_State *L = script.L;
        if (!L)
            continue;
        lua_pushlightuserdata(L, &moonEventsKey);
        lua_rawget(L, LUA_REGISTRYINDEX);
        if (!lua_istable(L, -1)) {
            lua_pop(L, 1);
            continue;
        }
        lua_getfield(L, -1, "onWindowMessage");
        if (!lua_isfunction(L, -1)) {
            lua_pop(L, 2);
            continue;
        }
        lua_pushinteger(L, msg);
        lua_pushinteger(L, wparam);
        lua_pushinteger(L, 0);
        if (lua_pcall(L, 3, 0, 0) != 0) {
            const char *error = lua_tostring(L, -1);
            fprintf(stderr, "moon: %s onWindowMessage error: %s\n", script.file, error ? error : "unknown");
            lua_pop(L, 1);
        }
        lua_pop(L, 1);
    }
}

int MoonDomKeyToVk(const char *key)
{
    if (!key)
        return 0;
    if (!strncmp(key, "Key", 3) && key[3] >= 'A' && key[3] <= 'Z' && !key[4])
        return key[3];
    if (!strncmp(key, "Digit", 5) && key[5] >= '0' && key[5] <= '9' && !key[6])
        return key[5];
    if (!strcmp(key, "Space")) return 0x20;
    if (!strcmp(key, "Enter")) return 0x0D;
    if (!strcmp(key, "Escape")) return 0x1B;
    if (!strcmp(key, "Tab")) return 0x09;
    if (!strcmp(key, "Backspace")) return 0x08;
    if (!strcmp(key, "Delete")) return 0x2E;
    if (!strcmp(key, "Insert")) return 0x2D;
    if (!strcmp(key, "Home")) return 0x24;
    if (!strcmp(key, "End")) return 0x23;
    if (!strcmp(key, "PageUp")) return 0x21;
    if (!strcmp(key, "PageDown")) return 0x22;
    if (!strcmp(key, "ArrowLeft")) return 0x25;
    if (!strcmp(key, "ArrowUp")) return 0x26;
    if (!strcmp(key, "ArrowRight")) return 0x27;
    if (!strcmp(key, "ArrowDown")) return 0x28;
    if (!strcmp(key, "ShiftLeft") || !strcmp(key, "ShiftRight")) return 0x10;
    if (!strcmp(key, "ControlLeft") || !strcmp(key, "ControlRight")) return 0x11;
    if (!strcmp(key, "AltLeft") || !strcmp(key, "AltRight")) return 0x12;
    if (key[0] == 'F' && key[1] >= '1' && key[1] <= '9') {
        int value = key[1] - '0';
        if (key[2] >= '0' && key[2] <= '2' && !key[3])
            value = value * 10 + (key[2] - '0');
        if (value >= 1 && value <= 12)
            return 0x6F + value;
    }
    return 0;
}

void MoonWindowKey(const char *key, int down)
{
    const int vk = MoonDomKeyToVk(key);
    if (vk)
        MoonDispatchWindowMessage(down ? 0x100 : 0x101, vk);
}

void MoonSetPackageLoaded(lua_State *L, const char *module, const char *globalTable)
{
    lua_getglobal(L, "package");
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    lua_getfield(L, -1, "loaded");
    if (lua_istable(L, -1)) {
        lua_getglobal(L, globalTable);
        lua_setfield(L, -2, module);
    }
    lua_pop(L, 2);
}

UInt32 MoonBitValue(lua_State *L, int index)
{
    return (UInt32)(Int64)luaL_checknumber(L, index);
}

int lua_bit_band(lua_State *L)
{
    UInt32 value = 0xFFFFFFFFu;
    const int count = lua_gettop(L);
    for (int i = 1; i <= count; i++)
        value &= MoonBitValue(L, i);
    lua_pushnumber(L, (lua_Number)(Int32)value);
    return 1;
}

int lua_bit_bor(lua_State *L)
{
    UInt32 value = 0;
    const int count = lua_gettop(L);
    for (int i = 1; i <= count; i++)
        value |= MoonBitValue(L, i);
    lua_pushnumber(L, (lua_Number)(Int32)value);
    return 1;
}

int lua_bit_bxor(lua_State *L)
{
    UInt32 value = 0;
    const int count = lua_gettop(L);
    for (int i = 1; i <= count; i++)
        value ^= MoonBitValue(L, i);
    lua_pushnumber(L, (lua_Number)(Int32)value);
    return 1;
}

int lua_bit_bnot(lua_State *L)
{
    lua_pushnumber(L, (lua_Number)(Int32)~MoonBitValue(L, 1));
    return 1;
}

int lua_bit_lshift(lua_State *L)
{
    const UInt32 value = MoonBitValue(L, 1);
    const int shift = luaL_checkint(L, 2) & 31;
    lua_pushnumber(L, (lua_Number)(Int32)(value << shift));
    return 1;
}

int lua_bit_rshift(lua_State *L)
{
    const UInt32 value = MoonBitValue(L, 1);
    const int shift = luaL_checkint(L, 2) & 31;
    lua_pushnumber(L, (lua_Number)(Int32)(value >> shift));
    return 1;
}

int lua_bit_arshift(lua_State *L)
{
    const Int32 value = (Int32)MoonBitValue(L, 1);
    const int shift = luaL_checkint(L, 2) & 31;
    lua_pushnumber(L, (lua_Number)(value >> shift));
    return 1;
}

int lua_bit_rol(lua_State *L)
{
    const UInt32 value = MoonBitValue(L, 1);
    const int shift = luaL_checkint(L, 2) & 31;
    lua_pushnumber(L, (lua_Number)(Int32)((value << shift) | (value >> ((32 - shift) & 31))));
    return 1;
}

int lua_bit_ror(lua_State *L)
{
    const UInt32 value = MoonBitValue(L, 1);
    const int shift = luaL_checkint(L, 2) & 31;
    lua_pushnumber(L, (lua_Number)(Int32)((value >> shift) | (value << ((32 - shift) & 31))));
    return 1;
}

int lua_bit_bswap(lua_State *L)
{
    const UInt32 value = MoonBitValue(L, 1);
    const UInt32 result = ((value & 0xFF) << 24) | ((value & 0xFF00) << 8) | ((value >> 8) & 0xFF00) |
                          ((value >> 24) & 0xFF);
    lua_pushnumber(L, (lua_Number)(Int32)result);
    return 1;
}

int lua_bit_tobit(lua_State *L)
{
    lua_pushnumber(L, (lua_Number)(Int32)MoonBitValue(L, 1));
    return 1;
}

int lua_bit_tohex(lua_State *L)
{
    const UInt32 value = MoonBitValue(L, 1);
    const int digits = luaL_optint(L, 2, 8);
    char text[9];
    static const char hex[] = "0123456789abcdef";
    const int count = digits < 0 ? 8 : (digits > 8 ? 8 : digits);
    for (int i = 0; i < count; i++) {
        const int shift = (count - 1 - i) * 4;
        text[i] = hex[(value >> shift) & 15];
    }
    text[count] = 0;
    lua_pushstring(L, text);
    return 1;
}

const luaL_Reg moonBitLibrary[] = {
    {"band", lua_bit_band}, {"bor", lua_bit_bor}, {"bxor", lua_bit_bxor},
    {"bnot", lua_bit_bnot}, {"lshift", lua_bit_lshift}, {"rshift", lua_bit_rshift},
    {"arshift", lua_bit_arshift}, {"rol", lua_bit_rol}, {"ror", lua_bit_ror},
    {"bswap", lua_bit_bswap}, {"tobit", lua_bit_tobit}, {"tohex", lua_bit_tohex},
    {NULL, NULL},
};

int lua_getCharPointer(lua_State *L)
{
    lua_pushnumber(L, luaL_checknumber(L, 1));
    return 1;
}

int lua_getCarPointer(lua_State *L)
{
    lua_pushnumber(L, luaL_checknumber(L, 1));
    return 1;
}

int lua_getObjectPointer(lua_State *L)
{
    lua_pushnumber(L, luaL_checknumber(L, 1));
    return 1;
}

int lua_getCharPointerHandle(lua_State *L)
{
    const uint32_t handle = MoonHandleArg(L, 1);
    lua_pushinteger(L, MoonValidPed((CPed *)MoonHandlePtr(handle)) ? (lua_Integer)handle : -1);
    return 1;
}

int lua_getCarPointerHandle(lua_State *L)
{
    const uint32_t handle = MoonHandleArg(L, 1);
    lua_pushinteger(L, MoonValidVehicle((CVehicle *)MoonHandlePtr(handle)) ? (lua_Integer)handle : -1);
    return 1;
}

int lua_getObjectPointerHandle(lua_State *L)
{
    const uint32_t handle = MoonHandleArg(L, 1);
    lua_pushinteger(L, MoonValidObject((CObject *)MoonHandlePtr(handle)) ? (lua_Integer)handle : -1);
    return 1;
}

void MoonPushNode(lua_State *L, CNodeAddress address, bool withHeading)
{
    CPathNode *node = ThePaths.FindNodePointer(address);
    if (!node) {
        lua_pushnumber(L, 0);
        lua_pushnumber(L, 0);
        lua_pushnumber(L, 0);
        if (withHeading)
            lua_pushnumber(L, 0);
        return;
    }
    const CVector position = node->GetCoors();
    lua_pushnumber(L, position.x);
    lua_pushnumber(L, position.y);
    lua_pushnumber(L, position.z);
    if (withHeading) {
        float heading = 0.0f;
        if (node->NumberAdjNodes > 0) {
            const CNodeAddress adjacent =
                ThePaths.pAdjacentNodes[address.GetRegion()][node->IndexAdjacentNodes];
            CPathNode *next = ThePaths.FindNodePointer(adjacent);
            if (next) {
                const CVector nextPosition = next->GetCoors();
                heading = atan2f(nextPosition.x - position.x, nextPosition.y - position.y);
            }
        }
        lua_pushnumber(L, heading);
    }
}

int lua_getClosestCarNode(lua_State *L)
{
    const CNodeAddress node = ThePaths.FindNodeClosestToCoors(
        CVector((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
                (float)luaL_checknumber(L, 3)),
        PFGRAPH_CARS, PF_HUGE_DIST, false, false, false, false, false);
    MoonPushNode(L, node, false);
    return 3;
}

int lua_getClosestCharNode(lua_State *L)
{
    const CNodeAddress node = ThePaths.FindNodeClosestToCoors(
        CVector((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
                (float)luaL_checknumber(L, 3)),
        PFGRAPH_PEDS, PF_HUGE_DIST, false, false, false, false, false);
    MoonPushNode(L, node, false);
    return 3;
}

int lua_getClosestCarNodeWithHeading(lua_State *L)
{
    const CNodeAddress node = ThePaths.FindNodeClosestToCoors(
        CVector((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
                (float)luaL_checknumber(L, 3)),
        PFGRAPH_CARS, PF_HUGE_DIST, false, false, false, false, false);
    MoonPushNode(L, node, true);
    return 4;
}

int lua_getNthClosestCarNode(lua_State *L)
{
    CNodeAddress previous;
    const CNodeAddress node = ThePaths.FindNthNodeClosestToCoors(
        CVector((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
                (float)luaL_checknumber(L, 3)),
        PFGRAPH_CARS, PF_HUGE_DIST, false, false, luaL_optint(L, 4, 0), false, false, &previous);
    MoonPushNode(L, node, false);
    return 3;
}

int lua_getNthClosestCarNodeWithHeading(lua_State *L)
{
    CNodeAddress previous;
    const CNodeAddress node = ThePaths.FindNthNodeClosestToCoors(
        CVector((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2),
                (float)luaL_checknumber(L, 3)),
        PFGRAPH_CARS, PF_HUGE_DIST, false, false, luaL_optint(L, 4, 0), false, false, &previous);
    MoonPushNode(L, node, true);
    return 4;
}

uint32_t MoonNodeKey(const CNodeAddress &node)
{
    return ((uint32_t)node.GetRegion() << 16) | node.GetIndex();
}

float MoonNodeDistance(CPathNode *a, CPathNode *b)
{
    CVector pa, pb;
    a->GetCoors(pa);
    b->GetCoors(pb);
    const float dx = pa.x - pb.x;
    const float dy = pa.y - pb.y;
    const float dz = pa.z - pb.z;
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

struct MoonAStarEntry
{
    float score;
    CNodeAddress node;
};

struct MoonAStarCompare
{
    bool operator()(const MoonAStarEntry &a, const MoonAStarEntry &b) const { return a.score > b.score; }
};

bool MoonFindRouteAStar(CNodeAddress start, CNodeAddress target, std::vector<CNodeAddress> &route,
                        bool ignoreSwitchedOff = false)
{
    route.clear();
    if (start.IsEmpty() || target.IsEmpty())
        return false;
    CPathNode *startNode = ThePaths.FindNodePointer(start);
    CPathNode *targetNode = ThePaths.FindNodePointer(target);
    if (!startNode || !targetNode)
        return false;
    if (start == target) {
        route.push_back(start);
        return true;
    }

    std::priority_queue<MoonAStarEntry, std::vector<MoonAStarEntry>, MoonAStarCompare> open;
    std::map<uint32_t, float> best;
    std::map<uint32_t, CNodeAddress> parent;
    std::map<uint32_t, bool> closed;

    MoonAStarEntry first;
    first.node = start;
    first.score = MoonNodeDistance(startNode, targetNode);
    open.push(first);
    best[MoonNodeKey(start)] = 0.0f;

    int iterations = 0;
    while (!open.empty()) {
        if (++iterations > 600000)
            return false;
        const MoonAStarEntry current = open.top();
        open.pop();
        const uint32_t currentKey = MoonNodeKey(current.node);
        if (closed.find(currentKey) != closed.end())
            continue;
        closed[currentKey] = true;
        if (current.node == target) {
            CNodeAddress step = target;
            route.push_back(step);
            while (!(step == start)) {
                std::map<uint32_t, CNodeAddress>::iterator it = parent.find(MoonNodeKey(step));
                if (it == parent.end())
                    return false;
                step = it->second;
                route.push_back(step);
                if (route.size() > 5000)
                    return false;
            }
            std::reverse(route.begin(), route.end());
            return true;
        }

        CPathNode *node = ThePaths.FindNodePointer(current.node);
        if (!node)
            continue;
        const uint32_t region = current.node.GetRegion();
        if (!ThePaths.pAdjacentNodes[region])
            continue;
        const float currentCost = best[currentKey];
        for (int index = 0; index < node->NumberAdjNodes; index++) {
            const CNodeAddress next =
                ThePaths.pAdjacentNodes[region][node->IndexAdjacentNodes + index];
            if (next.IsEmpty())
                continue;
            CPathNode *nextNode = ThePaths.FindNodePointer(next);
            if (!nextNode)
                continue;
            if (!ignoreSwitchedOff && nextNode->SwitchedOff)
                continue;
            // DoPathSearch's rule: a car path never steps between a water node and a road node.
            if (nextNode->WaterNode != node->WaterNode)
                continue;
            const uint32_t nextKey = MoonNodeKey(next);
            if (closed.find(nextKey) != closed.end())
                continue;
            const float cost = currentCost + MoonNodeDistance(node, nextNode);
            std::map<uint32_t, float>::iterator found = best.find(nextKey);
            if (found != best.end() && found->second <= cost)
                continue;
            best[nextKey] = cost;
            parent[nextKey] = current.node;
            MoonAStarEntry entry;
            entry.node = next;
            entry.score = cost + MoonNodeDistance(nextNode, targetNode);
            open.push(entry);
        }
    }
    return false;
}

CNodeAddress MoonFindClosestNode(const CVector &position)
{
    CNodeAddress node = ThePaths.FindNodeClosestToCoors(position, PFGRAPH_CARS, 2500.0f, true, true, false, false, true);
    if (!node.IsEmpty())
        return node;
    node = ThePaths.FindNodeClosestToCoors(position, PFGRAPH_CARS, 2500.0f, false, true, false, false, true);
    if (!node.IsEmpty())
        return node;

    // Off the map's search rings (a waypoint in the sea or on the countryside): scan the loaded graph directly.
    float closest = 1.0e30f;
    CNodeAddress closestNode;
    for (int region = 0; region < NUM_PATH_MAP_AREAS; region++) {
        CPathNode *nodes = ThePaths.pNodes[region];
        if (!nodes)
            continue;
        for (int i = 0; i < ThePaths.NumNodes[region]; i++) {
            if (nodes[i].SwitchedOff)
                continue;
            const CVector point = nodes[i].GetCoors();
            const float dx = point.x - position.x;
            const float dy = point.y - position.y;
            const float distance = dx * dx + dy * dy;
            if (distance < closest) {
                closest = distance;
                closestNode.Set(region, i);
            }
        }
    }
    return closestNode;
}

int MoonLoadPathNodeRange(int first, int last)
{
    if (first < 0)
        first = 0;
    if (last >= NUM_PATH_MAP_AREAS)
        last = NUM_PATH_MAP_AREAS - 1;
    int loaded = 0;
    for (int region = first; region <= last; region++) {
        if (ThePaths.pNodes[region])
            continue;
        ThePaths.LoadPathFindData(region);
        if (ThePaths.pNodes[region])
            loaded++;
    }
    return loaded;
}

int lua_worldToRadarScreen(lua_State *L)
{
    const float x = (float)luaL_checknumber(L, 1);
    const float y = (float)luaL_checknumber(L, 2);
    CVector2D radar;
    CVector2D screen;
    CRadar::TransformRealWorldPointToRadarSpace(radar, CVector2D(x, y));
    CRadar::TransformRadarPointToScreenSpace(screen, radar);
    if (FrontEndMenuManager.DisplayingMap) {
        // CRadar's frontend-map transform is on the 640 x 448 HUD screen; the map fills the real screen.
        screen.x *= HUD_MULT_X;
        screen.y *= HUD_MULT_Y;
    }
    lua_pushnumber(L, screen.x);
    lua_pushnumber(L, screen.y);
    lua_pushboolean(L, fabsf(radar.x) <= 1.0f && fabsf(radar.y) <= 1.0f);
    return 3;
}

// The radar's (or the frontend map's) rectangle in framebuffer pixels. The game draws the ROUTE lines over it.
int lua_getRadarRect(lua_State *L)
{
    if (FrontEndMenuManager.DisplayingMap) {
        const float left = FrontEndMenuManager.StretchX(MAP_WINDOW_LEFT);
        const float top = FrontEndMenuManager.StretchY(MAP_WINDOW_TOP);
        const float right = FrontEndMenuManager.StretchX(MAP_WINDOW_RIGHT);
        const float bottom = FrontEndMenuManager.StretchY(MAP_WINDOW_BOTTOM);
        lua_pushnumber(L, left);
        lua_pushnumber(L, top);
        lua_pushnumber(L, right - left);
        lua_pushnumber(L, bottom - top);
        lua_pushboolean(L, 0);
        return 5;
    }
    const float left = SCALE_HUD_X(RADAR_LEFT);
    const float width = SCALE_HUD_X(RADAR_WIDTH);
    const float height = SCALE_HUD_Y(RADAR_HEIGHT);
    // RADAR_TOP_FROM_BOTTOM is the radar's top edge measured up from the screen's bottom; the map runs down from it.
    const float top = HUD_BOTTOM_Y(RADAR_TOP_FROM_BOTTOM);
    lua_pushnumber(L, left);
    lua_pushnumber(L, top);
    lua_pushnumber(L, width);
    lua_pushnumber(L, height);
    lua_pushboolean(L, 1);
    return 5;
}

int lua_getTargetBlipCoordinates(lua_State *L)
{
    for (int i = 0; i < NUM_RADAR_TRACES; i++) {
        const sRadarTrace &trace = CRadar::ms_RadarTrace[i];
        if (trace.nBlipSprite == RADAR_SPRITE_WAYPOINT) {
            lua_pushboolean(L, 1);
            lua_pushnumber(L, trace.position.x);
            lua_pushnumber(L, trace.position.y);
            lua_pushnumber(L, trace.position.z);
            return 4;
        }
    }
    lua_pushboolean(L, 0);
    lua_pushnumber(L, 0);
    lua_pushnumber(L, 0);
    lua_pushnumber(L, 0);
    return 4;
}

bool MoonClearWaypoint()
{
    bool found = false;
    for (int i = 0; i < NUM_RADAR_TRACES; i++) {
        if (CRadar::ms_RadarTrace[i].nBlipSprite == RADAR_SPRITE_WAYPOINT) {
            // ClearBlip takes a handle, not the array slot; GetNewUniqueBlipIndex makes the slot's current handle.
            CRadar::ClearBlip(CRadar::GetNewUniqueBlipIndex(i));
            found = true;
        }
    }
    FrontEndMenuManager.m_field2c = 0;
    return found;
}

int lua_setTargetBlipCoordinates(lua_State *L)
{
    const float x = (float)luaL_checknumber(L, 1);
    const float y = (float)luaL_checknumber(L, 2);
    const float z = (float)luaL_optnumber(L, 3, 0.0);
    MoonClearWaypoint();
    // The same trace the frontend's map creates when the player clicks T (Frontend.cpp's waypoint).
    const int blip = CRadar::SetCoordBlip(BLIPTYPE_COORDS, CVector(x, y, z), 0, BLIPDISPLAY_BLIPONLY, "CODEWAY");
    if (blip == -1) {
        lua_pushboolean(L, 0);
        return 1;
    }
    CRadar::SetBlipSprite(blip, RADAR_SPRITE_WAYPOINT);
    FrontEndMenuManager.m_field2c = blip;
    lua_pushboolean(L, 1);
    return 1;
}

int lua_removeWaypoint(lua_State *L)
{
    lua_pushboolean(L, MoonClearWaypoint());
    return 1;
}

// A route line drawn by the game's own 2D pass (CRadar::DrawMap / CRadar::DrawBlips), not by the ImGui overlay.
// The map is a streamed texture, so the line is not baked into it; it is rendered with the map's transform, under the
// radar's disc border and the map's own blips/legend, which is what makes it sit on the map rather than over it.
#define MOON_MAP_ROUTE_MAX_POINTS 1024
#define MOON_MAP_ROUTE_MAX_VERTS 8192

struct MoonMapRoutePoint
{
    float x, y;
};

static MoonMapRoutePoint moonMapRoute[MOON_MAP_ROUTE_MAX_POINTS];
static int moonMapRouteCount;
static RwIm2DVertex moonMapRouteVerts[MOON_MAP_ROUTE_MAX_VERTS];
static int moonMapRouteVertCount;

int lua_setMapRoute(lua_State *L)
{
    moonMapRouteCount = 0;
    if (!lua_istable(L, 1))
        return 0;
    const int count = lua_objlen(L, 1);
    for (int i = 1; i <= count && moonMapRouteCount < MOON_MAP_ROUTE_MAX_POINTS; i++) {
        lua_rawgeti(L, 1, i);
        if (lua_istable(L, -1)) {
            lua_getfield(L, -1, "x");
            lua_getfield(L, -2, "y");
            if (lua_isnumber(L, -2) && lua_isnumber(L, -1)) {
                moonMapRoute[moonMapRouteCount].x = (float)lua_tonumber(L, -2);
                moonMapRoute[moonMapRouteCount].y = (float)lua_tonumber(L, -1);
                moonMapRouteCount++;
            }
            lua_pop(L, 2);
        }
        lua_pop(L, 1);
    }
    return 0;
}

int lua_clearMapRoute(lua_State *L)
{
    (void)L;
    moonMapRouteCount = 0;
    return 0;
}

bool MoonClipRouteSegment(float &x1, float &y1, float &x2, float &y2, float left, float top, float right, float bottom)
{
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    float u1 = 0.0f, u2 = 1.0f;
    const float p[4] = {-dx, dx, -dy, dy};
    const float q[4] = {x1 - left, right - x1, y1 - top, bottom - y1};
    for (int i = 0; i < 4; i++) {
        if (p[i] == 0.0f) {
            if (q[i] < 0.0f)
                return false;
        } else {
            const float u = q[i] / p[i];
            if (p[i] < 0.0f) {
                if (u > u2)
                    return false;
                if (u > u1)
                    u1 = u;
            } else {
                if (u < u1)
                    return false;
                if (u < u2)
                    u2 = u;
            }
        }
    }
    const float nx1 = x1 + u1 * dx;
    const float ny1 = y1 + u1 * dy;
    const float nx2 = x1 + u2 * dx;
    const float ny2 = y1 + u2 * dy;
    x1 = nx1;
    y1 = ny1;
    x2 = nx2;
    y2 = ny2;
    return true;
}

bool MoonClipRouteEllipse(float &x1, float &y1, float &x2, float &y2, float cx, float cy, float rx, float ry)
{
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    const float fx = (x1 - cx) / rx;
    const float fy = (y1 - cy) / ry;
    const float gx = dx / rx;
    const float gy = dy / ry;
    const float a = gx * gx + gy * gy;
    const float b = 2.0f * (fx * gx + fy * gy);
    const float c = fx * fx + fy * fy - 1.0f;
    if (a == 0.0f)
        return c <= 0.0f;
    const float discriminant = b * b - 4.0f * a * c;
    if (discriminant < 0.0f)
        return false;
    const float root = sqrtf(discriminant);
    float u1 = (-b - root) / (2.0f * a);
    float u2 = (-b + root) / (2.0f * a);
    if (u1 < 0.0f)
        u1 = 0.0f;
    if (u2 > 1.0f)
        u2 = 1.0f;
    if (u1 > u2)
        return false;
    const float nx1 = x1 + u1 * dx;
    const float ny1 = y1 + u1 * dy;
    const float nx2 = x1 + u2 * dx;
    const float ny2 = y1 + u2 * dy;
    x1 = nx1;
    y1 = ny1;
    x2 = nx2;
    y2 = ny2;
    return true;
}

void MoonEmitRouteVertex(float x, float y, const CRGBA &colour)
{
    if (moonMapRouteVertCount >= MOON_MAP_ROUTE_MAX_VERTS)
        return;
    RwIm2DVertex *vertex = &moonMapRouteVerts[moonMapRouteVertCount++];
    RwIm2DVertexSetScreenX(vertex, x);
    RwIm2DVertexSetScreenY(vertex, y);
    RwIm2DVertexSetScreenZ(vertex, CSprite2d::NearScreenZ);
    RwIm2DVertexSetRecipCameraZ(vertex, CSprite2d::RecipNearClip);
    RwIm2DVertexSetU(vertex, 0.0f, CSprite2d::RecipNearClip);
    RwIm2DVertexSetV(vertex, 0.0f, CSprite2d::RecipNearClip);
    RwIm2DVertexSetIntRGBA(vertex, colour.red, colour.green, colour.blue, colour.alpha);
}

void MoonEmitRouteSegment(float x1, float y1, float x2, float y2, float halfWidth, const CRGBA &colour)
{
    const float dx = x2 - x1;
    const float dy = y2 - y1;
    const float length = sqrtf(dx * dx + dy * dy);
    if (length < 0.01f || moonMapRouteVertCount + 6 > MOON_MAP_ROUTE_MAX_VERTS)
        return;
    const float px = -dy / length * halfWidth;
    const float py = dx / length * halfWidth;
    MoonEmitRouteVertex(x1 + px, y1 + py, colour);
    MoonEmitRouteVertex(x2 + px, y2 + py, colour);
    MoonEmitRouteVertex(x2 - px, y2 - py, colour);
    MoonEmitRouteVertex(x1 + px, y1 + py, colour);
    MoonEmitRouteVertex(x2 - px, y2 - py, colour);
    MoonEmitRouteVertex(x1 - px, y1 - py, colour);
}

void MoonDrawMapRoute()
{
    if (moonMapRouteCount < 2)
        return;

    const bool frontendMap = FrontEndMenuManager.DisplayingMap;
    float left, top, width, height;
    if (frontendMap) {
        left = FrontEndMenuManager.StretchX(MAP_WINDOW_LEFT);
        top = FrontEndMenuManager.StretchY(MAP_WINDOW_TOP);
        width = FrontEndMenuManager.StretchX(MAP_WINDOW_RIGHT) - left;
        height = FrontEndMenuManager.StretchY(MAP_WINDOW_BOTTOM) - top;
    } else {
        left = SCALE_HUD_X(RADAR_LEFT);
        top = HUD_BOTTOM_Y(RADAR_TOP_FROM_BOTTOM);
        width = SCALE_HUD_X(RADAR_WIDTH);
        height = SCALE_HUD_Y(RADAR_HEIGHT);
    }
    if (width <= 0.0f || height <= 0.0f)
        return;

    const float screenWidth = SCREEN_WIDTH;
    const float lineWidth = screenWidth / 640.0f * 1.6f;
    const float widthPx = lineWidth < 2.0f ? 2.0f : lineWidth;
    const float margin = height * 0.05f < 1.0f ? 1.0f : height * 0.05f;
    const float right = left + width;
    const float bottom = top + height;
    const float centreX = left + width * 0.5f;
    const float centreY = top + height * 0.5f;
    const float radiusX = width * 0.5f - margin;
    const float radiusY = height * 0.5f - margin;

    moonMapRouteVertCount = 0;
    for (int pass = 0; pass < 2; pass++) {
        const float halfWidth = (pass == 0 ? widthPx + 2.0f : widthPx) * 0.5f;
        const CRGBA colour = pass == 0 ? CRGBA(0, 0, 0, 176) : CRGBA(0, 216, 255, 255);
        for (int i = 1; i < moonMapRouteCount; i++) {
            CVector2D radarStart, radarEnd, screenStart, screenEnd;
            CRadar::TransformRealWorldPointToRadarSpace(radarStart,
                                                        CVector2D(moonMapRoute[i - 1].x, moonMapRoute[i - 1].y));
            CRadar::TransformRealWorldPointToRadarSpace(radarEnd,
                                                        CVector2D(moonMapRoute[i].x, moonMapRoute[i].y));
            CRadar::TransformRadarPointToScreenSpace(screenStart, radarStart);
            CRadar::TransformRadarPointToScreenSpace(screenEnd, radarEnd);
            if (frontendMap) {
                // The frontend map's transform is on the 640 x 448 HUD screen, as its blips' transform is
                // (CRadar::DrawRadarSprite scales the same way); the map itself fills the real screen.
                screenStart.x *= HUD_MULT_X;
                screenStart.y *= HUD_MULT_Y;
                screenEnd.x *= HUD_MULT_X;
                screenEnd.y *= HUD_MULT_Y;
            }
            float x1 = screenStart.x, y1 = screenStart.y;
            float x2 = screenEnd.x, y2 = screenEnd.y;
            const bool visible = frontendMap
                                     ? MoonClipRouteSegment(x1, y1, x2, y2, left, top, right, bottom)
                                     : MoonClipRouteEllipse(x1, y1, x2, y2, centreX, centreY, radiusX, radiusY);
            if (visible)
                MoonEmitRouteSegment(x1, y1, x2, y2, halfWidth, colour);
        }
    }
    if (moonMapRouteVertCount == 0)
        return;

    RwRenderStateSet(rwRENDERSTATETEXTURERASTER, NULL);
    RwRenderStateSet(rwRENDERSTATESHADEMODE, (void *)rwSHADEMODEFLAT);
    RwRenderStateSet(rwRENDERSTATEVERTEXALPHAENABLE, (void *)TRUE);
    RwRenderStateSet(rwRENDERSTATECULLMODE, (void *)rwCULLMODECULLNONE);
    RwIm2DRenderPrimitive_BUGFIX(rwPRIMTYPETRILIST, moonMapRouteVerts, moonMapRouteVertCount);
}

int lua_loadPathNodes(lua_State *L)
{
    const int first = luaL_optint(L, 1, 0);
    const int last = luaL_optint(L, 2, NUM_PATH_MAP_AREAS - 1);
    lua_pushinteger(L, MoonLoadPathNodeRange(first, last));
    return 1;
}

int lua_findPath(lua_State *L)
{
    const float startX = (float)luaL_checknumber(L, 1);
    const float startY = (float)luaL_checknumber(L, 2);
    const float startZ = (float)luaL_checknumber(L, 3);
    const float targetX = (float)luaL_checknumber(L, 4);
    const float targetY = (float)luaL_checknumber(L, 5);
    const float targetZ = (float)luaL_checknumber(L, 6);
    int maxNodes = luaL_optint(L, 7, 512);
    if (maxNodes < 2)
        maxNodes = 2;
    if (maxNodes > 1024)
        maxNodes = 1024;

    const CVector start(startX, startY, startZ);
    const CVector target(targetX, targetY, targetZ);
    ThePaths.SetPathsNeededAtPosition(start);
    ThePaths.SetPathsNeededAtPosition(target);
    // The game streams path regions around the player; a whole-map route needs every map region loaded.
    MoonLoadPathNodeRange(0, NUM_PATH_MAP_AREAS - 1);

    std::vector<CNodeAddress> route;
    const CNodeAddress startNode = MoonFindClosestNode(start);
    const CNodeAddress targetNode = MoonFindClosestNode(target);
    if (!startNode.IsEmpty() && !targetNode.IsEmpty()) {
        // First the game's own search: it knows the road flags a local route needs. Its search is limited to the
        // regions around the player, so a route that stops short of the target is thrown away...
        CNodeAddress found[1024];
        Int16 count = 0;
        ThePaths.DoPathSearch(PFGRAPH_CARS, start, CNodeAddress(), target, found, &count, maxNodes, NULL, PF_HUGE_DIST,
                              NULL, PF_HUGE_DIST, false, EmptyNodeAddress, false, false);
        if (count > 0) {
            route.assign(found, found + count);
            CPathNode *last = ThePaths.FindNodePointer(route.back());
            CPathNode *wanted = ThePaths.FindNodePointer(targetNode);
            if (!last || !wanted || MoonNodeDistance(last, wanted) > 120.0f)
                route.clear();
        }
        // ...and A* over the whole loaded node graph takes over for the rest of the map. Mission road blocks are not a
        // reason for a GPS line to give up, so a second pass ignores the switched-off bits the scripts set.
        if (route.empty())
            MoonFindRouteAStar(startNode, targetNode, route);
        if (route.empty())
            MoonFindRouteAStar(startNode, targetNode, route, true);
        // The traffic graph is directed; when the outward path is cut, the same road exists the other way.
        if (route.empty()) {
            std::vector<CNodeAddress> reversed;
            if (MoonFindRouteAStar(targetNode, startNode, reversed, true)) {
                std::reverse(reversed.begin(), reversed.end());
                route = reversed;
            }
        }
    }

    lua_newtable(L);
    int added = 0;
    if (route.size() > (size_t)maxNodes) {
        // Keep the ends and spread the rest evenly: maxNodes is a drawing budget, not a road budget.
        for (int i = 0; i < maxNodes; i++) {
            const size_t index = (size_t)i * (route.size() - 1) / (size_t)(maxNodes - 1);
            CPathNode *node = ThePaths.FindNodePointer(route[index]);
            if (!node)
                continue;
            const CVector position = node->GetCoors();
            lua_newtable(L);
            lua_pushnumber(L, position.x);
            lua_setfield(L, -2, "x");
            lua_pushnumber(L, position.y);
            lua_setfield(L, -2, "y");
            lua_pushnumber(L, position.z);
            lua_setfield(L, -2, "z");
            lua_rawseti(L, -2, ++added);
        }
    } else {
        for (size_t i = 0; i < route.size(); i++) {
            CPathNode *node = ThePaths.FindNodePointer(route[i]);
            if (!node)
                continue;
            const CVector position = node->GetCoors();
            lua_newtable(L);
            lua_pushnumber(L, position.x);
            lua_setfield(L, -2, "x");
            lua_pushnumber(L, position.y);
            lua_setfield(L, -2, "y");
            lua_pushnumber(L, position.z);
            lua_setfield(L, -2, "z");
            lua_rawseti(L, -2, ++added);
        }
    }
    return 1;
}

// ---------------------------------------------------------------------------------------------------------------
// Expanded MoonLoader surface: pools, peds, vehicles, world, camera, blips, files and the opcode bridge.
// ---------------------------------------------------------------------------------------------------------------

template <typename PoolType>
int MoonPushPoolHandles(lua_State *L, PoolType &pool)
{
    lua_newtable(L);
    int count = 0;
    for (int i = 0; i < pool.GetSize(); i++) {
        typename PoolType::ReturnType *entity = pool.GetSlot(i);
        if (!entity)
            continue;
        lua_pushinteger(L, (lua_Integer)MoonHandleFor(entity));
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

int lua_getAllPeds(lua_State *L) { return MoonPushPoolHandles(L, CPools::GetPedPool()); }
int lua_getAllVehicles(lua_State *L) { return MoonPushPoolHandles(L, CPools::GetVehiclePool()); }
int lua_getAllObjects(lua_State *L) { return MoonPushPoolHandles(L, CPools::GetObjectPool()); }
int lua_getPedPoolSize(lua_State *L) { lua_pushinteger(L, CPools::GetPedPool().GetSize()); return 1; }
int lua_getVehiclePoolSize(lua_State *L) { lua_pushinteger(L, CPools::GetVehiclePool().GetSize()); return 1; }
int lua_getObjectPoolSize(lua_State *L) { lua_pushinteger(L, CPools::GetObjectPool().GetSize()); return 1; }

int lua_isCharValid(lua_State *L) { lua_pushboolean(L, MoonValidPed(MoonPedArg(L, 1))); return 1; }
int lua_isCarValid(lua_State *L) { lua_pushboolean(L, MoonValidVehicle(MoonVehicleArg(L, 1))); return 1; }
int lua_isObjectValid(lua_State *L) { lua_pushboolean(L, MoonValidObject(MoonObjectArg(L, 1))); return 1; }

int lua_getEntityType(lua_State *L)
{
    CEntity *entity = (CEntity *)MoonEntityArg(L, 1);
    lua_pushinteger(L, entity ? entity->GetType() : ENTITY_TYPE_NOTHING);
    return 1;
}

int lua_getCharArmour(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushnumber(L, ped ? ped->m_nArmour : 0.0f);
    return 1;
}

int lua_setCharArmour(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const float armour = (float)luaL_checknumber(L, 2);
    if (MoonValidPed(ped))
        ped->m_nArmour = armour;
    return 0;
}

int lua_getCharMaxHealth(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushnumber(L, ped ? ped->m_nMaxHealth : 0.0f);
    return 1;
}

int lua_setCharMaxHealth(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const float health = (float)luaL_checknumber(L, 2);
    if (MoonValidPed(ped))
        ped->m_nMaxHealth = health;
    return 0;
}

int lua_getCharWeapon(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushinteger(L, ped ? (lua_Integer)ped->GetWeapon()->GetWeaponType() : 0);
    return 1;
}

int lua_getCharAmmo(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    if (!ped) {
        lua_pushinteger(L, 0);
        lua_pushinteger(L, 0);
        return 2;
    }
    lua_pushinteger(L, ped->GetWeapon()->GetWeaponAmmoTotal());
    lua_pushinteger(L, ped->GetWeapon()->GetWeaponAmmoInClip());
    return 2;
}

int lua_giveWeaponToChar(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const int weapon = luaL_checkint(L, 2);
    const int ammo = luaL_optint(L, 3, 9999);
    if (!MoonValidPed(ped)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const int slot = ped->GiveWeapon((eWeaponType)weapon, ammo, false);
    lua_pushboolean(L, slot >= 0);
    return 1;
}

int lua_setCurrentCharWeapon(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const int weapon = luaL_checkint(L, 2);
    if (MoonValidPed(ped))
        ped->SetCurrentWeapon((eWeaponType)weapon);
    return 0;
}

int lua_isCharDead(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushboolean(L, ped ? !ped->IsAlive() : 0);
    return 1;
}

int lua_getCharSpeed(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushnumber(L, ped ? ped->GetMoveSpeed().Magnitude2D() : 0.0f);
    return 1;
}

int lua_getCharVelocity(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const CVector velocity = ped ? ped->GetMoveSpeed() : CVector();
    lua_pushnumber(L, velocity.x);
    lua_pushnumber(L, velocity.y);
    lua_pushnumber(L, velocity.z);
    return 3;
}

int lua_setCharVelocity(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const float x = (float)luaL_checknumber(L, 2);
    const float y = (float)luaL_checknumber(L, 3);
    const float z = (float)luaL_checknumber(L, 4);
    if (MoonValidPed(ped))
        ped->SetMoveSpeed(CVector(x, y, z));
    return 0;
}

int lua_getCharBonePosition(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const int bone = luaL_optint(L, 2, 8);
    if (!MoonValidPed(ped)) {
        lua_pushnumber(L, 0);
        lua_pushnumber(L, 0);
        lua_pushnumber(L, 0);
        return 3;
    }
    RwV3d position;
    ped->GetBonePosition(position, (uint32)bone, false);
    lua_pushnumber(L, position.x);
    lua_pushnumber(L, position.y);
    lua_pushnumber(L, position.z);
    return 3;
}

int lua_setCharVisible(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    if (MoonValidPed(ped))
        ped->m_nFlags.bIsVisible = lua_toboolean(L, 2) != 0;
    return 0;
}

int lua_setCharCollision(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    if (MoonValidPed(ped))
        ped->SetUsesCollision(lua_toboolean(L, 2) != 0);
    return 0;
}

bool MoonCharInVehicleType(CPed *ped, int type1, int type2)
{
    if (!MoonValidPed(ped) || !ped->m_pMyVehicle)
        return false;
    const int type = ped->m_pMyVehicle->GetVehicleType();
    return type == type1 || (type2 >= 0 && type == type2);
}

int lua_isCharInAnyBoat(lua_State *L) { lua_pushboolean(L, MoonCharInVehicleType(MoonPedArg(L, 1), VEHICLE_TYPE_BOAT, -1)); return 1; }
int lua_isCharInAnyHeli(lua_State *L) { lua_pushboolean(L, MoonCharInVehicleType(MoonPedArg(L, 1), VEHICLE_TYPE_HELI, -1)); return 1; }
int lua_isCharInAnyPlane(lua_State *L) { lua_pushboolean(L, MoonCharInVehicleType(MoonPedArg(L, 1), VEHICLE_TYPE_PLANE, VEHICLE_TYPE_FAKE_PLANE)); return 1; }
int lua_isCharInAnyBike(lua_State *L) { lua_pushboolean(L, MoonCharInVehicleType(MoonPedArg(L, 1), VEHICLE_TYPE_BIKE, VEHICLE_TYPE_BMX)); return 1; }

int lua_getCharCar(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    lua_pushinteger(L, (lua_Integer)MoonHandleFor(MoonValidPed(ped) ? ped->m_pMyVehicle : NULL));
    return 1;
}

int lua_getCarHealth(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_pushnumber(L, vehicle ? vehicle->m_nHealth : 0.0f);
    return 1;
}

int lua_setCarHealth(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    const float health = (float)luaL_checknumber(L, 2);
    if (MoonValidVehicle(vehicle))
        vehicle->m_nHealth = health;
    return 0;
}

int lua_fixCar(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    if (MoonValidVehicle(vehicle))
        vehicle->Fix();
    return 0;
}

int lua_explodeCar(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    if (MoonValidVehicle(vehicle))
        vehicle->BlowUpCar(NULL, false);
    return 0;
}

int lua_getCarSpeed(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_pushnumber(L, vehicle ? vehicle->GetMoveSpeed().Magnitude2D() : 0.0f);
    return 1;
}

int lua_getCarVelocity(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    const CVector velocity = vehicle ? vehicle->GetMoveSpeed() : CVector();
    lua_pushnumber(L, velocity.x);
    lua_pushnumber(L, velocity.y);
    lua_pushnumber(L, velocity.z);
    return 3;
}

int lua_setCarVelocity(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    const float x = (float)luaL_checknumber(L, 2);
    const float y = (float)luaL_checknumber(L, 3);
    const float z = (float)luaL_checknumber(L, 4);
    if (MoonValidVehicle(vehicle))
        vehicle->SetMoveSpeed(CVector(x, y, z));
    return 0;
}

int lua_getCarHeading(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_pushnumber(L, vehicle ? vehicle->GetHeading() : 0.0f);
    return 1;
}

int lua_setCarHeading(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    const float heading = (float)luaL_checknumber(L, 2);
    if (MoonValidVehicle(vehicle))
        vehicle->SetHeading(heading);
    return 0;
}

int lua_getCarColours(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_pushinteger(L, vehicle ? vehicle->m_colour1 : 0);
    lua_pushinteger(L, vehicle ? vehicle->m_colour2 : 0);
    return 2;
}

int lua_setCarColours(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    const int colour1 = luaL_checkint(L, 2);
    const int colour2 = luaL_optint(L, 3, colour1);
    if (MoonValidVehicle(vehicle)) {
        vehicle->m_colour1 = (uint8)colour1;
        vehicle->m_colour2 = (uint8)colour2;
    }
    return 0;
}

int lua_isCarEngineOn(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_pushboolean(L, vehicle ? vehicle->m_nVehicleFlags.bEngineOn : 0);
    return 1;
}

int lua_setCarEngineOn(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    if (MoonValidVehicle(vehicle))
        vehicle->SetEngineOn(lua_toboolean(L, 2) != 0);
    return 0;
}

int lua_getCarOccupants(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_newtable(L);
    int count = 0;
    if (!MoonValidVehicle(vehicle))
        return 1;
    if (vehicle->pDriver) {
        lua_pushinteger(L, (lua_Integer)MoonHandleFor(vehicle->pDriver));
        lua_rawseti(L, -2, ++count);
    }
    for (int i = 0; i < vehicle->m_nNumPassengers && i < MAX_PASSENGERS; i++) {
        if (!vehicle->pPassengers[i])
            continue;
        lua_pushinteger(L, (lua_Integer)MoonHandleFor(vehicle->pPassengers[i]));
        lua_rawseti(L, -2, ++count);
    }
    return 1;
}

int lua_getCarTrailer(lua_State *L)
{
    CVehicle *tractor = MoonVehicleArg(L, 1);
    CVehicle *trailer = NULL;
    if (MoonValidVehicle(tractor)) {
        CVehiclePool &pool = CPools::GetVehiclePool();
        for (int i = 0; i < pool.GetSize(); i++) {
            CVehicle *vehicle = pool.GetSlot(i);
            if (vehicle && vehicle->m_pTowingVehicle == tractor) {
                trailer = vehicle;
                break;
            }
        }
    }
    lua_pushinteger(L, (lua_Integer)MoonHandleFor(trailer));
    return 1;
}

int lua_attachTrailerToCar(lua_State *L)
{
    CVehicle *tractor = MoonVehicleArg(L, 1);
    CVehicle *trailer = MoonVehicleArg(L, 2);
    if (!MoonValidVehicle(tractor) || !MoonValidVehicle(trailer)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, trailer->SetTowLink(tractor, false));
    return 1;
}

int lua_detachTrailerFromCar(lua_State *L)
{
    CVehicle *trailer = MoonVehicleArg(L, 1);
    if (!MoonValidVehicle(trailer)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    lua_pushboolean(L, trailer->BreakTowLink());
    return 1;
}

int lua_isCarUpsideDown(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_pushboolean(L, vehicle ? vehicle->IsUpsideDown() : 0);
    return 1;
}

int lua_isCarOnAllWheels(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_pushboolean(L, vehicle ? vehicle->GetNumContactWheels() >= 4 : 0);
    return 1;
}

int lua_setCarVisible(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    if (MoonValidVehicle(vehicle))
        vehicle->m_nFlags.bIsVisible = lua_toboolean(L, 2) != 0;
    return 0;
}

int lua_setCarCollision(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    if (MoonValidVehicle(vehicle))
        vehicle->SetUsesCollision(lua_toboolean(L, 2) != 0);
    return 0;
}

int lua_getPlayerHealth(lua_State *L)
{
    CPed *ped = FindPlayerPed();
    lua_pushnumber(L, ped ? ped->m_nHealth : 0.0f);
    return 1;
}

int lua_setPlayerHealth(lua_State *L)
{
    CPed *ped = FindPlayerPed();
    if (ped)
        ped->m_nHealth = (float)luaL_checknumber(L, 1);
    return 0;
}

int lua_getPlayerArmour(lua_State *L)
{
    CPed *ped = FindPlayerPed();
    lua_pushnumber(L, ped ? ped->m_nArmour : 0.0f);
    return 1;
}

int lua_setPlayerArmour(lua_State *L)
{
    CPed *ped = FindPlayerPed();
    if (ped)
        ped->m_nArmour = (float)luaL_checknumber(L, 1);
    return 0;
}

int lua_getPlayerModel(lua_State *L)
{
    CPed *ped = FindPlayerPed();
    lua_pushinteger(L, ped ? ped->m_nModelIndex : 0);
    return 1;
}

int lua_getPlayerWantedLevel(lua_State *L)
{
    CWanted *wanted = FindPlayerWanted();
    lua_pushinteger(L, wanted ? (lua_Integer)wanted->GetWantedLevel() : 0);
    return 1;
}

int lua_setPlayerWantedLevel(lua_State *L)
{
    CWanted *wanted = FindPlayerWanted();
    if (wanted)
        wanted->SetWantedLevel(luaL_checkint(L, 1));
    return 0;
}

int lua_clearWantedLevel(lua_State *L)
{
    (void)L;
    CWanted *wanted = FindPlayerWanted();
    if (wanted) {
        wanted->SetWantedLevel(0);
        wanted->ResetPolicePursuit();
    }
    return 0;
}

int lua_getWeather(lua_State *L)
{
    lua_pushinteger(L, CWeather::NewWeatherType);
    return 1;
}

int lua_setWeather(lua_State *L)
{
    CWeather::ForceWeatherNow((Int16)luaL_checkint(L, 1));
    return 0;
}

int lua_forceWeather(lua_State *L)
{
    CWeather::ForceWeather((Int16)luaL_checkint(L, 1));
    return 0;
}

int lua_releaseWeather(lua_State *L)
{
    (void)L;
    CWeather::ReleaseWeather();
    return 0;
}

int lua_getGameSpeed(lua_State *L)
{
    lua_pushnumber(L, CTimer::ms_fTimeScale);
    return 1;
}

int lua_setGameSpeed(lua_State *L)
{
    float speed = (float)luaL_checknumber(L, 1);
    if (speed < 0.1f)
        speed = 0.1f;
    if (speed > 10.0f)
        speed = 10.0f;
    CTimer::ms_fTimeScale = speed;
    return 0;
}

int lua_getGroundZFor3dCoord(lua_State *L)
{
    const float x = (float)luaL_checknumber(L, 1);
    const float y = (float)luaL_checknumber(L, 2);
    const float z = (float)luaL_checknumber(L, 3);
    bool found = false;
    const float ground = CWorld::FindGroundZFor3DCoord(x, y, z, &found, NULL);
    lua_pushnumber(L, ground);
    lua_pushboolean(L, found);
    return 2;
}

int lua_getCameraPosition(lua_State *L)
{
    const CVector position = TheCamera.GetPosition();
    lua_pushnumber(L, position.x);
    lua_pushnumber(L, position.y);
    lua_pushnumber(L, position.z);
    return 3;
}

int lua_getCameraFov(lua_State *L)
{
    lua_pushnumber(L, TheCamera.FindCamFOV());
    return 1;
}

int lua_setCameraBehindPlayer(lua_State *L)
{
    (void)L;
    TheCamera.Restore();
    return 0;
}

int lua_restoreCameraJumpcut(lua_State *L)
{
    (void)L;
    TheCamera.RestoreWithJumpCut();
    return 0;
}

int lua_setCameraFade(lua_State *L)
{
    const float time = (float)luaL_checknumber(L, 1);
    const bool fadeOut = lua_toboolean(L, 2) != 0;
    TheCamera.Fade(time, fadeOut ? CCamera::FADE_OUT : CCamera::FADE_IN);
    return 0;
}

int lua_shakeCamera(lua_State *L)
{
    const float power = (float)luaL_checknumber(L, 1);
    const float x = (float)luaL_optnumber(L, 2, 0.0f);
    const float y = (float)luaL_optnumber(L, 3, 0.0f);
    const float z = (float)luaL_optnumber(L, 4, 0.0f);
    TheCamera.CamShake(power, x, y, z);
    return 0;
}

int lua_addBlipForCoord(lua_State *L)
{
    const float x = (float)luaL_checknumber(L, 1);
    const float y = (float)luaL_checknumber(L, 2);
    const float z = (float)luaL_optnumber(L, 3, 0.0f);
    lua_pushinteger(L, CRadar::SetCoordBlip(BLIPTYPE_COORDS, CVector(x, y, z), 0, BLIPDISPLAY_BOTH, NULL));
    return 1;
}

int lua_addBlipForChar(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    if (!MoonValidPed(ped)) {
        lua_pushinteger(L, -1);
        return 1;
    }
    lua_pushinteger(L, CRadar::SetEntityBlip(BLIPTYPE_CHAR, CPools::GetPedRef(ped), 0, BLIPDISPLAY_BOTH, NULL));
    return 1;
}

int lua_addBlipForCar(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    if (!MoonValidVehicle(vehicle)) {
        lua_pushinteger(L, -1);
        return 1;
    }
    lua_pushinteger(L, CRadar::SetEntityBlip(BLIPTYPE_CAR, CPools::GetVehicleRef(vehicle), 0, BLIPDISPLAY_BOTH, NULL));
    return 1;
}

int lua_addBlipForObject(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    if (!MoonValidObject(object)) {
        lua_pushinteger(L, -1);
        return 1;
    }
    lua_pushinteger(L, CRadar::SetEntityBlip(BLIPTYPE_OBJECT, CPools::GetObjectRef(object), 0, BLIPDISPLAY_BOTH, NULL));
    return 1;
}

int lua_removeBlip(lua_State *L)
{
    CRadar::ClearBlip(luaL_checkint(L, 1));
    return 0;
}

int lua_changeBlipColour(lua_State *L) { CRadar::ChangeBlipColour(luaL_checkint(L, 1), luaL_checkint(L, 2)); return 0; }
int lua_changeBlipScale(lua_State *L) { CRadar::ChangeBlipScale(luaL_checkint(L, 1), luaL_checkint(L, 2)); return 0; }
int lua_setBlipSprite(lua_State *L) { CRadar::SetBlipSprite(luaL_checkint(L, 1), luaL_checkint(L, 2)); return 0; }
int lua_setBlipDisplay(lua_State *L) { CRadar::ChangeBlipDisplay(luaL_checkint(L, 1), (eBlipDisplay)luaL_checkint(L, 2)); return 0; }
int lua_setCoordBlipAppearance(lua_State *L) { CRadar::SetCoordBlipAppearance(luaL_checkint(L, 1), (UInt8)luaL_checkint(L, 2)); return 0; }

int lua_setBlipCoordinates(lua_State *L)
{
    const int index = CRadar::GetActualBlipArrayIndex(luaL_checkint(L, 1));
    if (index < 0 || index >= NUM_RADAR_TRACES) {
        lua_pushboolean(L, 0);
        return 1;
    }
    CRadar::ms_RadarTrace[index].position =
        CVector((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4));
    lua_pushboolean(L, 1);
    return 1;
}

int lua_fileExists(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    FILE *file = fopen(path, "rb");
    if (file)
        fclose(file);
    lua_pushboolean(L, file != NULL);
    return 1;
}

int lua_readFile(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    FILE *file = fopen(path, "rb");
    if (!file) {
        lua_pushnil(L);
        return 1;
    }
    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size < 0 || size > 32 * 1024 * 1024) {
        fclose(file);
        lua_pushnil(L);
        return 1;
    }
    std::string content;
    content.resize((size_t)size);
    if (size > 0 && fread(&content[0], 1, (size_t)size, file) != (size_t)size) {
        fclose(file);
        lua_pushnil(L);
        return 1;
    }
    fclose(file);
    lua_pushlstring(L, content.data(), content.size());
    return 1;
}

int lua_writeFile(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    size_t length = 0;
    const char *data = luaL_checklstring(L, 2, &length);
    FILE *file = fopen(path, "wb");
    if (!file) {
        lua_pushboolean(L, 0);
        return 1;
    }
    const size_t written = length ? fwrite(data, 1, length, file) : 0;
    fclose(file);
    lua_pushboolean(L, written == length);
    return 1;
}

void MoonOpcodePut8(UInt8 *buffer, int &position, int value) { buffer[position++] = (UInt8)value; }
void MoonOpcodePut16(UInt8 *buffer, int &position, int value)
{
    buffer[position++] = (UInt8)(value & 0xFF);
    buffer[position++] = (UInt8)((value >> 8) & 0xFF);
}
void MoonOpcodePut32(UInt8 *buffer, int &position, Int32 value)
{
    for (int i = 0; i < 4; i++)
        buffer[position++] = (UInt8)((value >> (i * 8)) & 0xFF);
}
void MoonOpcodePutFloat(UInt8 *buffer, int &position, float value)
{
    Int32 bits;
    memcpy(&bits, &value, 4);
    MoonOpcodePut32(buffer, position, bits);
}

// Reads argument `index` from the runOpcode argument table: each entry is {type, value}. CLEO memory opcodes use plain
// integer arguments (address, size, value, virtual protect), so they do not go through the SCM parameter encoder.
bool MoonOpcodeNumberArg(lua_State *L, int tableIndex, int index, lua_Number *value)
{
    bool found = false;
    lua_rawgeti(L, tableIndex, index);
    if (lua_istable(L, -1)) {
        lua_rawgeti(L, -1, 2);
        if (lua_isnumber(L, -1)) {
            *value = lua_tonumber(L, -1);
            found = true;
        }
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
    return found;
}

// Low-level SCM opcode bridge. The caller supplies the argument types because the script VM has no signature table:
//   runOpcode(0x00A0, {{"ped", playerPed}}, "fff")  -- GET_CHAR_COORDINATES: x, y, z
// Types are i/f/b (numbers), ped/car/obj (Moon handles translated to script handles) and g/l (variable index).
// Result types are the same letters plus b for the compare flag. Not every opcode is safe outside a real script
// (mission/control-flow commands); this is for ordinary getters, setters and actions.
int lua_runOpcode(lua_State *L)
{
    const int opcode = luaL_checkint(L, 1);
    // Port opcode 0x7F02: toggle the HUD/UI aspect fix (hud_aspect_fix.h + the front end's StretchX wrapper).
    if (opcode == 0x7F02) {
        int enabled = 1;
        if (lua_istable(L, 2)) {
            lua_rawgeti(L, 2, 1);
            if (lua_istable(L, -1)) {
                lua_rawgeti(L, -1, 2);
                enabled = (int)lua_tointeger(L, -1);
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        gWaHudAspectFix = enabled != 0;
        lua_pushboolean(L, 1);
        return 1;
    }
    // Port opcode 0x7F01: set the game's widescreen option (camera aspect/FOV) and clear the cinematic bars.
    // This is the opcode the Widescreen Fix sample uses; real SCM opcodes keep their 0..2638 range.
    if (opcode == 0x7F01) {
        int enabled = 0;
        if (lua_istable(L, 2)) {
            lua_rawgeti(L, 2, 1);
            if (lua_istable(L, -1)) {
                lua_rawgeti(L, -1, 2);
                enabled = (int)lua_tointeger(L, -1);
                lua_pop(L, 1);
            }
            lua_pop(L, 1);
        }
        FrontEndMenuManager.m_PrefsUseWideScreen = enabled != 0;
        TheCamera.SetWideScreenOff();
        lua_pushboolean(L, 1);
        return 1;
    }
    // CLEO memory opcodes are handled by OpcodeBridge/MemoryMapper. virtual_protect is accepted and ignored (wasm
    // linear memory is writable). Unknown addresses get the mapper's deduplicated miss fallback, never a raw deref.
    if (opcode == 0x0A8C || opcode == 0x0A8D) {
        lua_Number addressArg, sizeArg, valueArg;
        if (!MoonOpcodeNumberArg(L, 2, 1, &addressArg) || !MoonOpcodeNumberArg(L, 2, 2, &sizeArg)) {
            lua_pushnil(L);
            return 1;
        }
        const uint32_t address = (uint32_t)(UInt64)(Int64)addressArg;
        const uint32_t size = (uint32_t)(UInt64)(Int64)sizeArg;
        if (size != 1 && size != 2 && size != 4 && size != 8) {
            lua_pushnil(L);
            return 1;
        }
        if (opcode == 0x0A8D) {
            int ok = 0;
            const UInt64 value = WaOpcode0A8D(address, size, &ok);
            if (!ok) {
                lua_pushnil(L);
                return 1;
            }
            lua_pushnumber(L, (lua_Number)(Int64)value);
            return 1;
        }
        if (!MoonOpcodeNumberArg(L, 2, 3, &valueArg)) {
            lua_pushnil(L);
            return 1;
        }
        lua_pushboolean(L, WaOpcode0A8C(address, size, (UInt64)(Int64)valueArg) ? 1 : 0);
        return 1;
    }
    // Core companion opcodes frequently used by memory-patch mods. These are direct handlers so they do not depend on
    // a real CRunningScript's variable space; the Lua bridge's result types expose the values.
    if (opcode == 0x00BF) {
        int hours = 0, minutes = 0;
        WaOpcode00BF(&hours, &minutes);
        lua_pushinteger(L, hours);
        lua_pushinteger(L, minutes);
        return 2;
    }
    if (opcode == 0x00C0) {
        lua_Number hours = 0, minutes = 0;
        if (MoonOpcodeNumberArg(L, 2, 1, &hours) && MoonOpcodeNumberArg(L, 2, 2, &minutes))
            WaOpcode00C0((int)hours, (int)minutes);
        return 0;
    }
    if (opcode == 0x01B6) {
        lua_Number weather = 0;
        if (MoonOpcodeNumberArg(L, 2, 1, &weather))
            WaOpcode01B6((int)weather);
        return 0;
    }
    if (opcode == 0x0337) {
        lua_Number pedHandle = 0, visible = 0;
        if (MoonOpcodeNumberArg(L, 2, 1, &pedHandle) && MoonOpcodeNumberArg(L, 2, 2, &visible)) {
            CPed *ped = (CPed *)MoonHandlePtr((uint32_t)(UInt64)(Int64)pedHandle);
            if (MoonValidPed(ped))
                WaOpcode0337(ped, visible != 0);
        }
        return 0;
    }
    if (opcode == 0x00AA) {
        lua_Number carHandle = 0;
        if (!MoonOpcodeNumberArg(L, 2, 1, &carHandle)) {
            lua_pushnil(L);
            return 1;
        }
        CVehicle *vehicle = (CVehicle *)MoonHandlePtr((uint32_t)(UInt64)(Int64)carHandle);
        if (!MoonValidVehicle(vehicle)) {
            lua_pushnil(L);
            return 1;
        }
        float x = 0, y = 0, z = 0;
        WaOpcode00AA(vehicle, &x, &y, &z);
        lua_pushnumber(L, x);
        lua_pushnumber(L, y);
        lua_pushnumber(L, z);
        return 3;
    }
    if (opcode == 0x02E0) {
        lua_Number pedHandle = 0;
        if (!MoonOpcodeNumberArg(L, 2, 1, &pedHandle)) {
            lua_pushboolean(L, 0);
            return 1;
        }
        CPed *ped = (CPed *)MoonHandlePtr((uint32_t)(UInt64)(Int64)pedHandle);
        lua_pushboolean(L, MoonValidPed(ped) && WaOpcode02E0(ped) ? 1 : 0);
        return 1;
    }
    if (opcode < 0 || opcode > 2638) {
        lua_pushnil(L);
        return 1;
    }

    UInt8 buffer[4096];
    int position = 0;
    MoonOpcodePut16(buffer, position, opcode);

    int argumentCount = 0;
    if (lua_istable(L, 2)) {
        const int count = lua_objlen(L, 2);
        for (int i = 1; i <= count && argumentCount < 24 && position + 16 < (int)sizeof(buffer); i++) {
            lua_rawgeti(L, 2, i);
            if (!lua_istable(L, -1)) {
                lua_pop(L, 1);
                continue;
            }
            lua_rawgeti(L, -1, 1);
            lua_rawgeti(L, -2, 2);
            const char *type = lua_tostring(L, -2);
            if (!type) {
                lua_pop(L, 3);
                continue;
            }
            const char first = type[0];
            if (first == 'i' || first == 'b') {
                MoonOpcodePut8(buffer, position, ARGLIST_VALUE);
                MoonOpcodePut32(buffer, position, (Int32)lua_tointeger(L, -1));
            } else if (first == 'f') {
                MoonOpcodePut8(buffer, position, ARGLIST_FLOAT);
                MoonOpcodePutFloat(buffer, position, (float)lua_tonumber(L, -1));
            } else if (first == 'g' || first == 'l') {
                MoonOpcodePut8(buffer, position, first == 'g' ? ARGLIST_GLOBAL : ARGLIST_LOCAL);
                MoonOpcodePut16(buffer, position, (int)lua_tointeger(L, -1));
            } else if (first == 'p' || first == 'c' || first == 'o') {
                const uint32_t handle = (uint32_t)(Int64)lua_tonumber(L, -1);
                void *pointer = MoonHandlePtr(handle);
                Int32 reference = -1;
                if (first == 'p' && MoonValidPed((CPed *)pointer))
                    reference = CPools::GetPedRef((CPed *)pointer);
                else if (first == 'c' && MoonValidVehicle((CVehicle *)pointer))
                    reference = CPools::GetVehicleRef((CVehicle *)pointer);
                else if (first == 'o' && MoonValidObject((CObject *)pointer))
                    reference = CPools::GetObjectRef((CObject *)pointer);
                MoonOpcodePut8(buffer, position, ARGLIST_VALUE);
                MoonOpcodePut32(buffer, position, reference);
            } else {
                lua_pop(L, 3);
                continue;
            }
            argumentCount++;
            lua_pop(L, 3);
        }
    }

    // Cap the result signature: it is caller-supplied, indexes Locals[] and pushes that many Lua values. An unbounded
    // string could read past Locals or overflow the C function's Lua stack.
    char results[17];
    size_t resultLength = 0;
    if (lua_isstring(L, 3)) {
        const char *raw = lua_tostring(L, 3);
        resultLength = raw ? strlen(raw) : 0;
        if (resultLength > sizeof(results) - 1)
            resultLength = sizeof(results) - 1;
        memcpy(results, raw ? raw : "", resultLength);
    } else {
        resultLength = 0;
    }
    results[resultLength] = 0;
    int resultSlots = 0;
    for (size_t i = 0; i < resultLength; i++) {
        if (results[i] == 'b')
            continue;
        MoonOpcodePut8(buffer, position, ARGLIST_LOCAL);
        MoonOpcodePut16(buffer, position, resultSlots++);
    }

    CRunningScript script;
    script.Init();
    script.BaseAddressOfThisScript = buffer;
    script.PCPointer = buffer;
    script.bActive = true;
    script.ScriptBrainType = 0;
    script.ProcessOneCommand();

    if (resultLength > 0)
        luaL_checkstack(L, (int)resultLength + 4, "too many opcode results");
    int slot = 0;
    for (size_t i = 0; i < resultLength; i++) {
        const char kind = results[i];
        if (kind == 'i') {
            lua_pushinteger(L, script.Locals[slot++]);
        } else if (kind == 'f') {
            float value;
            memcpy(&value, &script.Locals[slot++], 4);
            lua_pushnumber(L, value);
        } else if (kind == 'b') {
            lua_pushboolean(L, script.CmpFlag);
        } else if (kind == 'p' || kind == 'c' || kind == 'o') {
            const Int32 reference = script.Locals[slot++];
            void *pointer = NULL;
            if (kind == 'p')
                pointer = CPools::GetPed(reference);
            else if (kind == 'c')
                pointer = CPools::GetVehicle(reference);
            else
                pointer = CPools::GetObject(reference);
            lua_pushinteger(L, (lua_Integer)MoonHandleFor(pointer));
        } else {
            lua_pushnil(L);
        }
    }
    return (int)resultLength;
}

// Browser-side sound playback. The worker posts a small command to the page, where an Audio element (optionally routed
// through a Web Audio panner) plays it. The game's own mixer is unaffected.
// Asset streamer bridge: the worker cannot await fetch(), so prefetch requests are posted to the page, which fetches
// while the game keeps running; the page sets a shared status word the Lua streamer polls with Atomics.
EM_JS(int, gtasa_streamer_prefetch, (const char *path, int slot), {
    try {
        const sab = self.webandreasAssetStatus;
        if (!sab)
            return 0;
        const status = new Int32Array(sab);
        if (slot < 0 || slot >= status.length)
            return 0;
        Atomics.store(status, slot, 0);
        const filePath = UTF8ToString(path);
        const message = {type: 'prefetchAsset', slot: slot, path: filePath};
        if (typeof self.webandreasChunkfsAssetInfo === 'function') {
            const info = self.webandreasChunkfsAssetInfo(filePath);
            if (info) {
                if (info.mod || info.opfs) {
                    Atomics.store(status, slot, 1);
                    return 1;
                }
                if (info.chunks)
                    message.chunks = info.chunks;
            }
        } else if (typeof self.webandreasHttpfsAssetInfo === 'function') {
            const info = self.webandreasHttpfsAssetInfo(filePath);
            if (info && info.mod) {
                Atomics.store(status, slot, 1);
                return 1;
            }
        }
        postMessage(message);
        return 1;
    } catch (error) {
        return 0;
    }
});
EM_JS(int, gtasa_streamer_status, (int slot), {
    try {
        const sab = self.webandreasAssetStatus;
        if (!sab)
            return 1;
        const status = new Int32Array(sab);
        if (slot < 0 || slot >= status.length)
            return 2;
        return Atomics.load(status, slot);
    } catch (error) {
        return 1;
    }
});

EM_JS(void, gtasa_moon_audio, (int cmd, int id, const char *url, float volume, int loop, float x, float y, float z), {
    try {
        postMessage({__moonAudio: {cmd: cmd, id: id, url: url ? UTF8ToString(url) : '', volume: volume,
                                   loop: loop, x: x, y: y, z: z}});
    } catch (error) {}
});

int lua_playAudioStream(lua_State *L)
{
    const char *url = luaL_checkstring(L, 1);
    const bool loop = lua_toboolean(L, 2) != 0;
    const float volume = (float)luaL_optnumber(L, 3, 1.0);
    static int nextId = 1;
    const int id = nextId++;
    gtasa_moon_audio(0, id, url, volume, loop ? 1 : 0, 0.0f, 0.0f, 0.0f);
    lua_pushinteger(L, id);
    return 1;
}

int lua_stopAudioStream(lua_State *L)
{
    gtasa_moon_audio(1, luaL_checkint(L, 1), NULL, 0.0f, 0, 0.0f, 0.0f, 0.0f);
    return 0;
}

int lua_setAudioStreamVolume(lua_State *L)
{
    gtasa_moon_audio(2, luaL_checkint(L, 1), NULL, (float)luaL_checknumber(L, 2), 0, 0.0f, 0.0f, 0.0f);
    return 0;
}

int lua_setAudioStreamPos(lua_State *L)
{
    gtasa_moon_audio(3, luaL_checkint(L, 1), NULL, 0.0f, 0,
                     (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3), (float)luaL_checknumber(L, 4));
    return 0;
}

int lua_setAudioListenerPos(lua_State *L)
{
    gtasa_moon_audio(4, 0, NULL, 0.0f, 0,
                     (float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3));
    return 0;
}

int lua_playFrontendSound(lua_State *L)
{
    const int event = luaL_checkint(L, 1);
    const float volume = (float)luaL_optnumber(L, 2, 0.0);
    AudioEngine.ReportFrontendAudioEvent((tAudioEvent)event, volume, 1.0f);
    return 0;
}

int lua_printBig(lua_State *L)
{
    const char *text = luaL_checkstring(L, 1);
    const int style = luaL_optint(L, 3, 0);
    static char buffer[512];
    strncpy(buffer, text, sizeof(buffer) - 1);
    buffer[sizeof(buffer) - 1] = 0;
    CHud::SetBigMessage(buffer, (UInt16)(style < 0 ? 0 : style));
    return 0;
}

// Synchronous HTTP from the worker (XMLHttpRequest is allowed to block there). CORS still applies, and this blocks the
// game while the request is in flight; use it for small remote-config/telemetry calls, not per-frame traffic.
EM_JS(int, gtasa_moon_http, (const char *url, const char *method, const char *body, char *out, int cap, int *status), {
    try {
        var xhr = new XMLHttpRequest();
        xhr.open(UTF8ToString(method), UTF8ToString(url), false);
        xhr.send(body ? UTF8ToString(body) : null);
        var text = xhr.responseText || '';
        // Truncate by UTF-8 byte budget, not UTF-16 code units: cutting a multi-byte string at cap-1 chars could still
        // be up to 3x cap bytes, and returning that length made the C side read past the 1 MB receive buffer.
        if (lengthBytesUTF8(text) >= cap) {
            var lo = 0, hi = text.length;
            while (lo < hi) {
                var mid = (lo + hi + 1) >> 1;
                if (lengthBytesUTF8(text.substring(0, mid)) < cap)
                    lo = mid;
                else
                    hi = mid - 1;
            }
            text = text.substring(0, lo);
        }
        stringToUTF8(text, out, cap);
        HEAP32[status >> 2] = xhr.status;
        return lengthBytesUTF8(text);
    } catch (error) {
        HEAP32[status >> 2] = 0;
        return -1;
    }
});

static char moonHttpBuffer[1024 * 1024];

int lua_httpRequest(lua_State *L)
{
    const char *method = luaL_checkstring(L, 1);
    const char *url = luaL_checkstring(L, 2);
    const char *body = lua_isstring(L, 3) ? lua_tostring(L, 3) : NULL;
    int status = 0;
    const int length = gtasa_moon_http(url, method, body, moonHttpBuffer, sizeof(moonHttpBuffer), &status);
    if (length < 0 || status <= 0) {
        lua_pushnil(L);
        lua_pushinteger(L, status);
        return 2;
    }
    lua_pushlstring(L, moonHttpBuffer, (size_t)length);
    lua_pushinteger(L, status);
    return 2;
}

int lua_httpGet(lua_State *L)
{
    lua_settop(L, 1);
    lua_pushstring(L, "GET");
    lua_insert(L, 1);
    return lua_httpRequest(L);
}

int lua_httpPost(lua_State *L)
{
    lua_settop(L, 2);
    lua_pushstring(L, "POST");
    lua_insert(L, 1);
    return lua_httpRequest(L);
}

EM_JS(int, gtasa_moon_ws_connect, (const char *url), {
    try {
        var list = Module['moonSockets'] || (Module['moonSockets'] = []);
        // Reuse closed slots and cap the per-socket receive queue: 256 messages is plenty of backpressure and keeps a
        // script that never calls wsReceive from growing the worker's JS heap without bound.
        var socket = new WebSocket(UTF8ToString(url));
        var entry = {ws: socket, messages: [], state: 0, error: false};
        socket.onopen = function() { if (entry.ws === socket) entry.state = 1; };
        socket.onclose = function() { if (entry.ws === socket) entry.state = 2; };
        socket.onerror = function() { if (entry.ws === socket) entry.error = true; };
        socket.onmessage = function(event) {
            if (entry.ws !== socket || entry.messages.length >= 256)
                return;
            if (typeof event.data === 'string')
                entry.messages.push(event.data);
            else
                entry.messages.push('[binary ' + event.data.byteLength + ' bytes]');
        };
        for (var i = 0; i < list.length; i++) {
            if (!list[i]) {
                list[i] = entry;
                return i;
            }
        }
        list.push(entry);
        return list.length - 1;
    } catch (error) {
        return -1;
    }
});

EM_JS(int, gtasa_moon_ws_send, (int id, const char *text), {
    var list = Module['moonSockets'] || [];
    var entry = list[id];
    if (!entry || !entry.ws || entry.state !== 1)
        return 0;
    try {
        entry.ws.send(UTF8ToString(text));
        return 1;
    } catch (error) {
        return 0;
    }
});

EM_JS(int, gtasa_moon_ws_receive, (int id, char *out, int cap), {
    var list = Module['moonSockets'] || [];
    var entry = list[id];
    if (!entry || !entry.messages.length)
        return -1;
    var text = entry.messages.shift();
    if (lengthBytesUTF8(text) >= cap) {
        var lo = 0, hi = text.length;
        while (lo < hi) {
            var mid = (lo + hi + 1) >> 1;
            if (lengthBytesUTF8(text.substring(0, mid)) < cap)
                lo = mid;
            else
                hi = mid - 1;
        }
        text = text.substring(0, lo);
    }
    stringToUTF8(text, out, cap);
    return lengthBytesUTF8(text);
});

EM_JS(int, gtasa_moon_ws_state, (int id), {
    var list = Module['moonSockets'] || [];
    var entry = list[id];
    if (!entry)
        return 0;
    if (entry.error)
        return 3;
    return entry.state === 0 ? 1 : (entry.state === 1 ? 2 : 0);
});

EM_JS(void, gtasa_moon_ws_close, (int id), {
    var list = Module['moonSockets'] || [];
    var entry = list[id];
    if (!entry)
        return;
    var socket = entry.ws;
    entry.ws = null;
    entry.messages = [];
    entry.state = 2;
    if (socket) {
        socket.onopen = null;
        socket.onclose = null;
        socket.onerror = null;
        socket.onmessage = null;
        try { socket.close(); } catch (error) {}
    }
    list[id] = null;
});

int lua_wsConnect(lua_State *L)
{
    lua_pushinteger(L, gtasa_moon_ws_connect(luaL_checkstring(L, 1)));
    return 1;
}

int lua_wsSend(lua_State *L)
{
    lua_pushboolean(L, gtasa_moon_ws_send(luaL_checkint(L, 1), luaL_checkstring(L, 2)));
    return 1;
}

int lua_wsReceive(lua_State *L)
{
    const int length = gtasa_moon_ws_receive(luaL_checkint(L, 1), moonHttpBuffer, sizeof(moonHttpBuffer));
    if (length < 0) {
        lua_pushnil(L);
        return 1;
    }
    lua_pushlstring(L, moonHttpBuffer, (size_t)length);
    return 1;
}

int lua_wsState(lua_State *L)
{
    lua_pushinteger(L, gtasa_moon_ws_state(luaL_checkint(L, 1)));
    return 1;
}

int lua_wsClose(lua_State *L)
{
    gtasa_moon_ws_close(luaL_checkint(L, 1));
    return 0;
}

int lua_distanceBetweenCoords(lua_State *L)
{
    const float x1 = (float)luaL_checknumber(L, 1);
    const float y1 = (float)luaL_checknumber(L, 2);
    const float z1 = (float)luaL_checknumber(L, 3);
    const float x2 = (float)luaL_checknumber(L, 4);
    const float y2 = (float)luaL_checknumber(L, 5);
    const float z2 = (float)luaL_checknumber(L, 6);
    const float dx = x2 - x1, dy = y2 - y1, dz = z2 - z1;
    lua_pushnumber(L, sqrtf(dx * dx + dy * dy + dz * dz));
    return 1;
}

int lua_getHeadingFromCoords(lua_State *L)
{
    const float x1 = (float)luaL_checknumber(L, 1);
    const float y1 = (float)luaL_checknumber(L, 2);
    const float x2 = (float)luaL_checknumber(L, 3);
    const float y2 = (float)luaL_checknumber(L, 4);
    float heading = atan2f(x2 - x1, y2 - y1);
    if (heading < 0.0f)
        heading += 6.28318530717958647692f;
    lua_pushnumber(L, heading);
    return 1;
}

int lua_getCoordsFromHeading(lua_State *L)
{
    const float x = (float)luaL_checknumber(L, 1);
    const float y = (float)luaL_checknumber(L, 2);
    const float heading = (float)luaL_checknumber(L, 3);
    const float distance = (float)luaL_checknumber(L, 4);
    lua_pushnumber(L, x + sinf(heading) * distance);
    lua_pushnumber(L, y + cosf(heading) * distance);
    return 2;
}

int lua_vector3(lua_State *L)
{
    lua_newtable(L);
    lua_pushnumber(L, luaL_checknumber(L, 1));
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, luaL_optnumber(L, 2, 0.0));
    lua_setfield(L, -2, "y");
    lua_pushnumber(L, luaL_optnumber(L, 3, 0.0));
    lua_setfield(L, -2, "z");
    return 1;
}

int lua_vector2(lua_State *L)
{
    lua_newtable(L);
    lua_pushnumber(L, luaL_checknumber(L, 1));
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, luaL_checknumber(L, 2));
    lua_setfield(L, -2, "y");
    return 1;
}

int lua_worldToScreen(lua_State *L)
{
    RwV3d input;
    input.x = (float)luaL_checknumber(L, 1);
    input.y = (float)luaL_checknumber(L, 2);
    input.z = (float)luaL_checknumber(L, 3);
    RwV3d output;
    float scaleX = 0.0f, scaleY = 0.0f;
    const bool visible = CSprite::CalcScreenCoors(input, &output, &scaleX, &scaleY, true, true);
    // CalcScreenCoors already returns pixels on the game's screen (0,0 top left); the player at the camera's look
    // point comes out around the middle of the screen, not at the origin.
    lua_pushnumber(L, output.x);
    lua_pushnumber(L, output.y);
    lua_pushboolean(L, visible);
    return 3;
}

// Custom asset loading. DFF/TXD replace or extend an existing model slot; IFP files add animation blocks. Files are
// read from the mounted game file system (a mod imported into the browser is mounted there).
bool MoonLoadDffClump(const char *path, RpClump **out)
{
    *out = NULL;
    RwStream *stream = RwStreamOpen(rwSTREAMFILENAME, rwSTREAMREAD, path);
    if (!stream)
        return false;
    if (RwStreamFindChunk(stream, rwID_CLUMP, NULL, NULL))
        *out = RpClumpStreamRead(stream);
    RwStreamClose(stream, NULL);
    return *out != NULL;
}

int lua_getModelType(lua_State *L)
{
    CBaseModelInfo *info = CModelInfo::GetModelInfo(luaL_checkint(L, 1));
    lua_pushinteger(L, info ? info->GetModelType() : 0);
    return 1;
}

int lua_getModelRwType(lua_State *L)
{
    CBaseModelInfo *info = CModelInfo::GetModelInfo(luaL_checkint(L, 1));
    lua_pushinteger(L, info ? info->GetRwModelType() : 0);
    return 1;
}

int lua_loadDff(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const int modelId = luaL_checkint(L, 2);
    CBaseModelInfo *info = CModelInfo::GetModelInfo(modelId);
    if (!info) {
        lua_pushboolean(L, 0);
        return 1;
    }
    RpClump *clump = NULL;
    if (!MoonLoadDffClump(path, &clump)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (info->GetRwModelType() != rpCLUMP) {
        RpClumpDestroy(clump);
        lua_pushboolean(L, 0);
        return 1;
    }
    CClumpModelInfo *clumpInfo = (CClumpModelInfo *)info;
    // SetClump only overwrites the model's clump and adds texture/animation references. When a mod reloads a model
    // slot, destroy the previous clump and release the references added for it so repeated loads do not leak both
    // the old mesh and its streaming references.
    static bool moonDffPinned[0x10000];
    const bool validSlot = modelId >= 0 && modelId < 0x10000;
    const bool wasPinned = validSlot && moonDffPinned[modelId];
    RpClump *previousClump = clumpInfo->GetClump();
    clumpInfo->SetClump(clump);
    if (previousClump) {
        info->RemoveTexDictionaryRef();
        const int32 animFile = info->GetAnimFileIndex();
        if (animFile != -1)
            CAnimManager::RemoveAnimBlockRef(animFile);
        if (wasPinned)
            info->RemoveRef();
        RpClumpDestroy(previousClump);
    }
    info->AddRef();
    if (validSlot)
        moonDffPinned[modelId] = true;
    lua_pushboolean(L, 1);
    return 1;
}

bool MoonFileReadable(const char *path)
{
    FILE *file = fopen(path, "rb");
    if (!file)
        return false;
    fclose(file);
    return true;
}

int lua_loadTxd(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const char *name = luaL_checkstring(L, 2);
    // CTxdStore::LoadTxd retries RwStreamOpen forever when the file is missing; reject it here instead of wedging
    // the game's only thread. A slot that already holds a dictionary must be emptied first or LoadTxd overwrites
    // pTxd and leaks the old textures.
    if (!MoonFileReadable(path)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    int slot = CTxdStore::FindTxdSlot(name);
    if (slot < 0)
        slot = CTxdStore::AddTxdSlot(name);
    if (slot < 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (CTxdStore::GetTxd(slot) != NULL)
        CTxdStore::RemoveTxd(slot);
    if (!CTxdStore::LoadTxd(slot, path)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    CTxdStore::AddRef(slot);
    lua_pushinteger(L, slot);
    return 1;
}

int lua_setModelTxd(lua_State *L)
{
    const int modelId = luaL_checkint(L, 1);
    const char *name = luaL_checkstring(L, 2);
    CBaseModelInfo *info = CModelInfo::GetModelInfo(modelId);
    if (!info) {
        lua_pushboolean(L, 0);
        return 1;
    }
    info->SetTexDictionary(name);
    info->AddTexDictionaryRef();
    lua_pushboolean(L, 1);
    return 1;
}

int lua_loadTxdForModel(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    const int modelId = luaL_checkint(L, 2);
    CBaseModelInfo *info = CModelInfo::GetModelInfo(modelId);
    if (!info || !MoonFileReadable(path)) {
        lua_pushboolean(L, 0);
        return 1;
    }
    char name[48];
    static int txdCounter;
    static std::map<int, int> modelTxdSlots;
    snprintf(name, sizeof(name), "modtxd%d", ++txdCounter);
    const int slot = CTxdStore::AddTxdSlot(name);
    if (slot < 0) {
        lua_pushboolean(L, 0);
        return 1;
    }
    if (!CTxdStore::LoadTxd(slot, path)) {
        // LoadTxd leaves the freshly added slot empty on failure; remove it instead of leaking a pool entry.
        CTxdStore::RemoveTxdSlot(slot);
        lua_pushboolean(L, 0);
        return 1;
    }
    CTxdStore::AddRef(slot);
    info->SetTexDictionary(name);
    info->AddTexDictionaryRef();
    // Reloading the same model's TXD used to allocate a new slot every time and leave the previous dictionary and
    // slot alive forever. Drop the slot this port created for that model's previous load.
    std::map<int, int>::iterator previous = modelTxdSlots.find(modelId);
    if (previous != modelTxdSlots.end() && previous->second != slot)
        CTxdStore::RemoveTxdSlot(previous->second);
    modelTxdSlots[modelId] = slot;
    lua_pushboolean(L, 1);
    return 1;
}

int lua_loadIfp(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    FILE *file = fopen(path, "rb");
    if (!file) {
        lua_pushboolean(L, 0);
        return 1;
    }
    fclose(file);
    CAnimManager::LoadAnimFile(path);
    lua_pushboolean(L, 1);
    return 1;
}

int lua_playIfpAnimation(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    const char *name = luaL_checkstring(L, 3);
    if (!MoonValidPed(ped) || !ped->GetRwObject()) {
        lua_pushboolean(L, 0);
        return 1;
    }
    for (int i = 0; i < NUM_ANIM_BLOCKS; i++) {
        CAnimBlock *block = &CAnimManager::ms_aAnimBlocks[i];
        if (!block->m_loaded || !block->m_name[0])
            continue;
        CAnimBlendHierarchy *hierarchy = CAnimManager::GetAnimation(name, block);
        if (hierarchy) {
            CAnimManager::BlendAnimation((RpClump *)ped->GetRwObject(), hierarchy, 0, 1.0f);
            lua_pushboolean(L, 1);
            return 1;
        }
    }
    lua_pushboolean(L, 0);
    return 1;
}

int lua_createObject(lua_State *L)
{
    const int model = luaL_checkint(L, 1);
    const float x = (float)luaL_checknumber(L, 2);
    const float y = (float)luaL_checknumber(L, 3);
    const float z = (float)luaL_checknumber(L, 4);
    CObject *object = CObject::Create(model, false);
    if (!object) {
        lua_pushinteger(L, 0);
        return 1;
    }
    object->SetPosition(x, y, z);
    object->SetOrientation(0.0f, 0.0f, 0.0f);
    object->UpdateRwMatrix();
    object->UpdateRwFrame();
    CWorld::Add(object);
    lua_pushinteger(L, (lua_Integer)MoonHandleFor(object));
    return 1;
}

int lua_deleteObject(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    if (object) {
        CWorld::Remove(object);
        CWorld::RemoveReferencesToDeletedObject(object);
        delete object;
        MoonReleaseHandle(object);
    }
    return 0;
}

int lua_getObjectCoordinates(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    if (!object)
        return 0;
    const CVector position = object->GetPosition();
    lua_pushnumber(L, position.x);
    lua_pushnumber(L, position.y);
    lua_pushnumber(L, position.z);
    return 3;
}

int lua_setObjectCoordinates(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    if (object)
        object->SetPosition((float)luaL_checknumber(L, 2), (float)luaL_checknumber(L, 3),
                            (float)luaL_checknumber(L, 4));
    return 0;
}

int lua_getObjectModel(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    lua_pushinteger(L, object ? object->m_nModelIndex : 0);
    return 1;
}

int lua_getObjectHealth(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    lua_pushnumber(L, object ? object->m_fHealth : 0.0f);
    return 1;
}

int lua_setObjectHealth(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    if (object)
        object->m_fHealth = (float)luaL_checknumber(L, 2);
    return 0;
}

int lua_setObjectRotation(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    if (object)
        object->SetHeading((float)luaL_checknumber(L, 2));
    return 0;
}

int lua_getObjectRotation(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    lua_pushnumber(L, object ? object->GetHeading() : 0.0f);
    return 1;
}

int lua_setObjectVisible(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    if (object)
        object->m_nFlags.bIsVisible = lua_toboolean(L, 2) != 0;
    return 0;
}

int lua_setObjectCollision(lua_State *L)
{
    CObject *object = MoonObjectArg(L, 1);
    if (object)
        object->SetUsesCollision(lua_toboolean(L, 2) != 0);
    return 0;
}

int lua_setCharModel(lua_State *L)
{
    CPed *ped = MoonPedArg(L, 1);
    if (MoonValidPed(ped))
        ped->SetModelIndex(luaL_checkint(L, 2));
    return 0;
}

int lua_getVehicleType(lua_State *L)
{
    CVehicle *vehicle = MoonVehicleArg(L, 1);
    lua_pushinteger(L, vehicle ? vehicle->GetVehicleType() : VEHICLE_TYPE_NONE);
    return 1;
}

int lua_isCharInAnyTrain(lua_State *L)
{
    lua_pushboolean(L, MoonCharInVehicleType(MoonPedArg(L, 1), VEHICLE_TYPE_TRAIN, -1));
    return 1;
}

bool MoonGameGlobalOffset(int index, size_t &offset)
{
    if (index < 0 || sizeof(CTheScripts::ScriptSpace) < 4)
        return false;
    // 64-bit-safe bound: index * 4 in 32-bit size_t wraps for large positive ints and would pass a naive check.
    const uint64_t byteOffset = (uint64_t)(uint32_t)index * 4u;
    if (byteOffset + 4u > (uint64_t)sizeof(CTheScripts::ScriptSpace))
        return false;
    offset = (size_t)byteOffset;
    return true;
}

int lua_getGameGlobal(lua_State *L)
{
    size_t offset = 0;
    if (!MoonGameGlobalOffset(luaL_checkint(L, 1), offset)) {
        lua_pushinteger(L, 0);
        return 1;
    }
    lua_pushinteger(L, *(Int32 *)&CTheScripts::ScriptSpace[offset]);
    return 1;
}

int lua_setGameGlobal(lua_State *L)
{
    size_t offset = 0;
    if (!MoonGameGlobalOffset(luaL_checkint(L, 1), offset))
        return 0;
    *(Int32 *)&CTheScripts::ScriptSpace[offset] = (Int32)luaL_checknumber(L, 2);
    return 0;
}

int lua_getGameGlobalFloat(lua_State *L)
{
    size_t offset = 0;
    if (!MoonGameGlobalOffset(luaL_checkint(L, 1), offset)) {
        lua_pushnumber(L, 0);
        return 1;
    }
    lua_pushnumber(L, *(float *)&CTheScripts::ScriptSpace[offset]);
    return 1;
}

int lua_setGameGlobalFloat(lua_State *L)
{
    size_t offset = 0;
    if (!MoonGameGlobalOffset(luaL_checkint(L, 1), offset))
        return 0;
    *(float *)&CTheScripts::ScriptSpace[offset] = (float)luaL_checknumber(L, 2);
    return 0;
}

int lua_memory_read(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1);
    const size_t size = (size_t)luaL_checkinteger(L, 2);
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)address, (uint32_t)size, &ok);
    if (!ok || (size != 1 && size != 2 && size != 4 && size != 8)) {
        lua_pushnil(L);
        return 1;
    }
    Int64 value = 0;
    switch (size) {
    case 1: value = (Int8)raw; break;
    case 2: value = (Int16)raw; break;
    case 4: value = (Int32)raw; break;
    case 8: value = (Int64)raw; break;
    }
    lua_pushnumber(L, (lua_Number)value);
    return 1;
}

int lua_memory_write(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1);
    const lua_Number number = luaL_checknumber(L, 2);
    const size_t size = (size_t)luaL_checkinteger(L, 3);
    WaMapperWrite((uint32_t)address, (uint32_t)size, (UInt64)number);
    return 0;
}

int lua_memory_getint8(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 1, &ok);
    lua_pushnumber(L, ok ? (lua_Number)(Int8)raw : 0);
    return 1;
}

int lua_memory_getint16(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 2, &ok);
    lua_pushnumber(L, ok ? (lua_Number)(Int16)raw : 0);
    return 1;
}

int lua_memory_getint32(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 4, &ok);
    lua_pushnumber(L, ok ? (lua_Number)(Int32)raw : 0);
    return 1;
}

int lua_memory_getint64(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 8, &ok);
    lua_pushnumber(L, ok ? (lua_Number)(Int64)raw : 0);
    return 1;
}

int lua_memory_getuint8(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 1, &ok);
    lua_pushnumber(L, ok ? (lua_Number)(UInt8)raw : 0);
    return 1;
}

int lua_memory_getuint16(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 2, &ok);
    lua_pushnumber(L, ok ? (lua_Number)(UInt16)raw : 0);
    return 1;
}

int lua_memory_getuint32(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 4, &ok);
    lua_pushnumber(L, ok ? (lua_Number)(UInt32)raw : 0);
    return 1;
}

int lua_memory_getuint64(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 8, &ok);
    lua_pushnumber(L, ok ? (lua_Number)raw : 0);
    return 1;
}

int lua_memory_getfloat(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 4, &ok);
    float v = 0.0f;
    if (ok)
        memcpy(&v, &raw, 4);
    lua_pushnumber(L, (lua_Number)v);
    return 1;
}

int lua_memory_getdouble(lua_State *L)
{
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)MoonAddressArg(L, 1), 8, &ok);
    double v = 0.0;
    if (ok)
        memcpy(&v, &raw, 8);
    lua_pushnumber(L, (lua_Number)v);
    return 1;
}

int lua_memory_setint8(lua_State *L)
{
    WaMapperWrite((uint32_t)MoonAddressArg(L, 1), 1, (UInt64)(Int8)luaL_checknumber(L, 2));
    return 0;
}

int lua_memory_setint16(lua_State *L)
{
    WaMapperWrite((uint32_t)MoonAddressArg(L, 1), 2, (UInt64)(Int16)luaL_checknumber(L, 2));
    return 0;
}

int lua_memory_setint32(lua_State *L)
{
    WaMapperWrite((uint32_t)MoonAddressArg(L, 1), 4, (UInt64)(Int32)luaL_checknumber(L, 2));
    return 0;
}

int lua_memory_setint64(lua_State *L)
{
    WaMapperWrite((uint32_t)MoonAddressArg(L, 1), 8, (UInt64)(Int64)luaL_checknumber(L, 2));
    return 0;
}

int lua_memory_setuint8(lua_State *L) { return lua_memory_setint8(L); }
int lua_memory_setuint16(lua_State *L) { return lua_memory_setint16(L); }
int lua_memory_setuint32(lua_State *L) { return lua_memory_setint32(L); }
int lua_memory_setuint64(lua_State *L) { return lua_memory_setint64(L); }

int lua_memory_setfloat(lua_State *L)
{
    float v = (float)luaL_checknumber(L, 2);
    UInt64 raw = 0;
    memcpy(&raw, &v, 4);
    WaMapperWrite((uint32_t)MoonAddressArg(L, 1), 4, raw);
    return 0;
}

int lua_memory_setdouble(lua_State *L)
{
    double v = (double)luaL_checknumber(L, 2);
    UInt64 raw = 0;
    memcpy(&raw, &v, 8);
    WaMapperWrite((uint32_t)MoonAddressArg(L, 1), 8, raw);
    return 0;
}

int lua_memory_tostring(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1);
    size_t size = (size_t)luaL_optinteger(L, 2, 0);
    // Bound the length passed to the mapper and lua_pushlstring: a wrapped/oversized Lua number could otherwise ask
    // for a multi-gigabyte read from a small resolved region.
    if (size > 65536)
        size = 65536;
    size_t probe = size ? size : 4096;
    UInt8 *p = MoonResolveAddress(address, probe);
    while (!p && probe > 1) {
        probe /= 2;
        p = MoonResolveAddress(address, probe);
    }
    if (!p) {
        lua_pushstring(L, "");
        return 1;
    }
    if (!size)
        size = strnlen((const char *)p, probe);
    else if (size > probe)
        size = probe;  // the mapper only guaranteed `probe` bytes after the halving fallback
    lua_pushlstring(L, (const char *)p, size);
    return 1;
}

int lua_memory_tohex(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1);
    size_t size = (size_t)luaL_checkinteger(L, 2);
    if (size > 4096)
        size = 4096;
    UInt8 *p = MoonResolveAddress(address, size);
    if (!p) {
        lua_pushstring(L, "");
        return 1;
    }
    static const char digits[] = "0123456789ABCDEF";
    char text[8193];
    for (size_t i = 0; i < size; i++) {
        text[i * 2] = digits[p[i] >> 4];
        text[i * 2 + 1] = digits[p[i] & 15];
    }
    text[size * 2] = 0;
    lua_pushstring(L, text);
    return 1;
}

int lua_memory_hex2bin(lua_State *L)
{
    const char *hex = luaL_checkstring(L, 1);
    const size_t length = strlen(hex) / 2;
    if (lua_gettop(L) >= 3) {
        const uintptr_t address = MoonAddressArg(L, 2);
        size_t size = (size_t)luaL_checkinteger(L, 3);
        if (size > length)
            size = length;
        UInt8 *p = MoonResolveAddress(address, size);
        if (!p)
            return 0;
        for (size_t i = 0; i < size; i++) {
            char pair[3] = {hex[i * 2], hex[i * 2 + 1], 0};
            p[i] = (UInt8)strtoul(pair, NULL, 16);
        }
        return 0;
    }
    char *out = (char *)malloc(length ? length : 1);
    if (!out) {
        lua_pushstring(L, "");
        return 1;
    }
    for (size_t i = 0; i < length; i++) {
        char pair[3] = {hex[i * 2], hex[i * 2 + 1], 0};
        out[i] = (char)strtoul(pair, NULL, 16);
    }
    lua_pushlstring(L, out, length);
    free(out);
    return 1;
}

int lua_memory_copy(lua_State *L)
{
    const uintptr_t dest = MoonAddressArg(L, 1);
    const uintptr_t src = MoonAddressArg(L, 2);
    const size_t size = (size_t)luaL_checkinteger(L, 3);
    for (size_t i = 0; i < size; i++) {
        int ok = 0;
        UInt64 value = WaMapperRead((uint32_t)(src + i), 1, &ok);
        if (ok)
            WaMapperWrite((uint32_t)(dest + i), 1, value);
    }
    return 0;
}

int lua_memory_compare(lua_State *L)
{
    const uintptr_t a = MoonAddressArg(L, 1);
    const uintptr_t b = MoonAddressArg(L, 2);
    const size_t size = (size_t)luaL_checkinteger(L, 3);
    for (size_t i = 0; i < size; i++) {
        int oka = 0, okb = 0;
        const UInt64 va = WaMapperRead((uint32_t)(a + i), 1, &oka);
        const UInt64 vb = WaMapperRead((uint32_t)(b + i), 1, &okb);
        if (!oka || !okb || va != vb) {
            lua_pushboolean(L, 0);
            return 1;
        }
    }
    lua_pushboolean(L, 1);
    return 1;
}

int lua_memory_fill(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1);
    const int value = luaL_checkint(L, 2);
    const size_t size = (size_t)luaL_checkinteger(L, 3);
    for (size_t i = 0; i < size; i++)
        WaMapperWrite((uint32_t)(address + i), 1, (UInt64)(UInt8)value);
    return 0;
}

int lua_memory_strptr(lua_State *L)
{
    size_t length = 0;
    const char *text = luaL_checklstring(L, 1, &length);
    WaMapperRegisterWasmPointer((uint32_t)(uintptr_t)text, (uint32_t)length + 1);
    lua_pushnumber(L, (lua_Number)(uintptr_t)text);
    return 1;
}

int lua_memory_unprotect(lua_State *L)
{
    (void)L;
    lua_pushnumber(L, 0);
    return 1;
}

int lua_memory_protect(lua_State *L)
{
    (void)L;
    lua_pushnumber(L, 0);
    return 1;
}

int lua_memory_getstruct(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1) + (uintptr_t)luaL_checkinteger(L, 2);
    const size_t size = (size_t)luaL_optinteger(L, 3, 4);
    int ok = 0;
    UInt64 value = 0;
    if (size == 1 || size == 2 || size == 4 || size == 8)
        value = WaMapperRead((uint32_t)address, (uint32_t)size, &ok);
    lua_pushnumber(L, ok ? (lua_Number)(UInt32)value : 0);
    return 1;
}

int lua_memory_setstruct(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1) + (uintptr_t)luaL_checkinteger(L, 2);
    const size_t size = (size_t)luaL_optinteger(L, 3, 4);
    const UInt32 value = (UInt32)luaL_checknumber(L, 4);
    if (size == 1 || size == 2 || size == 4 || size == 8)
        WaMapperWrite((uint32_t)address, (uint32_t)size, (UInt64)value);
    return 0;
}

int lua_memory_getstructfloat(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1) + (uintptr_t)luaL_checkinteger(L, 2);
    int ok = 0;
    const UInt64 raw = WaMapperRead((uint32_t)address, 4, &ok);
    float value = 0.0f;
    if (ok)
        memcpy(&value, &raw, 4);
    lua_pushnumber(L, (lua_Number)value);
    return 1;
}

int lua_memory_setstructfloat(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1) + (uintptr_t)luaL_checkinteger(L, 2);
    const float value = (float)luaL_checknumber(L, 3);
    UInt64 raw = 0;
    memcpy(&raw, &value, 4);
    WaMapperWrite((uint32_t)address, 4, raw);
    return 0;
}

int lua_readMemory(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1);
    const size_t size = (size_t)luaL_checkinteger(L, 2);
    // Optional MoonLoader virtual-protect argument (Lua index 3) is accepted and ignored; wasm memory is writable.
    int ok = 0;
    const UInt64 value = WaMapperRead((uint32_t)address, (uint32_t)size, &ok);
    if (!ok) {
        lua_pushnumber(L, 0);
        return 1;
    }
    lua_pushnumber(L, (lua_Number)(Int64)value);
    return 1;
}

int lua_writeMemory(lua_State *L)
{
    const uintptr_t address = MoonAddressArg(L, 1);
    const size_t size = (size_t)luaL_checkinteger(L, 2);
    const UInt64 value = (UInt64)luaL_checknumber(L, 3);
    // Optional virtual-protect argument is accepted and ignored.
    WaMapperWrite((uint32_t)address, (uint32_t)size, value);
    return 0;
}

int lua_streamerPrefetch(lua_State *L)
{
    const char *path = luaL_checkstring(L, 1);
    static int nextSlot;
    const int slot = nextSlot++ & 255;
    if (!gtasa_streamer_prefetch(path, slot)) {
        lua_pushinteger(L, -1);
        return 1;
    }
    lua_pushinteger(L, slot);
    return 1;
}

int lua_streamerStatus(lua_State *L)
{
    const int slot = luaL_checkint(L, 1);
    if (slot < 0) {
        lua_pushinteger(L, 1);
        return 1;
    }
    lua_pushinteger(L, gtasa_streamer_status(slot));
    return 1;
}

int lua_setShaderUniform(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    const float value = (float)luaL_checknumber(L, 2);
    lua_pushboolean(L, WaMapperSetShaderUniform(name, value) ? 1 : 0);
    return 1;
}

int lua_dumpMapperMisses(lua_State *L)
{
    (void)L;
    WaMapperDumpMisses();
    return 0;
}

int lua_getMapperMisses(lua_State *L)
{
    (void)L;
    lua_pushstring(L, WaMapperGetMissReport());
    return 1;
}

static const luaL_Reg moon_memory_lib[] = {
    {"read", lua_memory_read},
    {"write", lua_memory_write},
    {"getint8", lua_memory_getint8},
    {"getint16", lua_memory_getint16},
    {"getint32", lua_memory_getint32},
    {"getint64", lua_memory_getint64},
    {"getuint8", lua_memory_getuint8},
    {"getuint16", lua_memory_getuint16},
    {"getuint32", lua_memory_getuint32},
    {"getuint64", lua_memory_getuint64},
    {"getfloat", lua_memory_getfloat},
    {"getdouble", lua_memory_getdouble},
    {"setint8", lua_memory_setint8},
    {"setint16", lua_memory_setint16},
    {"setint32", lua_memory_setint32},
    {"setint64", lua_memory_setint64},
    {"setuint8", lua_memory_setuint8},
    {"setuint16", lua_memory_setuint16},
    {"setuint32", lua_memory_setuint32},
    {"setuint64", lua_memory_setuint64},
    {"setfloat", lua_memory_setfloat},
    {"setdouble", lua_memory_setdouble},
    {"tostring", lua_memory_tostring},
    {"tohex", lua_memory_tohex},
    {"hex2bin", lua_memory_hex2bin},
    {"copy", lua_memory_copy},
    {"compare", lua_memory_compare},
    {"fill", lua_memory_fill},
    {"strptr", lua_memory_strptr},
    {"unprotect", lua_memory_unprotect},
    {"protect", lua_memory_protect},
    {NULL, NULL},
};

void MoonSetPlayerGlobals(lua_State *L)
{
    const lua_Integer ped = (lua_Integer)MoonHandleFor(FindPlayerPed());
    lua_pushinteger(L, ped);
    lua_setglobal(L, "playerPed");
    lua_pushinteger(L, ped);
    lua_setglobal(L, "PLAYER_PED");
    lua_pushinteger(L, 0);
    lua_setglobal(L, "playerHandle");
    lua_pushinteger(L, 0);
    lua_setglobal(L, "PLAYER_HANDLE");
}

void MoonRegisterApi(lua_State *L, MoonScript *script)
{
    lua_pushlightuserdata(L, &moonMetaKey);
    lua_pushlightuserdata(L, script);
    lua_rawset(L, LUA_REGISTRYINDEX);

    lua_register(L, "wait", lua_wait);
    lua_register(L, "print", lua_print);
    lua_register(L, "script_name", lua_script_name);
    lua_register(L, "script_author", lua_script_author);
    lua_register(L, "script_authors", lua_script_authors);
    lua_register(L, "script_version", lua_script_version);
    lua_register(L, "script_description", lua_script_description);
    lua_register(L, "script_moonloader", lua_script_moonloader);
    lua_register(L, "script_properties", lua_script_properties);
    lua_register(L, "script_url", lua_script_url);
    lua_register(L, "isKeyDown", lua_isKeyDown);
    lua_register(L, "isKeyJustPressed", lua_isKeyJustPressed);
    lua_register(L, "wasKeyPressed", lua_wasKeyPressed);
    lua_register(L, "wasKeyReleased", lua_wasKeyReleased);
    lua_register(L, "getGameTimer", lua_getGameTimer);
    lua_register(L, "gameClock", lua_gameClock);
    lua_register(L, "localClock", lua_localClock);
    lua_register(L, "getTimeOfDay", lua_getTimeOfDay);
    lua_register(L, "setTimeOfDay", lua_setTimeOfDay);
    lua_register(L, "getCharCoordinates", lua_getCharCoordinates);
    lua_register(L, "setCharCoordinates", lua_setCharCoordinates);
    lua_register(L, "getCharHeading", lua_getCharHeading);
    lua_register(L, "setCharHeading", lua_setCharHeading);
    lua_register(L, "getCharHealth", lua_getCharHealth);
    lua_register(L, "setCharHealth", lua_setCharHealth);
    lua_register(L, "getPlayerChar", lua_getPlayerChar);
    lua_register(L, "getPlayerMoney", lua_getPlayerMoney);
    lua_register(L, "givePlayerMoney", lua_givePlayerMoney);
    lua_register(L, "printStringNow", lua_printStringNow);
    lua_register(L, "printHelpString", lua_printHelpString);
    lua_register(L, "requestModel", lua_requestModel);
    lua_register(L, "hasModelLoaded", lua_hasModelLoaded);
    lua_register(L, "loadAllModelsNow", lua_loadAllModelsNow);
    lua_register(L, "markModelAsNoLongerNeeded", lua_markModelAsNoLongerNeeded);
    lua_register(L, "createCar", lua_createCar);
    lua_register(L, "deleteCar", lua_deleteCar);
    lua_register(L, "getCarCoordinates", lua_getCarCoordinates);
    lua_register(L, "setCarCoordinates", lua_setCarCoordinates);
    lua_register(L, "storeCarCharIsIn", lua_storeCarCharIsIn);
    lua_register(L, "isCharInAnyCar", lua_isCharInAnyCar);
    lua_register(L, "isCharOnFoot", lua_isCharOnFoot);
    lua_register(L, "getCharModel", lua_getCharModel);
    lua_register(L, "getCarModel", lua_getCarModel);
    lua_register(L, "doesVehicleExist", lua_doesVehicleExist);
    lua_register(L, "isGameWindowForeground", lua_isGameWindowForeground);
    lua_register(L, "getCharPointer", lua_getCharPointer);
    lua_register(L, "getCarPointer", lua_getCarPointer);
    lua_register(L, "getObjectPointer", lua_getObjectPointer);
    lua_register(L, "getCharPointerHandle", lua_getCharPointerHandle);
    lua_register(L, "getCarPointerHandle", lua_getCarPointerHandle);
    lua_register(L, "getObjectPointerHandle", lua_getObjectPointerHandle);
    lua_register(L, "getClosestCarNode", lua_getClosestCarNode);
    lua_register(L, "getClosestCharNode", lua_getClosestCharNode);
    lua_register(L, "getClosestCarNodeWithHeading", lua_getClosestCarNodeWithHeading);
    lua_register(L, "getNthClosestCarNode", lua_getNthClosestCarNode);
    lua_register(L, "getNthClosestCarNodeWithHeading", lua_getNthClosestCarNodeWithHeading);
    lua_register(L, "loadPathNodes", lua_loadPathNodes);
    lua_register(L, "findPath", lua_findPath);
    lua_register(L, "getRadarRect", lua_getRadarRect);
    lua_register(L, "worldToRadarScreen", lua_worldToRadarScreen);
    lua_register(L, "getTargetBlipCoordinates", lua_getTargetBlipCoordinates);
    lua_register(L, "setTargetBlipCoordinates", lua_setTargetBlipCoordinates);
    lua_register(L, "placeWaypoint", lua_setTargetBlipCoordinates);
    lua_register(L, "removeWaypoint", lua_removeWaypoint);
    lua_register(L, "setMapRoute", lua_setMapRoute);
    lua_register(L, "clearMapRoute", lua_clearMapRoute);
    lua_register(L, "getAllPeds", lua_getAllPeds);
    lua_register(L, "getAllChars", lua_getAllPeds);
    lua_register(L, "getAllVehicles", lua_getAllVehicles);
    lua_register(L, "getAllCars", lua_getAllVehicles);
    lua_register(L, "getAllObjects", lua_getAllObjects);
    lua_register(L, "getPedPoolSize", lua_getPedPoolSize);
    lua_register(L, "getVehiclePoolSize", lua_getVehiclePoolSize);
    lua_register(L, "getObjectPoolSize", lua_getObjectPoolSize);
    lua_register(L, "isCharValid", lua_isCharValid);
    lua_register(L, "isCarValid", lua_isCarValid);
    lua_register(L, "isObjectValid", lua_isObjectValid);
    lua_register(L, "getEntityType", lua_getEntityType);
    lua_register(L, "getCharArmour", lua_getCharArmour);
    lua_register(L, "setCharArmour", lua_setCharArmour);
    lua_register(L, "getCharMaxHealth", lua_getCharMaxHealth);
    lua_register(L, "setCharMaxHealth", lua_setCharMaxHealth);
    lua_register(L, "getCharWeapon", lua_getCharWeapon);
    lua_register(L, "getCharAmmo", lua_getCharAmmo);
    lua_register(L, "giveWeaponToChar", lua_giveWeaponToChar);
    lua_register(L, "setCurrentCharWeapon", lua_setCurrentCharWeapon);
    lua_register(L, "isCharDead", lua_isCharDead);
    lua_register(L, "getCharSpeed", lua_getCharSpeed);
    lua_register(L, "getCharVelocity", lua_getCharVelocity);
    lua_register(L, "setCharVelocity", lua_setCharVelocity);
    lua_register(L, "getCharBonePosition", lua_getCharBonePosition);
    lua_register(L, "setCharVisible", lua_setCharVisible);
    lua_register(L, "setCharCollision", lua_setCharCollision);
    lua_register(L, "isCharInAnyBoat", lua_isCharInAnyBoat);
    lua_register(L, "isCharInAnyHeli", lua_isCharInAnyHeli);
    lua_register(L, "isCharInAnyPlane", lua_isCharInAnyPlane);
    lua_register(L, "isCharInAnyBike", lua_isCharInAnyBike);
    lua_register(L, "getCharCar", lua_getCharCar);
    lua_register(L, "getCarHealth", lua_getCarHealth);
    lua_register(L, "setCarHealth", lua_setCarHealth);
    lua_register(L, "fixCar", lua_fixCar);
    lua_register(L, "explodeCar", lua_explodeCar);
    lua_register(L, "getCarSpeed", lua_getCarSpeed);
    lua_register(L, "getCarVelocity", lua_getCarVelocity);
    lua_register(L, "setCarVelocity", lua_setCarVelocity);
    lua_register(L, "getCarHeading", lua_getCarHeading);
    lua_register(L, "setCarHeading", lua_setCarHeading);
    lua_register(L, "getCarColours", lua_getCarColours);
    lua_register(L, "setCarColours", lua_setCarColours);
    lua_register(L, "isCarEngineOn", lua_isCarEngineOn);
    lua_register(L, "setCarEngineOn", lua_setCarEngineOn);
    lua_register(L, "getCarOccupants", lua_getCarOccupants);
    lua_register(L, "getCarTrailer", lua_getCarTrailer);
    lua_register(L, "attachTrailerToCar", lua_attachTrailerToCar);
    lua_register(L, "detachTrailerFromCar", lua_detachTrailerFromCar);
    lua_register(L, "isCarUpsideDown", lua_isCarUpsideDown);
    lua_register(L, "isCarOnAllWheels", lua_isCarOnAllWheels);
    lua_register(L, "setCarVisible", lua_setCarVisible);
    lua_register(L, "setCarCollision", lua_setCarCollision);
    lua_register(L, "getPlayerHealth", lua_getPlayerHealth);
    lua_register(L, "setPlayerHealth", lua_setPlayerHealth);
    lua_register(L, "getPlayerArmour", lua_getPlayerArmour);
    lua_register(L, "setPlayerArmour", lua_setPlayerArmour);
    lua_register(L, "getPlayerModel", lua_getPlayerModel);
    lua_register(L, "getPlayerWantedLevel", lua_getPlayerWantedLevel);
    lua_register(L, "setPlayerWantedLevel", lua_setPlayerWantedLevel);
    lua_register(L, "clearWantedLevel", lua_clearWantedLevel);
    lua_register(L, "getWeather", lua_getWeather);
    lua_register(L, "setWeather", lua_setWeather);
    lua_register(L, "forceWeather", lua_forceWeather);
    lua_register(L, "releaseWeather", lua_releaseWeather);
    lua_register(L, "getGameSpeed", lua_getGameSpeed);
    lua_register(L, "setGameSpeed", lua_setGameSpeed);
    lua_register(L, "getGroundZFor3dCoord", lua_getGroundZFor3dCoord);
    lua_register(L, "getCameraPosition", lua_getCameraPosition);
    lua_register(L, "getCameraFov", lua_getCameraFov);
    lua_register(L, "setCameraBehindPlayer", lua_setCameraBehindPlayer);
    lua_register(L, "restoreCameraJumpcut", lua_restoreCameraJumpcut);
    lua_register(L, "setCameraFade", lua_setCameraFade);
    lua_register(L, "shakeCamera", lua_shakeCamera);
    lua_register(L, "addBlipForCoord", lua_addBlipForCoord);
    lua_register(L, "addBlipForChar", lua_addBlipForChar);
    lua_register(L, "addBlipForCar", lua_addBlipForCar);
    lua_register(L, "addBlipForObject", lua_addBlipForObject);
    lua_register(L, "removeBlip", lua_removeBlip);
    lua_register(L, "changeBlipColour", lua_changeBlipColour);
    lua_register(L, "changeBlipScale", lua_changeBlipScale);
    lua_register(L, "setBlipSprite", lua_setBlipSprite);
    lua_register(L, "setBlipDisplay", lua_setBlipDisplay);
    lua_register(L, "changeBlipDisplay", lua_setBlipDisplay);
    lua_register(L, "setCoordBlipAppearance", lua_setCoordBlipAppearance);
    lua_register(L, "setBlipCoordinates", lua_setBlipCoordinates);
    lua_register(L, "fileExists", lua_fileExists);
    lua_register(L, "readFile", lua_readFile);
    lua_register(L, "writeFile", lua_writeFile);
    lua_register(L, "runOpcode", lua_runOpcode);
    lua_register(L, "playAudioStream", lua_playAudioStream);
    lua_register(L, "stopAudioStream", lua_stopAudioStream);
    lua_register(L, "setAudioStreamVolume", lua_setAudioStreamVolume);
    lua_register(L, "setAudioStreamPos", lua_setAudioStreamPos);
    lua_register(L, "setAudioListenerPos", lua_setAudioListenerPos);
    lua_register(L, "playFrontendSound", lua_playFrontendSound);
    lua_register(L, "printBig", lua_printBig);
    lua_register(L, "httpRequest", lua_httpRequest);
    lua_register(L, "httpGet", lua_httpGet);
    lua_register(L, "httpPost", lua_httpPost);
    lua_register(L, "wsConnect", lua_wsConnect);
    lua_register(L, "wsSend", lua_wsSend);
    lua_register(L, "wsReceive", lua_wsReceive);
    lua_register(L, "wsState", lua_wsState);
    lua_register(L, "wsClose", lua_wsClose);
    lua_register(L, "distanceBetweenCoords", lua_distanceBetweenCoords);
    lua_register(L, "getDistanceBetweenCoords", lua_distanceBetweenCoords);
    lua_register(L, "getHeadingFromCoords", lua_getHeadingFromCoords);
    lua_register(L, "getCoordsFromHeading", lua_getCoordsFromHeading);
    lua_register(L, "vector3", lua_vector3);
    lua_register(L, "vector2", lua_vector2);
    lua_register(L, "worldToScreen", lua_worldToScreen);
    lua_register(L, "getModelType", lua_getModelType);
    lua_register(L, "getModelRwType", lua_getModelRwType);
    lua_register(L, "loadDff", lua_loadDff);
    lua_register(L, "loadTxd", lua_loadTxd);
    lua_register(L, "setModelTxd", lua_setModelTxd);
    lua_register(L, "loadTxdForModel", lua_loadTxdForModel);
    lua_register(L, "loadIfp", lua_loadIfp);
    lua_register(L, "playIfpAnimation", lua_playIfpAnimation);
    lua_register(L, "createObject", lua_createObject);
    lua_register(L, "deleteObject", lua_deleteObject);
    lua_register(L, "getObjectCoordinates", lua_getObjectCoordinates);
    lua_register(L, "setObjectCoordinates", lua_setObjectCoordinates);
    lua_register(L, "getObjectModel", lua_getObjectModel);
    lua_register(L, "getObjectHealth", lua_getObjectHealth);
    lua_register(L, "setObjectHealth", lua_setObjectHealth);
    lua_register(L, "getObjectRotation", lua_getObjectRotation);
    lua_register(L, "setObjectRotation", lua_setObjectRotation);
    lua_register(L, "setObjectVisible", lua_setObjectVisible);
    lua_register(L, "setObjectCollision", lua_setObjectCollision);
    lua_register(L, "setCharModel", lua_setCharModel);
    lua_register(L, "getVehicleType", lua_getVehicleType);
    lua_register(L, "isCharInAnyTrain", lua_isCharInAnyTrain);
    lua_register(L, "getGameGlobal", lua_getGameGlobal);
    lua_register(L, "setGameGlobal", lua_setGameGlobal);
    lua_register(L, "getGameGlobalFloat", lua_getGameGlobalFloat);
    lua_register(L, "setGameGlobalFloat", lua_setGameGlobalFloat);
    lua_register(L, "readMemory", lua_readMemory);
    lua_register(L, "writeMemory", lua_writeMemory);
    lua_register(L, "setShaderUniform", lua_setShaderUniform);
    lua_register(L, "streamerPrefetch", lua_streamerPrefetch);
    lua_register(L, "streamerStatus", lua_streamerStatus);
    lua_register(L, "dumpMapperMisses", lua_dumpMapperMisses);
    lua_register(L, "getMapperMisses", lua_getMapperMisses);
    lua_register(L, "getStructElement", lua_memory_getstruct);
    lua_register(L, "setStructElement", lua_memory_setstruct);
    lua_register(L, "getStructFloatElement", lua_memory_getstructfloat);
    lua_register(L, "setStructFloatElement", lua_memory_setstructfloat);
    lua_register(L, "thisScript", lua_thisScript);
    lua_register(L, "getWorkingDirectory", lua_getWorkingDirectory);
    lua_register(L, "getGameDirectory", lua_getGameDirectory);
    lua_register(L, "getScreenResolution", lua_getScreenResolution);
    lua_register(L, "isSampLoaded", lua_isSampLoaded);
    lua_register(L, "isSampfuncsLoaded", lua_isSampfuncsLoaded);
    lua_register(L, "isSampAvailable", lua_isSampAvailable);
    lua_register(L, "isCleoLoaded", lua_isCleoLoaded);
    lua_register(L, "isOpcodesAvailable", lua_isOpcodesAvailable);
    lua_register(L, "isGameVersionOriginal", lua_isGameVersionOriginal);
    lua_register(L, "getMoonloaderVersion", lua_getMoonloaderVersion);
    lua_register(L, "getGameVersion", lua_getGameVersion);
    lua_register(L, "addEventHandler", lua_addEventHandler);
    lua_register(L, "removeEventHandler", lua_removeEventHandler);
    static const luaL_Reg moon_thread_lib[] = {
        {"create", lua_thread_create},
        {NULL, NULL},
    };
    luaL_register(L, "lua_thread", moon_thread_lib);
    luaL_register(L, "memory", moon_memory_lib);
    luaL_register(L, "bit", moonBitLibrary);
    MoonSetPackageLoaded(L, "bit", "bit");
    MoonSetPackageLoaded(L, "memory", "memory");
    MoonImGuiRegister(L);

    MoonSetPlayerGlobals(L);
    if (luaL_dostring(L, "package.path = '/game/moonloader/?.lua;/game/moonloader/?/init.lua;"
                         "/game/moonloader/lib/?.lua;' .. package.path") != 0)
        lua_pop(L, 1);
}

// A script that runs a long loop without wait() would block the game's only thread. Lua's count hook turns that into a
// normal script error instead of a frozen page.
void MoonInstructionHook(lua_State *L, lua_Debug *debug)
{
    (void)debug;
    luaL_error(L, "script ran too long without wait()");
}

void MoonLoadScripts()
{
    const int count = gtasa_moon_script_count();
    if (count > 0)
        fprintf(stderr, "moon: %d script(s) found\n", count);
    for (int i = 0; i < count && moonScriptCount < MAX_MOON_SCRIPTS; i++) {
        UInt8 *data = (UInt8 *)malloc(MAX_MOON_BYTES);
        if (!data)
            break;
        char file[256];
        const int size = gtasa_moon_read_script(i, file, sizeof(file), data, MAX_MOON_BYTES);
        if (size <= 0) {
            free(data);
            fprintf(stderr, "moon: cannot read script %d (%d)\n", i, size);
            continue;
        }
        MoonScript &script = moonScripts[moonScriptCount];
        memset(&script, 0, sizeof(script));
        strncpy(script.file, file, sizeof(script.file) - 1);
        script.L = lua_newstate(MoonLuaAlloc, &script);
        if (!script.L) {
            free(data);
            break;
        }
        // Tune Lua's incremental GC to start a cycle earlier (150% of live data instead of 200%) and do more work
        // per step, trading a little CPU in scripts for a lower and steadier heap high-water mark.
        lua_gc(script.L, LUA_GCSETPAUSE, 150);
        lua_gc(script.L, LUA_GCSETSTEPMUL, 400);
        script.lastGc = CTimer::GetTimeInMilliseconds();
        luaL_openlibs(script.L);
        MoonRegisterApi(script.L, &script);
        script.thread = lua_newthread(script.L);
        script.threadRef = luaL_ref(script.L, LUA_REGISTRYINDEX);
        if (luaL_loadbuffer(script.thread, (const char *)data, (size_t)size, file) != 0) {
            fprintf(stderr, "moon: %s: %s\n", file, lua_tostring(script.thread, -1));
            lua_settop(script.thread, 0);
            MoonImGuiUnregister(script.L);
            lua_close(script.L);
            script.L = NULL;
            script.thread = NULL;
            script.luaBytes = 0;
            free(data);
            continue;
        }
        free(data);
        lua_sethook(script.thread, MoonInstructionHook, LUA_MASKCOUNT, 5000000);
        script.stage = MOON_STAGE_CHUNK;
        moonScriptCount++;
        fprintf(stderr, "moon: loaded %s\n", file);
    }
}

void MoonDispatchScriptEvent(MoonScript &script, const char *name)
{
    lua_State *L = script.L;
    if (!L)
        return;
    MoonPushEvents(L, false);
    if (!lua_istable(L, -1)) {
        lua_pop(L, 1);
        return;
    }
    lua_getfield(L, -1, name);
    if (lua_isfunction(L, -1)) {
        if (lua_pcall(L, 0, 0, 0) != 0) {
            const char *error = lua_tostring(L, -1);
            fprintf(stderr, "moon: %s %s error: %s\n", script.file, name, error ? error : "unknown");
            lua_pop(L, 1);
        }
    } else {
        lua_pop(L, 1);
    }
    lua_pop(L, 1);
}

void MoonResume(MoonScript &script, UInt32 now)
{
    for (int guard = 0; guard < 8; guard++) {
        // Fresh instruction budget each resume: the count hook is a runaway-loop guard for one turn of the script, not
        // a lifetime quota that eventually stops a healthy script after a few minutes.
        lua_sethook(script.thread, MoonInstructionHook, LUA_MASKCOUNT, 5000000);
        // A game call inside the script (streaming, model loading) can pump a frame and re-enter this update; the
        // coroutine is still running then, and resuming it twice is the "non-suspended coroutine" error.
        script.running = true;
        const int status = lua_resume(script.thread, 0);
        script.running = false;
        if (status == LUA_YIELD) {
            int ms = 0;
            if (lua_gettop(script.thread) > 0)
                ms = (int)lua_tointeger(script.thread, -1);
            lua_settop(script.thread, 0);
            if (ms < 0)
                ms = 0;
            script.resumeAt = now + (UInt32)ms;
            script.waiting = true;
            return;
        }
        if (status != 0) {
            const char *error = lua_tostring(script.thread, -1);
            fprintf(stderr, "moon: %s error: %s\n", script.file, error ? error : "unknown");
            lua_settop(script.thread, 0);
            MoonDispatchScriptEvent(script, "onScriptTerminate");
            MoonDispatchScriptEvent(script, "onExitScript");
            script.failed = true;
            MoonDestroyScript(script);
            return;
        }
        lua_settop(script.thread, 0);
        if (script.stage == MOON_STAGE_CHUNK) {
            script.stage = MOON_STAGE_MAIN;
            lua_getglobal(script.thread, "main");
            if (!lua_isfunction(script.thread, -1)) {
                lua_pop(script.thread, 1);
                MoonDispatchScriptEvent(script, "onScriptTerminate");
                MoonDispatchScriptEvent(script, "onExitScript");
                script.finished = true;
                if (!MoonHasLiveChildren(script))
                    MoonDestroyScript(script);
                return;
            }
            continue;
        }
        MoonDispatchScriptEvent(script, "onScriptTerminate");
        MoonDispatchScriptEvent(script, "onExitScript");
        script.finished = true;
        if (!MoonHasLiveChildren(script))
            MoonDestroyScript(script);
        return;
    }
    fprintf(stderr, "moon: %s did not yield or return; stopped\n", script.file);
    script.failed = true;
    MoonDestroyScript(script);
}

void MoonResumeChild(MoonScript &script, int slot, UInt32 now)
{
    lua_State *L = script.childThreads[slot];
    if (!L)
        return;
    lua_sethook(L, MoonInstructionHook, LUA_MASKCOUNT, 5000000);
    // A game call inside a child script (streaming, model loading) can pump a frame and re-enter this update; the
    // coroutine is still running then, and resuming it twice is the "non-suspended coroutine" error. The same guard
    // MoonResume uses for the main thread applies here.
    script.running = true;
    const int status = lua_resume(L, 0);
    script.running = false;
    if (status == LUA_YIELD) {
        int ms = 0;
        if (lua_gettop(L) > 0)
            ms = (int)lua_tointeger(L, -1);
        lua_settop(L, 0);
        if (ms < 0)
            ms = 0;
        script.childResumeAt[slot] = now + (UInt32)ms;
        script.childWaiting[slot] = true;
        return;
    }
    if (status != 0) {
        const char *error = lua_tostring(L, -1);
        fprintf(stderr, "moon: %s thread error: %s\n", script.file, error ? error : "unknown");
        lua_settop(L, 0);
    }
    luaL_unref(script.L, LUA_REGISTRYINDEX, script.childRefs[slot]);
    script.childThreads[slot] = NULL;
    script.childRefs[slot] = 0;
    script.childWaiting[slot] = false;
}

void MoonResumeChildren(MoonScript &script, UInt32 now)
{
    for (int slot = 0; slot < 8; slot++) {
        if (!script.childThreads[slot])
            continue;
        if (script.childWaiting[slot] && (Int32)(now - script.childResumeAt[slot]) < 0)
            continue;
        script.childWaiting[slot] = false;
        MoonResumeChild(script, slot, now);
    }
}

}  // namespace

// The game's own map passes. DrawMap is the HUD radar (CHud::DrawRadar calls it, then draws the disc border over it);
// DrawBlips is the frontend map's blip pass (Frontend.cpp's PrintMap sets DisplayingMap and calls it). Hooking both puts
// the route inside the map render, rather than in an ImGui overlay drawn after the whole frame.
extern "C" void __real__ZN6CRadar7DrawMapEv();
extern "C" void __wrap__ZN6CRadar7DrawMapEv()
{
    __real__ZN6CRadar7DrawMapEv();
    if (!FrontEndMenuManager.DisplayingMap)
        MoonDrawMapRoute();
}

extern "C" void __real__ZN6CRadar9DrawBlipsEv();
extern "C" void __wrap__ZN6CRadar9DrawBlipsEv()
{
    if (FrontEndMenuManager.DisplayingMap)
        MoonDrawMapRoute();
    __real__ZN6CRadar9DrawBlipsEv();
}

extern "C" bool PortMoonLoaderMapAddressExternal(uintptr_t original, void *wasm, size_t size)
{
    return PortMoonLoaderMapAddress(original, wasm, size);
}

extern "C" void PortMoonLoaderWindowKey(const char *key, int down)
{
    MoonWindowKey(key, down);
}

void PortMoonLoaderUpdate()
{
    if (!moonLoaded) {
        // Wait for both the script engine and the player: scripts commonly take playerPed at their main() start.
        if (CTheScripts::pIdleScripts == NULL || FindPlayerPed() == NULL)
            return;
        moonLoaded = true;
        MoonMapCommonAddresses();
        MoonLoadScripts();
    }
    if (moonScriptCount == 0)
        return;

    for (int i = 0; i < 2048; i++)
        moonKeyNow[i] = PortMoonLoaderKeyState(i);
    moonShiftNow = PortWindowIsShiftDown(false) || PortWindowIsShiftDown(true);

    const UInt32 now = CTimer::GetTimeInMilliseconds();
    for (int i = 0; i < moonScriptCount; i++) {
        MoonScript &script = moonScripts[i];
        if (!script.L || script.failed || script.running)
            continue;
        MoonCollectScriptGarbage(script, now);
        if (!script.finished && (!script.waiting || (Int32)(now - script.resumeAt) >= 0)) {
            script.waiting = false;
            if (!script.started) {
                script.started = true;
                fprintf(stderr, "moon: %s running\n", script.file);
            }
            MoonSetPlayerGlobals(script.L);
            MoonResume(script, now);
        }
        if (!script.L)
            continue;
        // A script whose main() returned can still own lua_thread children; keep resuming them.
        MoonResumeChildren(script, now);
        // Once the last child coroutine ends, a finished script's state can be closed and its memory reclaimed.
        if ((script.finished || script.failed) && script.L && !MoonHasLiveChildren(script))
            MoonDestroyScript(script);
    }

    memcpy(moonKeyPrev, moonKeyNow, sizeof(moonKeyPrev));
    moonShiftPrev = moonShiftNow;
}


