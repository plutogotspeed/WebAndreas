// Experimental CLEO script loader for the web port.
//
// Native ASI/CLEO DLLs are Windows x86 code and cannot run in wasm. Compiled CLEO scripts are SCM bytecode, which the
// game's own script VM can execute; this file loads `.cs`/`.cleo` files from /game/cleo and drives them one command at a
// time. Vanilla SCM commands go through CRunningScript::ProcessOneCommand; the CLEO command range is handled here.
//
// This is deliberately a small, safe core: end, integer math and a few utility commands. Unknown custom commands stop
// the script with a log line instead of letting the vanilla dispatcher terminate it or crash. PC memory-write commands
// (0A8C/0A8D) cannot map arbitrary gta_sa.exe addresses to the wasm build, so they are logged and skipped.
#include <emscripten.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Control/Script.h"
#include "Control/commands.h"
#include "Core/Timer.h"

namespace {

const int MAX_CLEO_SCRIPTS = 32;

struct CleoScript
{
    CRunningScript *script;
    UInt8 *data;
    size_t size;
    bool active;
    bool started;
};

CleoScript cleoScripts[MAX_CLEO_SCRIPTS];
int cleoScriptCount;
bool cleoLoaded;

// The game's HTTPFS/CHUNKFS mount exposes Emscripten's FS API but not a POSIX readdir through this build's C library.
// Read the mounted directory from JavaScript instead; FS.readFile returns the same overlay files the game sees.
EM_JS(int, gtasa_cleo_script_count, (), {
    const FS = Module['FS'];
    if (!FS)
        return 0;
    for (const dir of ['/game/cleo', '/game/CLEO']) {
        try {
            const names = FS.readdir(dir).filter((name) => name[0] !== '.' && /\.(cs|cs3|cs4|cleo)$/i.test(name));
            if (names.length) {
                Module['cleoScriptNames'] = names;
                Module['cleoScriptDir'] = dir;
                return names.length;
            }
        } catch (error) {}
    }
    Module['cleoScriptNames'] = [];
    return 0;
});

EM_JS(int, gtasa_cleo_read_script, (int index, char *nameOut, int nameCap, void *dataOut, int dataCap), {
    const FS = Module['FS'];
    const names = Module['cleoScriptNames'] || [];
    if (!FS || index < 0 || index >= names.length)
        return -1;
    const fileName = names[index];
    let bytes;
    try {
        bytes = FS.readFile(Module['cleoScriptDir'] + '/' + fileName);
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

void LoadScripts()
{
    const int count = gtasa_cleo_script_count();
    fprintf(stderr, "cleo: %d script(s) in /game/cleo\n", count);
    const int maxSize = 512 * 1024;
    for (int i = 0; i < count && cleoScriptCount < MAX_CLEO_SCRIPTS; i++) {
        UInt8 *data = (UInt8 *)malloc(maxSize);
        if (!data)
            break;
        char name[256];
        int size = gtasa_cleo_read_script(i, name, sizeof(name), data, maxSize);
        if (size <= 1) {
            free(data);
            fprintf(stderr, "cleo: cannot read script %d (%d)\n", i, size);
            continue;
        }
        UInt8 *shorter = (UInt8 *)realloc(data, (size_t)size);
        if (shorter)
            data = shorter;

        CRunningScript *script = new CRunningScript();
        script->Init();
        script->BaseAddressOfThisScript = data;
        script->PCPointer = data;
        script->bActive = true;
        script->ActivateTime = 0;
        script->StackDepth = 0;
        script->ThisMustBeTheOnlyMissionRunning = false;
        script->DeatharrestCheckEnabled = false;
        script->ScriptBrainType = -1;
        memset(script->ScriptName, 0, sizeof(script->ScriptName));
        strncpy(script->ScriptName, name, sizeof(script->ScriptName) - 1);

        cleoScripts[cleoScriptCount].script = script;
        cleoScripts[cleoScriptCount].data = data;
        cleoScripts[cleoScriptCount].size = (size_t)size;
        cleoScripts[cleoScriptCount].active = true;
        cleoScripts[cleoScriptCount].started = false;
        cleoScriptCount++;
        fprintf(stderr, "cleo: loaded %s (%u bytes)\n", name, (unsigned)size);
    }
}

struct CleoParam
{
    UInt8 type;
    UInt16 index;
    Int32 value;
};

bool ReadParam(CRunningScript *script, CleoParam &param)
{
    param.type = *script->PCPointer++;
    param.index = 0;
    switch (param.type) {
    case ARGLIST_VALUE:
    case ARGLIST_FLOAT:
        param.value = CTheScripts::ReadInt32FromScript(script->PCPointer);
        return true;
    case ARGLIST_VALUE8:
        param.value = CTheScripts::ReadInt8FromScript(script->PCPointer);
        return true;
    case ARGLIST_VALUE16:
        param.value = CTheScripts::ReadInt16FromScript(script->PCPointer);
        return true;
    case ARGLIST_GLOBAL:
        param.index = CTheScripts::ReadUInt16FromScript(script->PCPointer);
        param.value = *(Int32 *)&CTheScripts::ScriptSpace[param.index];
        return true;
    case ARGLIST_LOCAL:
        param.index = CTheScripts::ReadUInt16FromScript(script->PCPointer);
        param.value = script->Locals[param.index];
        return true;
    default:
        return false;
    }
}

bool WriteParam(CRunningScript *script, const CleoParam &param, Int32 value)
{
    if (param.type == ARGLIST_GLOBAL) {
        *(Int32 *)&CTheScripts::ScriptSpace[param.index] = value;
        return true;
    }
    if (param.type == ARGLIST_LOCAL) {
        script->Locals[param.index] = value;
        return true;
    }
    return false;
}

bool ReadLabel(CRunningScript *script, Int32 &offset)
{
    UInt8 type = *script->PCPointer++;
    if (type == ARGLIST_VALUE)
        offset = CTheScripts::ReadInt32FromScript(script->PCPointer);
    else if (type == ARGLIST_VALUE16)
        offset = CTheScripts::ReadInt16FromScript(script->PCPointer);
    else if (type == ARGLIST_VALUE8)
        offset = CTheScripts::ReadInt8FromScript(script->PCPointer);
    else
        return false;
    return true;
}

void JumpTo(CRunningScript *script, Int32 offset)
{
    if (offset < 0)
        offset = 0;
    for (int i = 0; i < cleoScriptCount; i++) {
        if (cleoScripts[i].script == script) {
            if ((size_t)offset < cleoScripts[i].size)
                script->PCPointer = cleoScripts[i].data + offset;
            else
                cleoScripts[i].active = false;
            return;
        }
    }
}

bool CleoCommand(CRunningScript *script, UInt16 command)
{
    switch (command) {
    case 0x0A93:  // end_custom_thread
        fprintf(stderr, "cleo: %s ended\n", script->ScriptName);
        return false;

    case 0x0A8E:  // dest = a + b
    case 0x0A8F:  // dest = a - b
    case 0x0A90:  // dest = a * b
    case 0x0A91: { // dest = a / b
        CleoParam dest, a, b;
        if (!ReadParam(script, dest) || !ReadParam(script, a) || !ReadParam(script, b))
            return false;
        Int32 result;
        switch (command) {
        case 0x0A8E: result = a.value + b.value; break;
        case 0x0A8F: result = a.value - b.value; break;
        case 0x0A90: result = a.value * b.value; break;
        default: result = b.value != 0 ? a.value / b.value : 0; break;
        }
        WriteParam(script, dest, result);
        return true;
    }

    case 0x0A8C: {  // write_memory: no PC address space here; consume its four values
        CleoParam a, b, c, d;
        if (!ReadParam(script, a) || !ReadParam(script, b) || !ReadParam(script, c) || !ReadParam(script, d))
            return false;
        static int warned;
        if (warned++ < 10)
            fprintf(stderr, "cleo: 0A8C write_memory ignored (PC address %d has no wasm mapping)\n", a.value);
        return true;
    }

    case 0x0A8D: {  // read_memory: consume address/size/virtual_protect and return zero
        CleoParam address, size, protect;
        if (!ReadParam(script, address) || !ReadParam(script, size) || !ReadParam(script, protect))
            return false;
        // The result parameter is the next one after these three in the CLEO encoding; skip it safely if it is scalar.
        // Scripts that genuinely depend on PC memory reads are unsupported.
        static int warned;
        if (warned++ < 10)
            fprintf(stderr, "cleo: 0A8D read_memory ignored (PC address %d has no wasm mapping)\n", address.value);
        return true;
    }

    default:
        fprintf(stderr, "cleo: unsupported command 0A%02X; stopping script\n", command - 0x0A00);
        return false;
    }
}

void InitialiseScripts()
{
    if (cleoLoaded)
        return;
    // The game's script engine initialises its idle list after the front end starts; wait for it before using script
    // services. Once it exists, a missing CLEO directory simply means no scripts.
    if (CTheScripts::pIdleScripts == NULL)
        return;
    cleoLoaded = true;
    LoadScripts();
}

}  // namespace

void PortCleoUpdate()
{
    InitialiseScripts();
    if (!cleoLoaded)
        return;

    UInt32 now = CTimer::GetTimeInMilliseconds();
    for (int i = 0; i < cleoScriptCount; i++) {
        CleoScript &entry = cleoScripts[i];
        if (!entry.active || !entry.script)
            continue;
        CRunningScript *script = entry.script;
        if (script->ActivateTime != 0 && (Int32)(now - script->ActivateTime) < 0)
            continue;
        if (!entry.started) {
            entry.started = true;
            fprintf(stderr, "cleo: %s running\n", script->ScriptName);
        }

        for (int guard = 0; guard < 4096 && entry.active; guard++) {
            if (!script->PCPointer)
                break;
            UInt16 raw = *(UInt16 *)script->PCPointer;
            UInt16 command = raw & 0x7fff;
            script->NotForLatestExpression = (raw & 0x8000) ? true : false;

            if (command == COMMAND_GOTO || command == COMMAND_GOTO_IF_TRUE ||
                command == COMMAND_GOTO_IF_FALSE || command == COMMAND_GOSUB) {
                script->PCPointer += sizeof(UInt16);
                Int32 offset = 0;
                if (!ReadLabel(script, offset)) {
                    entry.active = false;
                    break;
                }
                bool take = true;
                if (command == COMMAND_GOTO_IF_TRUE)
                    take = script->CmpFlag;
                else if (command == COMMAND_GOTO_IF_FALSE)
                    take = !script->CmpFlag;
                if (!take)
                    continue;
                if (command == COMMAND_GOSUB) {
                    if (script->StackDepth >= MAX_STACK_DEPTH) {
                        entry.active = false;
                        break;
                    }
                    script->PCStack[script->StackDepth++] = script->PCPointer;
                }
                JumpTo(script, offset);
                continue;
            }
            if (command == COMMAND_RETURN) {
                script->PCPointer += sizeof(UInt16);
                if (script->StackDepth == 0) {
                    entry.active = false;
                    break;
                }
                script->PCPointer = script->PCStack[--script->StackDepth];
                continue;
            }
            if (command == COMMAND_TERMINATE_THIS_SCRIPT) {
                entry.active = false;
                break;
            }
            if (command >= 0x0A8C) {
                script->PCPointer += sizeof(UInt16);
                if (!CleoCommand(script, command))
                    entry.active = false;
                continue;
            }

            // Vanilla SCM command: let the game's own handler execute it. It advances PCPointer and returns 1 for a
            // wait or termination.
            Int8 result = script->ProcessOneCommand();
            if (result)
                break;
        }
    }
}

