// Unified mapper implementation. C++20 is used here (the rest of the game/platform layer is C++98): this file owns the
// lambdas and containers, and exposes a small C ABI in MemoryMapper.h for web_moonloader.cpp.
#include "MemoryMapper.h"

#include <emscripten.h>
#include <emscripten/heap.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <unordered_set>
#include <vector>

#include "Core/Clock.h"
#include "Core/Game.h"
#include "Core/Physical.h"
#include "Core/Pools.h"
#include "Core/Timer.h"
#include "Core/Wanted.h"
#include "Core/player.h"
#include "Core/World.h"
#include "Peds/Ped.h"
#include "Renderer/Draw.h"
#include "Renderer/weather.h"
#include "Vehicles/Vehicle.h"

namespace
{
struct RawEntry
{
    uint32_t pc;
    uint32_t size;
    void *wasm;
    std::string name;
};

struct GetSetEntry
{
    uint32_t pc;
    uint32_t size;
    std::string name;
    wam::GetSetGet get;
    wam::GetSetSet set;
};

struct PoolEntry
{
    uint32_t pc;
    uint32_t size;
    std::string name;
    wam::PoolResolve resolve;
};

struct OffsetEntry
{
    uint32_t basePc;
    uint32_t range;
    uint32_t pcOffset;
    uint32_t wasmOffset;
    uint32_t size;
    void *wasmBase;
    std::string name;
};

struct Miss
{
    uint32_t address;
    uint32_t size;
    bool write;
};

struct WasmRange
{
    uint32_t address;
    uint32_t size;
};

std::vector<RawEntry> gRaw;
std::vector<GetSetEntry> gGetSet;
std::vector<PoolEntry> gPool;
std::vector<OffsetEntry> gOffset;
std::vector<Miss> gMisses;
std::unordered_set<uint64_t> gMissKeys;
std::vector<std::pair<std::string, uint32_t>> gOffsetMisses;
std::unordered_set<std::string> gOffsetMissKeys;
std::vector<WasmRange> gWasmRanges;
std::string gReport;
WaShaderUniformState gUniforms;
bool gInitialized = false;
bool gInitializing = false;
float gGravity = 0.008f;

void EnsureInit();

bool FloatEquals(const char *a, const char *b)
{
    if (!a || !b)
        return false;
    while (*a && *b)
    {
        char ca = *a >= 'A' && *a <= 'Z' ? (char)(*a + ('a' - 'A')) : *a;
        char cb = *b >= 'A' && *b <= 'Z' ? (char)(*b + ('a' - 'A')) : *b;
        if (ca != cb)
            return false;
        ++a;
        ++b;
    }
    return *a == 0 && *b == 0;
}

float Clamp(float v, float lo, float hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

bool Contains(uint32_t address, uint32_t size, uint32_t base, uint32_t range)
{
    return address >= base && (uint64_t)address + size <= (uint64_t)base + range;
}

void RebuildReport()
{
    gReport.clear();
    if (!gMisses.empty())
    {
        std::vector<Miss> sorted = gMisses;
        std::sort(sorted.begin(), sorted.end(), [](const Miss &a, const Miss &b) {
            return a.address < b.address || (a.address == b.address && a.size < b.size);
        });
        char line[160];
        for (const Miss &miss : sorted)
        {
            std::snprintf(line, sizeof(line), "0x%08X size=%u %s\n", miss.address, miss.size,
                          miss.write ? "write" : "read");
            gReport += line;
        }
    }
    for (const auto &miss : gOffsetMisses)
    {
        char line[192];
        std::snprintf(line, sizeof(line), "%s + 0x%X\n", miss.first.c_str(), miss.second);
        gReport += line;
    }
    if (gReport.empty())
        gReport = "(no mapper misses)\n";
}

// Deduplicated diagnostics are still bounded: a script scanning memory with dynamic addresses must not be able to
// grow the miss sets and report string without limit.
const size_t kMaxLoggedMisses = 4096;
const size_t kMaxLoggedOffsetMisses = 1024;

void LogMiss(uint32_t address, uint32_t size, bool write)
{
    if (gMisses.size() >= kMaxLoggedMisses)
        return;
    const uint64_t key = ((uint64_t)address << 12) | ((uint64_t)(size & 0xF) << 1) | (write ? 1u : 0u);
    if (gMissKeys.insert(key).second)
    {
        gMisses.push_back(Miss{address, size, write});
        std::fprintf(stderr, "MemoryMapper: unmapped %s 0x%08X size=%u\n", write ? "write" : "read", address, size);
    }
}

void LogOffsetMiss(const char *baseType, uint32_t offset)
{
    if (gOffsetMisses.size() >= kMaxLoggedOffsetMisses)
        return;
    const std::string name = baseType ? baseType : "unknown";
    const std::string key = name + ":" + std::to_string(offset);
    if (gOffsetMissKeys.insert(key).second)
    {
        gOffsetMisses.emplace_back(name, offset);
        std::fprintf(stderr, "MemoryMapper: unknown %s offset +0x%X\n", name.c_str(), offset);
    }
}

void *ResolvePool(uint32_t address, uint32_t size)
{
    for (const PoolEntry &entry : gPool)
    {
        if (Contains(address, size, entry.pc, entry.size) && entry.resolve)
        {
            void *base = entry.resolve(address, size);
            if (base)
                return (uint8_t *)base + (address - entry.pc);
        }
    }
    return nullptr;
}

void *ResolveWasmRaw(uint32_t address, uint32_t size)
{
    for (const WasmRange &range : gWasmRanges)
    {
        if (Contains(address, size, range.address, range.size))
            return (void *)(uintptr_t)address;
    }
    return nullptr;
}

// Game-object pointers returned by mapped fields (and memory.strptr) are wasm heap addresses, not classic PC ones.
// Classic SA 1.0 addresses end below 0x01000000; the wasm heap's live objects start above it after startup, so this
// keeps pointer chains working without letting unknown 0x4xxxxx/0xBxxxxx addresses read arbitrary heap bytes.
void *ResolveLiveWasmHeap(uint32_t address, uint32_t size)
{
    const uintptr_t heap = (uintptr_t)emscripten_get_heap_size();
    if ((uintptr_t)address >= 0x01000000u && (uintptr_t)address < heap &&
        (uintptr_t)size <= heap - (uintptr_t)address)
        return (void *)(uintptr_t)address;
    return nullptr;
}

void *ResolveRaw(uint32_t address, uint32_t size)
{
    RawEntry *best = nullptr;
    for (RawEntry &entry : gRaw)
    {
        if (Contains(address, size, entry.pc, entry.size))
        {
            if (!best || entry.size < best->size)
                best = &entry;
        }
    }
    if (best)
        return (uint8_t *)best->wasm + (address - best->pc);
    return nullptr;
}

void *ResolveOffset(uint32_t address, uint32_t size)
{
    OffsetEntry *best = nullptr;
    for (OffsetEntry &entry : gOffset)
    {
        if (Contains(address, size, entry.basePc + entry.pcOffset, entry.size))
        {
            if (!best || entry.size < best->size)
                best = &entry;
        }
    }
    if (best)
        return (uint8_t *)best->wasmBase + best->wasmOffset + (address - (best->basePc + best->pcOffset));
    return nullptr;
}

GetSetEntry *FindGetSet(uint32_t address, uint32_t size)
{
    for (GetSetEntry &entry : gGetSet)
    {
        if (Contains(address, size, entry.pc, entry.size))
            return &entry;
    }
    return nullptr;
}

// Read the live value of a classic CPed pointer field as a MoonLoader handle. This keeps scripts that read the
// CWorld::Players[0].pPed field from seeing a wasm address.
uint64_t PedPointerAsHandle(uint32_t size, uint64_t value)
{
    if (size != 4)
        return value;
    CPed *ped = (CPed *)(uintptr_t)value;
    if (!ped)
        return 0;
    return WaPlutoHandleForPed(ped);
}

void RegisterStarterEntries()
{
    // Player money: CWorld::Players[0].Score is at +0xB8. The classic field is 0xB7CE50.
    wam::RegisterGetSet(0xB7CE50, 4, "CWorld::Players[0].Score (money)",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 4)
                                return false;
                            out = (uint64_t)(uint32_t)CWorld::Players[0].Score;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 4)
                                return false;
                            CWorld::Players[0].Score = (Int32)value;
                            return true;
                        });

    // Max health: CPlayerInfo::MaxHealth at +0x14F.
    wam::RegisterGetSet(0xB7CEE7, 1, "CWorld::Players[0].MaxHealth",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 1)
                                return false;
                            out = CWorld::Players[0].MaxHealth;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 1)
                                return false;
                            CWorld::Players[0].MaxHealth = (UInt8)value;
                            return true;
                        });

    // The player ped pointer is a classic pointer field. Return a MoonLoader handle so +0x540 etc. keep working.
    wam::RegisterGetSet(0xB7CD98, 4, "CWorld::Players[0].pPed",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 4)
                                return false;
                            out = PedPointerAsHandle(4, (uint64_t)(uintptr_t)CWorld::Players[0].pPed);
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 4)
                                return false;
                            void *ped = WaPlutoPedFromHandle((uint32_t)value);
                            if (!ped)
                                return false;
                            CWorld::Players[0].pPed = (CPlayerPed *)ped;
                            return true;
                        });

    // Wanted pointer at 0xB7CD9C. 4-byte reads return the live wanted-object pointer (wasm address); 1-byte reads
    // return the wanted level itself, and a 1-byte write changes the level through SetWantedLevel.
    wam::RegisterGetSet(0xB7CD9C, 4, "CWorld::Players[0].PlayerPedData.m_Wanted",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            CWanted *wanted = CWorld::Players[0].PlayerPedData.m_Wanted;
                            if (size == 4)
                            {
                                out = (uint64_t)(uintptr_t)wanted;
                                return true;
                            }
                            if (size == 1 && wanted)
                            {
                                out = (uint64_t)wanted->GetWantedLevel();
                                return true;
                            }
                            return false;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            CWanted *wanted = CWorld::Players[0].PlayerPedData.m_Wanted;
                            if (size == 1 && wanted)
                            {
                                wanted->SetWantedLevel((Int32)value);
                                return true;
                            }
                            return false;
                        });

    // Gravity: the classic value is a float immediate at 0x863984. The port keeps an override used by the wrapped
    // CPhysical::ApplyGravity below; the default path calls the original function unchanged.
    wam::RegisterGetSet(0x863984, 4, "gravity",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 4)
                                return false;
                            uint32_t bits;
                            std::memcpy(&bits, &gGravity, 4);
                            out = bits;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 4)
                                return false;
                            uint32_t bits = (uint32_t)value;
                            std::memcpy(&gGravity, &bits, 4);
                            gGravity = Clamp(gGravity, 0.0f, 0.1f);
                            return true;
                        });

    // Game speed and timer.
    wam::RegisterGetSet(0xB7CB5C, 4, "CTimer::ms_fTimeStep",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 4)
                                return false;
                            uint32_t bits;
                            std::memcpy(&bits, &CTimer::ms_fTimeStep, 4);
                            out = bits;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 4)
                                return false;
                            uint32_t bits = (uint32_t)value;
                            float v;
                            std::memcpy(&v, &bits, 4);
                            CTimer::ms_fTimeStep = Clamp(v, 0.0001f, 0.25f);
                            return true;
                        });
    WaMapperRegisterRaw(0xB7CB84, &CTimer::m_snTimeInMilliseconds, 4, "CTimer::m_snTimeInMilliseconds");

    // Current/next/forced weather. A write to current weather triggers the same update as FORCE_WEATHER_NOW.
    wam::RegisterGetSet(0xC81320, 2, "CWeather::OldWeatherType",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 2)
                                return false;
                            out = (uint16_t)CWeather::OldWeatherType;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 2)
                                return false;
                            CWeather::ForceWeatherNow((Int16)value);
                            return true;
                        });
    wam::RegisterGetSet(0xC8131C, 2, "CWeather::NewWeatherType",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 2)
                                return false;
                            out = (uint16_t)CWeather::NewWeatherType;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 2)
                                return false;
                            CWeather::ForceWeather((Int16)value);
                            return true;
                        });
    WaMapperRegisterRaw(0xC81318, &CWeather::ForcedWeatherType, 2, "CWeather::ForcedWeatherType");

    // Time of day. Writes normalise through SetGameClock.
    wam::RegisterGetSet(0xB70153, 1, "CClock::ms_nGameClockHours",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 1)
                                return false;
                            out = CClock::GetGameClockHours();
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 1)
                                return false;
                            CClock::SetGameClock((uint8)(value % 24), CClock::GetGameClockMinutes(), 0);
                            return true;
                        });
    wam::RegisterGetSet(0xB70152, 1, "CClock::ms_nGameClockMinutes",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 1)
                                return false;
                            out = CClock::GetGameClockMinutes();
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 1)
                                return false;
                            CClock::SetGameClock(CClock::GetGameClockHours(), (uint8)(value % 60), 0);
                            return true;
                        });

    // Interior/area code (the 0xB72914 game area).
    WaMapperRegisterRaw(0xB72914, &CGame::currArea, 4, "CGame::currArea");

    // Camera and timecycle uniforms. Writes only update the game scalar and the renderer-facing state; no GPU call.
    wam::RegisterGetSet(0x8D5038, 4, "CDraw::ms_fFOV",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 4)
                                return false;
                            uint32_t bits;
                            float value = CDraw::GetFOV();
                            std::memcpy(&bits, &value, 4);
                            out = bits;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 4)
                                return false;
                            uint32_t bits = (uint32_t)value;
                            float v;
                            std::memcpy(&v, &bits, 4);
                            CDraw::SetFOV(Clamp(v, 10.0f, 120.0f));
                            gUniforms.fov = CDraw::GetFOV();
                            return true;
                        });
    wam::RegisterGetSet(0xC3EFA4, 4, "CDraw::ms_fAspectRatio",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 4)
                                return false;
                            uint32_t bits;
                            float value = CDraw::GetAspectRatio();
                            std::memcpy(&bits, &value, 4);
                            out = bits;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 4)
                                return false;
                            uint32_t bits = (uint32_t)value;
                            float v;
                            std::memcpy(&v, &bits, 4);
                            // The game recalculates ms_fAspectRatio every frame from the menu preference; keep this
                            // entry as a renderer-uniform bridge rather than lying about a game scalar write.
                            gUniforms.aspectRatio = Clamp(v, 0.5f, 3.5f);
                            return true;
                        });
    wam::RegisterGetSet(0xC8130C, 4, "CWeather::InterpolationValue",
                        [](uint32_t, uint32_t size, uint64_t &out) {
                            if (size != 4)
                                return false;
                            uint32_t bits;
                            std::memcpy(&bits, &CWeather::InterpolationValue, 4);
                            out = bits;
                            return true;
                        },
                        [](uint32_t, uint32_t size, uint64_t value) {
                            if (size != 4)
                                return false;
                            uint32_t bits = (uint32_t)value;
                            std::memcpy(&CWeather::InterpolationValue, &bits, 4);
                            gUniforms.weatherMix = Clamp(CWeather::InterpolationValue, 0.0f, 1.0f);
                            return true;
                        });

    // Classic pool pointers. Reads return the live wasm pool object pointer; writes are rejected by WaMapperWrite
    // because replacing a pool pointer at runtime would corrupt the game. Entity handles use WaPlutoResolveHandle.
    wam::RegisterPoolResolver(0xB74490, 4, "CPools::ms_pPedPool",
                              [](uint32_t, uint32_t) { return (void *)&CPools::ms_pPedPool; });
    wam::RegisterPoolResolver(0xB74494, 4, "CPools::ms_pVehiclePool",
                              [](uint32_t, uint32_t) { return (void *)&CPools::ms_pVehiclePool; });
    wam::RegisterPoolResolver(0xB74498, 4, "CPools::ms_pBuildingPool",
                              [](uint32_t, uint32_t) { return (void *)&CPools::ms_pBuildingPool; });
    wam::RegisterPoolResolver(0xB7449C, 4, "CPools::ms_pObjectPool",
                              [](uint32_t, uint32_t) { return (void *)&CPools::ms_pObjectPool; });

    // Starter offset remaps. Most 1.0 fields are layout-identical in this decompilation; these two demonstrate the
    // route and are the classic money/max-health fields.
    WaMapperRegisterOffsetRemap(0xB7CD98, sizeof(CWorld::Players), 0xB8,
                             (uint32_t)((uint8_t *)&CWorld::Players[0].Score - (uint8_t *)&CWorld::Players[0]),
                             4, &CWorld::Players[0], "CWorld::Players[0].Score (offset)");
    WaMapperRegisterOffsetRemap(0xB7CD98, sizeof(CWorld::Players), 0x14F,
                             (uint32_t)((uint8_t *)&CWorld::Players[0].MaxHealth - (uint8_t *)&CWorld::Players[0]),
                             1, &CWorld::Players[0], "CWorld::Players[0].MaxHealth (offset)");

    gUniforms.fov = CDraw::GetFOV();
    gUniforms.aspectRatio = CDraw::GetAspectRatio();
    gUniforms.timecycleR = 1.0f;
    gUniforms.timecycleG = 1.0f;
    gUniforms.timecycleB = 1.0f;
    gUniforms.timecycleA = 1.0f;
    gUniforms.bloomIntensity = 0.0f;
    gUniforms.saturation = 1.0f;
    gUniforms.contrast = 1.0f;
    gUniforms.vibrance = 0.0f;
    gUniforms.gamma = 1.0f;
    gUniforms.temperature = 0.0f;
    gUniforms.vignette = 0.0f;
    gUniforms.hueShift = 0.0f;
    gUniforms.weatherMix = 0.0f;
}

