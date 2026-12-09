// Generated-address translation table for the MoonLoader-compatible runtime.
//
// gta-reversed's StaticRefs name the original PC address of each global. The matching public static member in this
// decompilation is the storage the script should actually see; this translation unit includes the headers for those
// members and registers each pair. The two .inc files are generated from gta-reversed and the headers in src/Game.
#include <stdint.h>
#include <stddef.h>

#include "moonloader_addresses_includes.inc"

extern "C" bool PortMoonLoaderMapAddressExternal(uintptr_t original, void *wasm, size_t size);

void MoonMapGeneratedAddresses()
{
#include "moonloader_addresses.inc"
}
