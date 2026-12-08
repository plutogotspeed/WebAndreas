#pragma once

#include <rwcore.h>
#include <rpworld.h>
#include <rpskin.h>
#include <rphanim.h>

/* functions (defined in x86matbl.c) that other files use, not in the SDK's headers */
RwMatrix *_rpSkinPrepareAtomicMatrix(RpAtomic *atomic, RpSkin *skin, RpHAnimHierarchy *hierarchy);