void EnsureInit()
{
    if (gInitialized || gInitializing)
        return;
    gInitializing = true;
    RegisterStarterEntries();
    gInitializing = false;
    gInitialized = true;
}
} // namespace

namespace wam
{
bool RegisterGetSet(uint32_t pcAddr, uint32_t size, const char *name, GetSetGet get, GetSetSet set)
{
    EnsureInit();
    for (const GetSetEntry &entry : gGetSet)
        if (entry.pc == pcAddr && entry.size == size)
            return false;
    gGetSet.push_back(GetSetEntry{pcAddr, size, name ? name : "", std::move(get), std::move(set)});
    return true;
}

bool RegisterPoolResolver(uint32_t pcAddr, uint32_t size, const char *name, PoolResolve resolve)
{
    EnsureInit();
    for (const PoolEntry &entry : gPool)
        if (entry.pc == pcAddr && entry.size == size)
            return false;
    gPool.push_back(PoolEntry{pcAddr, size, name ? name : "", std::move(resolve)});
    return true;
}
} // namespace wam

extern "C" int WaMapperRegisterRaw(uint32_t pcAddr, void *wasmPtr, uint32_t size, const char *name)
{
    EnsureInit();
    if (!wasmPtr || !size)
        return 0;
    for (const RawEntry &entry : gRaw)
        if (entry.pc == pcAddr && entry.size == size && entry.wasm == wasmPtr)
            return 1;
    gRaw.push_back(RawEntry{pcAddr, size, wasmPtr, name ? name : ""});
    return 1;
}

