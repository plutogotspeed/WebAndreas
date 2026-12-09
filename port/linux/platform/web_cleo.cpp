// Experimental CLEO script loader for the web port.
//
// Native ASI/CLEO DLLs are Windows x86 code and cannot run in wasm. Compiled CLEO scripts are SCM bytecode, which the
// game's own script VM can execute; this file loads `.cs`/`.cs3`/`.cs4`/`.cleo` files from /game/cleo and drives them
// one command at a time. Vanilla SCM commands go through CRunningScript::ProcessOneCommand; the CLEO command range is
// handled here.
//
// This is deliberately a small, safe core: end, integer math and a few utility commands. Unknown custom commands stop
// the script with a log line instead of letting the vanilla dispatcher terminate it or crash. PC memory-write commands
// (0A8C/0A8D) cannot map arbitrary gta_sa.exe addresses to the wasm build, so they are logged and skipped.
#include <emscripten.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "Control/Script.h"
#include "Control/commands.h"
#include "Core/Timer.h"

namespace {

const int MAX_CLEO_SCRIPTS = 32;
const int MAX_SCRIPT_BYTES = 512 * 1024;
// Zeroed space after each script. A malformed script that reads past its code sees ARGLIST_END/NOP bytes there instead
// of whatever follows in the heap; the bounds checks below then stop it before the next command.
const size_t SCRIPT_GUARD_BYTES = 64 * 1024;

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
                // cleo/ and its cleo3/cleo4 subfolders, one level deep
                if (depth < 1)
                    scan(path, depth + 1);
            } else if (/\.(cs|cs3|cs4|cleo)$/i.test(name)) {
                found.push(path);
            }
        }
    };
    scan('/game/cleo', 0);
    if (!found.length)
        scan('/game/CLEO', 0);
    Module['cleoScriptPaths'] = found;
    return found.length;
});

