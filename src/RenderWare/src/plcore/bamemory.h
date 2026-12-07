#pragma once

#include <rwcore.h>

/* functions (defined in bamemory.c); the rest are declared in rwplcore.h */
void _rwFreeListEnable(RwBool enabled);

void *_rwFreeListAllocReal(RwFreeList *freeList, RwUInt32 hint);

RwFreeList *_rwFreeListFreeReal(RwFreeList *freeList, void *entry);

RwBool _rwMemoryOpen(const RwMemoryFunctions *memFuncs);

void _rwMemoryClose(void);