extern "C" int WaMapperRegisterGetSet(uint32_t pcAddr, uint32_t size, const char *name,
                                      int (*get)(uint32_t, uint32_t, uint64_t *),
                                      int (*set)(uint32_t, uint32_t, uint64_t))
{
    if (!get)
        return 0;
    wam::GetSetGet getter = [get](uint32_t address, uint32_t requestSize, uint64_t &out) {
        return get(address, requestSize, &out) != 0;
    };
    wam::GetSetSet setter;
    if (set)
        setter = [set](uint32_t address, uint32_t requestSize, uint64_t value) {
            return set(address, requestSize, value) != 0;
        };
    return wam::RegisterGetSet(pcAddr, size, name, getter, setter) ? 1 : 0;
}

extern "C" int WaMapperRegisterPoolResolver(uint32_t pcAddr, uint32_t size, const char *name,
                                            void *(*resolve)(uint32_t, uint32_t))
{
    if (!resolve)
        return 0;
    wam::PoolResolve fn = [resolve](uint32_t address, uint32_t requestSize) {
        return resolve(address, requestSize);
    };
    return wam::RegisterPoolResolver(pcAddr, size, name, fn) ? 1 : 0;
}

extern "C" int WaMapperRegisterOffsetRemap(uint32_t basePc, uint32_t range, uint32_t pcOffset, uint32_t wasmOffset,
                                          uint32_t size, void *wasmBase, const char *name)
{
    EnsureInit();
    if (!wasmBase || !size)
        return 0;
    for (const OffsetEntry &entry : gOffset)
        if (entry.basePc == basePc && entry.pcOffset == pcOffset && entry.size == size)
            return 1;
    gOffset.push_back(OffsetEntry{basePc, range, pcOffset, wasmOffset, size, wasmBase, name ? name : ""});
    return 1;
}

