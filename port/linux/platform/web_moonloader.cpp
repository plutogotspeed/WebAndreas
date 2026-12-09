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
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

extern "C" {
#include "lua.h"
#include "lauxlib.h"
#include "lualib.h"
}

#include "platform.h"
#include "skeleton/skeleton.h"
#include "Control/Script.h"
#include "Control/carctrl.h"
#include "Core/Clock.h"
#include "Core/Timer.h"
#include "Core/World.h"
#include "Core/player.h"
#include "FrontEnd/hud.h"
#include "Peds/Ped.h"
#include "Peds/PlayerPed.h"
#include "Renderer/Streaming.h"
#include "Text/messages.h"
#include "Vehicles/Vehicle.h"

extern "C" bool PortMoonLoaderKeyState(int code);

namespace {

const int MAX_MOON_SCRIPTS = 24;
const int MAX_MOON_BYTES = 512 * 1024;
const int MOON_STAGE_CHUNK = 0;
const int MOON_STAGE_MAIN = 1;

struct MoonScript
{
    char file[128];
    char title[64];
    lua_State *L;
    lua_State *thread;
    int threadRef;
    UInt32 resumeAt;
    int stage;
    bool started;
    bool waiting;
    bool running;
    bool finished;
    bool failed;
};

MoonScript moonScripts[MAX_MOON_SCRIPTS];
int moonScriptCount;
bool moonLoaded;

bool moonKeyNow[2048];
bool moonKeyPrev[2048];
bool moonShiftNow;
bool moonShiftPrev;

char moonMetaKey;

MoonScript *MoonGetScript(lua_State *L)
{
    lua_pushlightuserdata(L, &moonMetaKey);
    lua_rawget(L, LUA_REGISTRYINDEX);
    MoonScript *script = (MoonScript *)lua_touserdata(L, -1);
    lua_pop(L, 1);
    return script;
}

// The mounted folder is Emscripten's FS; use it from JavaScript, as the CLEO loader does.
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

int lua_script_author(lua_State *L) { (void)L; return 0; }
int lua_script_version(lua_State *L) { (void)L; return 0; }
int lua_script_description(lua_State *L) { (void)L; return 0; }
int lua_script_moonloader(lua_State *L) { (void)L; return 0; }
int lua_script_properties(lua_State *L) { (void)L; return 0; }
int lua_script_url(lua_State *L) { (void)L; return 0; }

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
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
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
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
    const float x = (float)luaL_checknumber(L, 2);
    const float y = (float)luaL_checknumber(L, 3);
    const float z = (float)luaL_checknumber(L, 4);
    if (ped)
        ped->Teleport(CVector(x, y, z), false);
    return 0;
}

int lua_getCharHeading(lua_State *L)
{
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
    lua_pushnumber(L, ped ? ped->m_fCurrentHeading : 0.0f);
    return 1;
}

int lua_setCharHeading(lua_State *L)
{
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
    const float heading = (float)luaL_checknumber(L, 2);
    if (ped)
        ped->SetCurrentHeading(heading);
    return 0;
}

int lua_getCharHealth(lua_State *L)
{
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
    lua_pushinteger(L, ped ? (lua_Integer)ped->GetHealth() : 0);
    return 1;
}

int lua_setCharHealth(lua_State *L)
{
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
    const float health = (float)luaL_checknumber(L, 2);
    if (ped)
        ped->m_nHealth = health;
    return 0;
}

int lua_getPlayerChar(lua_State *L)
{
    (void)L;
    lua_pushinteger(L, (lua_Integer)(uintptr_t)FindPlayerPed());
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
    lua_pushinteger(L, (lua_Integer)(uintptr_t)vehicle);
    return 1;
}

int lua_deleteCar(lua_State *L)
{
    CVehicle *vehicle = (CVehicle *)(uintptr_t)luaL_checknumber(L, 1);
    if (vehicle) {
        CWorld::Remove(vehicle);
        CWorld::RemoveReferencesToDeletedObject(vehicle);
        delete vehicle;
    }
    return 0;
}

