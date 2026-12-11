// Core companion opcodes. These are the stock commands most often paired with memory patches in CLEO-era mods; the
// Lua bridge resolves ped/car handles and passes live pointers here. 0A8C/0A8D deliberately live on the unified mapper,
// never on raw wasm pointers.
#include "OpcodeBridge.h"
#include "MemoryMapper.h"

#include "Core/Clock.h"
#include "Core/World.h"
#include "Peds/Ped.h"
#include "Renderer/weather.h"
#include "Vehicles/Vehicle.h"

extern bool gPlayerPedVisible;

extern "C" void WaOpcode00BF(int *hours, int *minutes)
{
    if (hours)
        *hours = CClock::GetGameClockHours();
    if (minutes)
        *minutes = CClock::GetGameClockMinutes();
}

extern "C" void WaOpcode00C0(int hours, int minutes)
{
    CClock::SetGameClock((uint8)(hours % 24), (uint8)(minutes % 60), 0);
}

extern "C" void WaOpcode01B6(int weather)
{
    CWeather::ForceWeatherNow((Int16)weather);
}

extern "C" void WaOpcode0337(void *ped, int visible)
{
    CPed *p = (CPed *)ped;
    if (!p)
        return;
    if (p == (CPed *)FindPlayerPed())
        gPlayerPedVisible = visible != 0;
    p->m_nFlags.bIsVisible = visible != 0;
}

extern "C" void WaOpcode00AA(void *vehicle, float *x, float *y, float *z)
{
    CVehicle *v = (CVehicle *)vehicle;
    if (!v)
        return;
    const CVector &pos = v->GetPosition();
    if (x)
        *x = pos.x;
    if (y)
        *y = pos.y;
    if (z)
        *z = pos.z;
}

extern "C" int WaOpcode02E0(void *ped)
{
    CPed *p = (CPed *)ped;
    return p && p->m_nPedFlags.bFiringWeapon ? 1 : 0;
}

extern "C" int WaOpcode0A8C(uint32_t address, uint32_t size, uint64_t value)
{
    return WaMapperWrite(address, size, value);
}

extern "C" uint64_t WaOpcode0A8D(uint32_t address, uint32_t size, int *ok)
{
    return WaMapperRead(address, size, ok);
}