extern "C" uint64_t WaMapperRead(uint32_t pcAddr, uint32_t size, int *ok)
{
    EnsureInit();
    if (ok)
        *ok = 0;

    if (size != 1 && size != 2 && size != 4 && size != 8)
    {
        LogMiss(pcAddr, size, false);
        return 0;
    }

    if (GetSetEntry *entry = FindGetSet(pcAddr, size))
    {
        uint64_t value = 0;
        if (entry->get && entry->get(pcAddr, size, value))
        {
            if (ok)
                *ok = 1;
            return value;
        }
    }

    if (void *p = ResolveOffset(pcAddr, size))
    {
        uint64_t value = 0;
        std::memcpy(&value, p, size);
        if (ok)
            *ok = 1;
        return value;
    }

    if (void *p = ResolveRaw(pcAddr, size))
    {
        uint64_t value = 0;
        std::memcpy(&value, p, size);
        if (ok)
            *ok = 1;
        return value;
    }

    if (void *p = ResolvePool(pcAddr, size))
    {
        uint64_t value = 0;
        std::memcpy(&value, p, size);
        if (ok)
            *ok = 1;
        return value;
    }

    if (pcAddr >= 0xF0000000u)
    {
        if (void *p = WaPlutoResolveHandle(pcAddr, size))
        {
            uint64_t value = 0;
            std::memcpy(&value, p, size);
            if (ok)
                *ok = 1;
            return value;
        }
    }

    // Explicitly registered raw wasm pointers (memory.strptr). The rest of the wasm heap is not a valid address space
    // for classic PC addresses; unknown addresses fall through to the miss logger.
    if (void *p = ResolveWasmRaw(pcAddr, size))
    {
        uint64_t value = 0;
        std::memcpy(&value, p, size);
        if (ok)
            *ok = 1;
        return value;
    }
    if (void *p = ResolveLiveWasmHeap(pcAddr, size))
    {
        uint64_t value = 0;
        std::memcpy(&value, p, size);
        if (ok)
            *ok = 1;
        return value;
    }

    LogMiss(pcAddr, size, false);
    return 0;
}