int lua_getCarCoordinates(lua_State *L)
{
    CVehicle *vehicle = (CVehicle *)(uintptr_t)luaL_checknumber(L, 1);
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
    CVehicle *vehicle = (CVehicle *)(uintptr_t)luaL_checknumber(L, 1);
    const float x = (float)luaL_checknumber(L, 2);
    const float y = (float)luaL_checknumber(L, 3);
    const float z = (float)luaL_checknumber(L, 4);
    if (vehicle)
        vehicle->Teleport(CVector(x, y, z), false);
    return 0;
}

int lua_storeCarCharIsIn(lua_State *L)
{
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
    CVehicle *vehicle = NULL;
    if (ped && ped->m_nPedFlags.bInVehicle)
        vehicle = ped->m_pMyVehicle;
    lua_pushinteger(L, (lua_Integer)(uintptr_t)vehicle);
    return 1;
}

int lua_isCharInAnyCar(lua_State *L)
{
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
    lua_pushboolean(L, ped && ped->m_nPedFlags.bInVehicle);
    return 1;
}

int lua_isCharOnFoot(lua_State *L)
{
    CPed *ped = (CPed *)(uintptr_t)luaL_checknumber(L, 1);
    lua_pushboolean(L, ped && !ped->m_nPedFlags.bInVehicle);
    return 1;
}

int lua_getCharModel(lua_State *L)
{
    CEntity *entity = (CEntity *)(uintptr_t)luaL_checknumber(L, 1);
    lua_pushinteger(L, entity ? entity->GetModelIndex() : 0);
    return 1;
}

int lua_getCarModel(lua_State *L)
{
    CEntity *entity = (CEntity *)(uintptr_t)luaL_checknumber(L, 1);
    lua_pushinteger(L, entity ? entity->GetModelIndex() : 0);
    return 1;
}

int lua_doesVehicleExist(lua_State *L)
{
    lua_pushboolean(L, luaL_checknumber(L, 1) != 0);
    return 1;
}

int lua_isGameWindowForeground(lua_State *L)
{
    lua_pushboolean(L, true);
    return 1;
}

void MoonSetPlayerGlobals(lua_State *L)
{
    const lua_Integer ped = (lua_Integer)(uintptr_t)FindPlayerPed();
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
    lua_register(L, "script_authors", lua_script_author);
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
        script.L = luaL_newstate();
        if (!script.L) {
            free(data);
            break;
        }
        luaL_openlibs(script.L);
        MoonRegisterApi(script.L, &script);
        script.thread = lua_newthread(script.L);
        script.threadRef = luaL_ref(script.L, LUA_REGISTRYINDEX);
        if (luaL_loadbuffer(script.thread, (const char *)data, (size_t)size, file) != 0) {
            fprintf(stderr, "moon: %s: %s\n", file, lua_tostring(script.thread, -1));
            lua_settop(script.thread, 0);
            lua_close(script.L);
            script.L = NULL;
            script.thread = NULL;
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

void MoonResume(MoonScript &script, UInt32 now)
{
    for (int guard = 0; guard < 8; guard++) {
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
            script.failed = true;
            return;
        }
        lua_settop(script.thread, 0);
        if (script.stage == MOON_STAGE_CHUNK) {
            script.stage = MOON_STAGE_MAIN;
            lua_getglobal(script.thread, "main");
            if (!lua_isfunction(script.thread, -1)) {
                lua_pop(script.thread, 1);
                script.finished = true;
                return;
            }
            continue;
        }
        script.finished = true;
        return;
    }
    fprintf(stderr, "moon: %s did not yield or return; stopped\n", script.file);
    script.failed = true;
}

}  // namespace

void PortMoonLoaderUpdate()
{
    if (!moonLoaded) {
        // Wait for both the script engine and the player: scripts commonly take playerPed at their main() start.
        if (CTheScripts::pIdleScripts == NULL || FindPlayerPed() == NULL)
            return;
        moonLoaded = true;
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
        if (!script.L || script.failed || script.finished || script.running)
            continue;
        if (script.waiting && (Int32)(now - script.resumeAt) < 0)
            continue;
        script.waiting = false;
        if (!script.started) {
            script.started = true;
            fprintf(stderr, "moon: %s running\n", script.file);
        }
        MoonSetPlayerGlobals(script.L);
        MoonResume(script, now);
    }

    memcpy(moonKeyPrev, moonKeyNow, sizeof(moonKeyPrev));
    moonShiftPrev = moonShiftNow;
}