EM_JS(int, gtasa_cleo_read_script, (int index, char *nameOut, int nameCap, void *dataOut, int dataCap), {
    const FS = Module['FS'];
    const paths = Module['cleoScriptPaths'] || [];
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

// Sanny Builder appends a `__SBFTR` footer with the real code size. Ignore the footer so it is never run as commands.
size_t CleoCodeSize(const UInt8 *data, size_t size)
{
    static const char footer[8] = {'_', '_', 'S', 'B', 'F', 'T', 'R', '\0'};
    if (size >= 12 && memcmp(data + size - 8, footer, 8) == 0) {
        UInt32 reported;
        memcpy(&reported, data + size - 12, sizeof(reported));
        if (reported > 0 && (size_t)reported <= size)
            return (size_t)reported;
    }
    return size;
}

void LoadScripts()
{
    const int count = gtasa_cleo_script_count();
    if (count > 0)
        fprintf(stderr, "cleo: %d script(s) found\n", count);
    for (int i = 0; i < count && cleoScriptCount < MAX_CLEO_SCRIPTS; i++) {
        UInt8 *temp = (UInt8 *)malloc(MAX_SCRIPT_BYTES);
        if (!temp)
            break;
        char name[256];
        int read = gtasa_cleo_read_script(i, name, sizeof(name), temp, MAX_SCRIPT_BYTES);
        if (read <= 1) {
            free(temp);
            fprintf(stderr, "cleo: cannot read script %d (%d)\n", i, read);
            continue;
        }
        const size_t codeSize = CleoCodeSize(temp, (size_t)read);
        UInt8 *data = (UInt8 *)calloc(1, codeSize + SCRIPT_GUARD_BYTES);
        if (!data) {
            free(temp);
            break;
        }
        memcpy(data, temp, codeSize);
        free(temp);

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
        cleoScripts[cleoScriptCount].size = codeSize;
        cleoScripts[cleoScriptCount].active = true;
        cleoScripts[cleoScriptCount].started = false;
        cleoScriptCount++;
        fprintf(stderr, "cleo: loaded %s (%u bytes)\n", name, (unsigned)codeSize);
    }
}

bool HasBytes(CRunningScript *script, const CleoScript &entry, size_t count)
{
    const uintptr_t pc = (uintptr_t)script->PCPointer;
    const uintptr_t base = (uintptr_t)entry.data;
    if (pc < base)
        return false;
    const size_t offset = (size_t)(pc - base);
    return offset <= entry.size && entry.size - offset >= count;
}

struct CleoParam
{
    UInt8 type;
    UInt16 index;
    Int32 value;
};

bool ReadParam(CRunningScript *script, const CleoScript &entry, CleoParam &param)
{
    if (!HasBytes(script, entry, 1))
        return false;
    param.type = *script->PCPointer++;
    param.index = 0;
    switch (param.type) {
    case ARGLIST_VALUE:
    case ARGLIST_FLOAT:
        if (!HasBytes(script, entry, sizeof(Int32)))
            return false;
        param.value = CTheScripts::ReadInt32FromScript(script->PCPointer);
        return true;
    case ARGLIST_VALUE8:
        if (!HasBytes(script, entry, sizeof(Int8)))
            return false;
        param.value = CTheScripts::ReadInt8FromScript(script->PCPointer);
        return true;
    case ARGLIST_VALUE16:
        if (!HasBytes(script, entry, sizeof(Int16)))
            return false;
        param.value = CTheScripts::ReadInt16FromScript(script->PCPointer);
        return true;
    case ARGLIST_GLOBAL:
        if (!HasBytes(script, entry, sizeof(UInt16)))
            return false;
        param.index = CTheScripts::ReadUInt16FromScript(script->PCPointer);
        param.value = *(Int32 *)&CTheScripts::ScriptSpace[param.index];
        return true;
    case ARGLIST_LOCAL:
        if (!HasBytes(script, entry, sizeof(UInt16)))
            return false;
        param.index = CTheScripts::ReadUInt16FromScript(script->PCPointer);
        if (param.index >= NUM_LOCAL_VARIABLES)
            return false;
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
        if (param.index >= NUM_LOCAL_VARIABLES)
            return false;
        script->Locals[param.index] = value;
        return true;
    }
    return false;
}

bool ReadLabel(CRunningScript *script, const CleoScript &entry, Int32 &offset)
{
    if (!HasBytes(script, entry, 1))
        return false;
    UInt8 type = *script->PCPointer++;
    if (type == ARGLIST_VALUE) {
        if (!HasBytes(script, entry, sizeof(Int32)))
            return false;
        offset = CTheScripts::ReadInt32FromScript(script->PCPointer);
    } else if (type == ARGLIST_VALUE16) {
        if (!HasBytes(script, entry, sizeof(Int16)))
            return false;
        offset = CTheScripts::ReadInt16FromScript(script->PCPointer);
    } else if (type == ARGLIST_VALUE8) {
        if (!HasBytes(script, entry, 1))
            return false;
        offset = CTheScripts::ReadInt8FromScript(script->PCPointer);
    } else {
        return false;
    }
    return true;
}

void JumpTo(CRunningScript *script, CleoScript &entry, Int32 offset)
{
    // Vanilla UpdatePC treats a negative target as base - target; both encode an offset from the script start here.
    Int64 target = offset;
    if (target < 0)
        target = -target;
    if (target < (Int64)entry.size)
        script->PCPointer = entry.data + (size_t)target;
    else
        entry.active = false;
}

bool CleoCommand(CRunningScript *script, CleoScript &entry, UInt16 command)
{
    switch (command) {
    case 0x0A93:  // end_custom_thread
        fprintf(stderr, "cleo: %s ended\n", script->ScriptName);
        return false;

    case 0x0A8E:  // dest = a + b
    case 0x0A8F:  // dest = a - b
    case 0x0A90:  // dest = a * b
    case 0x0A91: { // dest = a / b
        CleoParam a, b, dest;
        if (!ReadParam(script, entry, a) || !ReadParam(script, entry, b) || !ReadParam(script, entry, dest))
            return false;
        Int32 result;
        switch (command) {
        case 0x0A8E: result = a.value + b.value; break;
        case 0x0A8F: result = a.value - b.value; break;
        case 0x0A90: result = a.value * b.value; break;
        default: result = b.value != 0 ? a.value / b.value : 0; break;
        }
        if (!WriteParam(script, dest, result))
            return false;
        return true;
    }

    case 0x0A8C: {  // write_memory: no PC address space here; consume its four values
        CleoParam a, b, c, d;
        if (!ReadParam(script, entry, a) || !ReadParam(script, entry, b) || !ReadParam(script, entry, c) ||
            !ReadParam(script, entry, d))
            return false;
        static int warned;
        if (warned++ < 10)
            fprintf(stderr, "cleo: 0A8C write_memory ignored (PC address %d has no wasm mapping)\n", a.value);
        return true;
    }

    case 0x0A8D: {  // read_memory: return zero, the only safe value without a PC address space
        CleoParam address, size, protect, dest;
        if (!ReadParam(script, entry, address) || !ReadParam(script, entry, size) ||
            !ReadParam(script, entry, protect) || !ReadParam(script, entry, dest))
            return false;
        static int warned;
        if (warned++ < 10)
            fprintf(stderr, "cleo: 0A8D read_memory ignored (PC address %d has no wasm mapping)\n", address.value);
        return WriteParam(script, dest, 0);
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
            if (!HasBytes(script, entry, sizeof(UInt16))) {
                fprintf(stderr, "cleo: %s ran past its code; stopped\n", script->ScriptName);
                entry.active = false;
                break;
            }
            UInt16 raw = *(UInt16 *)script->PCPointer;
            UInt16 command = raw & COMMAND_ID_MASK;
            script->NotForLatestExpression = (raw & COMMAND_NOT_FLAG) ? true : false;

            if (command == COMMAND_GOTO || command == COMMAND_GOTO_IF_TRUE ||
                command == COMMAND_GOTO_IF_FALSE || command == COMMAND_GOSUB) {
                script->PCPointer += sizeof(UInt16);
                Int32 offset = 0;
                if (!ReadLabel(script, entry, offset)) {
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
                JumpTo(script, entry, offset);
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
            if (command == COMMAND_START_NEW_SCRIPT) {
                // The target would be an offset into main.scm's ScriptSpace, which a mod script's buffer cannot mean.
                fprintf(stderr, "cleo: %s uses START_NEW_SCRIPT; unsupported in a custom script\n", script->ScriptName);
                entry.active = false;
                break;
            }
            if (command >= 0x0A8C) {
                script->PCPointer += sizeof(UInt16);
                if (!CleoCommand(script, entry, command))
                    entry.active = false;
                continue;
            }

            // Vanilla SCM command: let the game's own handler execute it. It advances PCPointer and returns 1 for a
            // wait or termination, and -1 for a command with no handler.
            Int8 result = script->ProcessOneCommand();
            if (result < 0) {
                fprintf(stderr, "cleo: %s has no handler for command 0x%04X; stopped\n", script->ScriptName,
                        (unsigned)command);
                entry.active = false;
                break;
            }
            if (result)
                break;
        }
    }
}