extern "C" int WaMapperWrite(uint32_t pcAddr, uint32_t size, uint64_t value)
{
    EnsureInit();
    if (size != 1 && size != 2 && size != 4 && size != 8)
    {
        LogMiss(pcAddr, size, true);
        return 0;
    }

    if (GetSetEntry *entry = FindGetSet(pcAddr, size))
    {
        if (entry->set && entry->set(pcAddr, size, value))
            return 1;
        LogMiss(pcAddr, size, true);
        return 0;
    }

    if (void *p = ResolveOffset(pcAddr, size))
    {
        std::memcpy(p, &value, size);
        return 1;
    }

    if (void *p = ResolveRaw(pcAddr, size))
    {
        std::memcpy(p, &value, size);
        return 1;
    }

    // Pool pointer globals are read-only through the mapper: writing one would replace the live pool object.
    for (const PoolEntry &entry : gPool)
    {
        if (Contains(pcAddr, size, entry.pc, entry.size))
        {
            LogMiss(pcAddr, size, true);
            return 0;
        }
    }

    if (pcAddr >= 0xF0000000u)
    {
        if (void *p = WaPlutoResolveHandle(pcAddr, size))
        {
            std::memcpy(p, &value, size);
            return 1;
        }
    }

    if (void *p = ResolveWasmRaw(pcAddr, size))
    {
        std::memcpy(p, &value, size);
        return 1;
    }
    if (void *p = ResolveLiveWasmHeap(pcAddr, size))
    {
        std::memcpy(p, &value, size);
        return 1;
    }

    LogMiss(pcAddr, size, true);
    return 0;
}

