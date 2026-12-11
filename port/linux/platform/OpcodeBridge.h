// Companion opcode handlers used by the Lua runOpcode bridge. The C ABI keeps this C++20 file independent from the
// C++98 MoonLoader runtime; the Lua side resolves handles and calls these with live game pointers.
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

void WaOpcode00BF(int *hours, int *minutes);
void WaOpcode00C0(int hours, int minutes);
void WaOpcode01B6(int weather);
void WaOpcode0337(void *ped, int visible);
void WaOpcode00AA(void *vehicle, float *x, float *y, float *z);
int WaOpcode02E0(void *ped);

// CLEO memory opcodes implemented on top of the unified mapper.
int WaOpcode0A8C(uint32_t address, uint32_t size, uint64_t value);
uint64_t WaOpcode0A8D(uint32_t address, uint32_t size, int *ok);

#ifdef __cplusplus
}
#endif
