// Unified memory-address mapper for the WebAndreas MoonLoader (PlutoLoader) runtime.
//
// Classic GTA:SA 1.0 US code addresses are not valid pointers in wasm. Every read/write from Lua, 0A8C/0A8D, or a port
// helper goes through this table, which translates a classic PC address into a live WebAndreas address (or a getter/
// setter pair when a write needs to update game state). The C ABI at the bottom is what the C++98 game/platform code
// calls; the C++20 side (MemoryMapper.cpp) owns the registry and the lambdas.
//
// Adding an address:
//   1. Find the classic PC address (gta-reversed StaticRef or the gtamods memory list).
//   2. If it maps to a public static/global here, call WaMapperRegisterRaw (or REGISTER_RAW below).
//   3. If a write needs a side effect (clamping, ForceWeatherNow, a shader uniform), register a GET_SET lambda.
//   4. If it is a pool/entity pointer, register a POOL_RESOLVER.
//   5. If the field's wasm offset differs from the PC offset, register an OFFSET_REMAP.
// Misses are deduplicated and reported by dumpMapperMisses()/WaMapperDumpMisses().
#pragma once

#include <stdint.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

enum WaRouteType
{
    WA_ROUTE_RAW_PTR = 0,
    WA_ROUTE_GET_SET = 1,
    WA_ROUTE_POOL_RESOLVER = 2,
    WA_ROUTE_OFFSET_REMAP = 3
};

// Clean, renderer-facing state. No opcode or memory write may issue GPU commands; they only update this struct.
typedef struct WaShaderUniformState
{
    float timecycleR, timecycleG, timecycleB, timecycleA;
    float bloomIntensity;
    float saturation;
    float contrast;
    float vibrance;
    float gamma;
    float temperature;
    float vignette;
    float hueShift;
    float fov;
    float aspectRatio;
    float weatherMix;
    float extra[8];
} WaShaderUniformState;

// Returns non-zero on success.
int WaMapperRegisterRaw(uint32_t pcAddr, void *wasmPtr, uint32_t size, const char *name);
int WaMapperRegisterGetSet(uint32_t pcAddr, uint32_t size, const char *name,
                           int (*get)(uint32_t address, uint32_t size, uint64_t *out),
                           int (*set)(uint32_t address, uint32_t size, uint64_t value));
int WaMapperRegisterPoolResolver(uint32_t pcAddr, uint32_t size, const char *name,
                                 void *(*resolve)(uint32_t address, uint32_t size));
int WaMapperRegisterOffsetRemap(uint32_t basePc, uint32_t range, uint32_t pcOffset, uint32_t wasmOffset,
                                uint32_t size, void *wasmBase, const char *name);

// size is 1, 2, 4 or 8. Read returns zero and sets ok=0 on a miss; Write returns 0 on a miss. Both log the miss once.
uint64_t WaMapperRead(uint32_t pcAddr, uint32_t size, int *ok);
int WaMapperWrite(uint32_t pcAddr, uint32_t size, uint64_t value);
// Explicit LogUnmappedAccess helper for clients that want to report an unknown field manually.
void WaMapperLogUnmappedAccess(uint32_t pcAddr, uint32_t size, int isWrite);
// Resolve is for legacy code that needs a pointer (handles included). GET_SET entries return a scratch buffer, so
// writing through it will not trigger the setter; use WaMapperWrite for writes.
void *WaMapperResolve(uint32_t pcAddr, uint32_t size);

// Deduplicated miss report. Dump prints the live report to the page/console; Get returns a stable C string.
void WaMapperDumpMisses(void);
const char *WaMapperGetMissReport(void);
uint32_t WaMapperMissCount(void);

// Renderer-facing state. The renderer reads this per frame; scripts only write it through setShaderUniform.
WaShaderUniformState *WaMapperShaderUniforms(void);
int WaMapperSetShaderUniform(const char *name, float value);

// Raw wasm pointers from memory.strptr() are registered explicitly; the mapper does not treat the whole wasm heap as
// a valid PC-address range, so unmapped classic addresses return safe fallbacks.
void WaMapperRegisterWasmPointer(uint32_t address, uint32_t size);

// Offset-miss logging used by POOL_RESOLVER/OFFSET_REMAP clients when a field is unknown.
void WaMapperLogOffsetMiss(const char *baseType, uint32_t offset);

void WaMapperInit(void);

// Implemented in web_moonloader.cpp: entity handles are the port's pool resolver (0xF0000000+ stride 0x10000).
void *WaPlutoResolveHandle(uint32_t address, uint32_t size);
uint32_t WaPlutoHandleForPed(void *ped);
uint32_t WaPlutoHandleForVehicle(void *vehicle);
void *WaPlutoPedFromHandle(uint32_t handle);
void *WaPlutoVehicleFromHandle(uint32_t handle);

#ifdef __cplusplus
}
#endif

#ifdef __cplusplus
#include <cstring>
#include <type_traits>

template <typename T>
T Read(uint32_t pcAddr)
{
    static_assert(std::is_arithmetic<T>::value, "Read<T> requires an arithmetic type");
    int ok = 0;
    uint64_t raw = WaMapperRead(pcAddr, (uint32_t)sizeof(T), &ok);
    if (!ok)
        return T();
    T value;
    std::memcpy(&value, &raw, sizeof(T));
    return value;
}

template <typename T>
bool Write(uint32_t pcAddr, T value)
{
    static_assert(std::is_arithmetic<T>::value, "Write<T> requires an arithmetic type");
    uint64_t raw = 0;
    std::memcpy(&raw, &value, sizeof(T));
    return WaMapperWrite(pcAddr, (uint32_t)sizeof(T), raw) != 0;
}

// Sized byte-width helpers used by 0A8C/0A8D and the Lua bridge.
inline uint64_t ReadBytes(uint32_t pcAddr, uint8_t size, bool *ok = nullptr)
{
    int good = 0;
    const uint64_t value = WaMapperRead(pcAddr, size, &good);
    if (ok)
        *ok = good != 0;
    return good ? value : 0;
}

inline bool WriteBytes(uint32_t pcAddr, uint8_t size, uint32_t value)
{
    return WaMapperWrite(pcAddr, size, value) != 0;
}

inline bool WriteBytes64(uint32_t pcAddr, uint8_t size, uint64_t value)
{
    return WaMapperWrite(pcAddr, size, value) != 0;
}

#if __cplusplus >= 201103L
#include <functional>

namespace wam
{
using GetSetGet = std::function<bool(uint32_t, uint32_t, uint64_t &)>;
using GetSetSet = std::function<bool(uint32_t, uint32_t, uint64_t)>;
using PoolResolve = std::function<void *(uint32_t, uint32_t)>;

bool RegisterGetSet(uint32_t pcAddr, uint32_t size, const char *name, GetSetGet get, GetSetSet set);
bool RegisterPoolResolver(uint32_t pcAddr, uint32_t size, const char *name, PoolResolve resolve);
}
#endif
#endif