extern "C" void *WaMapperResolve(uint32_t pcAddr, uint32_t size)
{
    EnsureInit();
    if (size != 1 && size != 2 && size != 4 && size != 8)
        size = 1;

    // GET_SET entries have no stable backing store. Fill a per-thread scratch so legacy readers see the value. A write
    // through the returned pointer is not committed; use WaMapperWrite.
    static thread_local uint8_t scratch[8];
    if (GetSetEntry *entry = FindGetSet(pcAddr, size))
    {
        uint64_t value = 0;
        if (entry->get && entry->get(pcAddr, size, value))
        {
            std::memset(scratch, 0, sizeof(scratch));
            std::memcpy(scratch, &value, size);
            return scratch;
        }
    }

    if (void *p = ResolveOffset(pcAddr, size))
        return p;
    if (void *p = ResolveRaw(pcAddr, size))
        return p;
    if (void *p = ResolvePool(pcAddr, size))
        return p;
    if (pcAddr >= 0xF0000000u)
        if (void *p = WaPlutoResolveHandle(pcAddr, size))
            return p;

    if (void *p = ResolveWasmRaw(pcAddr, size))
        return p;
    if (void *p = ResolveLiveWasmHeap(pcAddr, size))
        return p;

    LogMiss(pcAddr, size, false);
    return nullptr;
}

extern "C" void WaMapperLogUnmappedAccess(uint32_t pcAddr, uint32_t size, int isWrite)
{
    EnsureInit();
    LogMiss(pcAddr, size, isWrite != 0);
}

extern "C" void WaMapperDumpMisses(void)
{
    RebuildReport();
    std::fprintf(stderr, "MemoryMapper misses (%zu):\n%s", gMisses.size() + gOffsetMisses.size(), gReport.c_str());
}

extern "C" const char *WaMapperGetMissReport(void)
{
    RebuildReport();
    return gReport.c_str();
}

extern "C" uint32_t WaMapperMissCount(void)
{
    return (uint32_t)(gMisses.size() + gOffsetMisses.size());
}

extern "C" WaShaderUniformState *WaMapperShaderUniforms(void)
{
    EnsureInit();
    return &gUniforms;
}

extern "C" int WaMapperSetShaderUniform(const char *name, float value)
{
    EnsureInit();
    if (!name)
        return 0;
    if (FloatEquals(name, "timecycle_r") || FloatEquals(name, "timecycleR"))
        gUniforms.timecycleR = Clamp(value, 0.0f, 2.0f);
    else if (FloatEquals(name, "timecycle_g") || FloatEquals(name, "timecycleG"))
        gUniforms.timecycleG = Clamp(value, 0.0f, 2.0f);
    else if (FloatEquals(name, "timecycle_b") || FloatEquals(name, "timecycleB"))
        gUniforms.timecycleB = Clamp(value, 0.0f, 2.0f);
    else if (FloatEquals(name, "timecycle_a") || FloatEquals(name, "timecycleA"))
        gUniforms.timecycleA = Clamp(value, 0.0f, 2.0f);
    else if (FloatEquals(name, "bloom") || FloatEquals(name, "bloomIntensity"))
        gUniforms.bloomIntensity = Clamp(value, 0.0f, 4.0f);
    else if (FloatEquals(name, "saturation"))
        gUniforms.saturation = Clamp(value, 0.0f, 2.0f);
    else if (FloatEquals(name, "contrast"))
        gUniforms.contrast = Clamp(value, 0.5f, 2.0f);
    else if (FloatEquals(name, "vibrance"))
        gUniforms.vibrance = Clamp(value, 0.0f, 1.5f);
    else if (FloatEquals(name, "gamma"))
        gUniforms.gamma = Clamp(value, 0.5f, 2.5f);
    else if (FloatEquals(name, "temperature") || FloatEquals(name, "warmth"))
        gUniforms.temperature = Clamp(value, -1.0f, 1.0f);
    else if (FloatEquals(name, "vignette"))
        gUniforms.vignette = Clamp(value, 0.0f, 1.0f);
    else if (FloatEquals(name, "hue") || FloatEquals(name, "hueShift"))
        gUniforms.hueShift = Clamp(value, -180.0f, 180.0f);
    else if (FloatEquals(name, "fov"))
        gUniforms.fov = Clamp(value, 10.0f, 120.0f);
    else if (FloatEquals(name, "aspect") || FloatEquals(name, "aspectRatio"))
        gUniforms.aspectRatio = Clamp(value, 0.5f, 3.5f);
    else if (FloatEquals(name, "weather") || FloatEquals(name, "weatherMix"))
        gUniforms.weatherMix = Clamp(value, 0.0f, 1.0f);
    else
    {
        for (int i = 0; i < 8; ++i)
        {
            char key[16];
            std::snprintf(key, sizeof(key), "extra%d", i);
            if (FloatEquals(name, key))
            {
                gUniforms.extra[i] = value;
                return 1;
            }
        }
        return 0;
    }
    return 1;
}

extern "C" void WaMapperRegisterWasmPointer(uint32_t address, uint32_t size)
{
    EnsureInit();
    if (!address || !size)
        return;
    for (const WasmRange &range : gWasmRanges)
        if (range.address == address && range.size == size)
            return;
    // memory.strptr() on changing Lua strings used to append one range per call. Keep a fixed ring of the most recent
    // registrations so the table cannot grow for the whole session (older pointers fall through to the normal live
    // wasm-heap range or the miss log).
    const size_t kMaxWasmRanges = 1024;
    static size_t nextRange;
    if (gWasmRanges.size() < kMaxWasmRanges)
    {
        gWasmRanges.push_back(WasmRange{address, size});
        return;
    }
    gWasmRanges[nextRange] = WasmRange{address, size};
    nextRange = (nextRange + 1) % kMaxWasmRanges;
}

extern "C" void WaMapperLogOffsetMiss(const char *baseType, uint32_t offset)
{
    EnsureInit();
    LogOffsetMiss(baseType, offset);
}

extern "C" void WaMapperInit(void)
{
    EnsureInit();
}

// Gravity override. The original path is used while the classic value is untouched; a script write to 0x863984
// changes gGravity and this wrapper applies it without touching src/.
extern "C" void __real__ZN9CPhysical12ApplyGravityEv(CPhysical *self);

extern "C" void __wrap__ZN9CPhysical12ApplyGravityEv(CPhysical *self)
{
    if (!self || std::fabs(gGravity - 0.008f) < 1e-6f)
    {
        __real__ZN9CPhysical12ApplyGravityEv(self);
        return;
    }

    if (self->m_nPhysicalFlags.bDoGravity && !self->m_nPhysicalFlags.bDoorPhysics)
    {
        if (self->m_nPhysicalFlags.bHangingPhysics)
        {
            CVector vecGrav(0.0f, 0.0f, CTimer::GetTimeStep() * self->m_fMass * -gGravity);
            CVector vecPos = Multiply3x3(self->GetMatrix(), self->m_vecCOM);
            self->ApplyForce(vecGrav, vecPos, true);
        }
        else if (self->GetUsesCollision())
        {
            self->m_vecMoveSpeed.z -= CTimer::GetTimeStep() * gGravity;
        }
    }
}


