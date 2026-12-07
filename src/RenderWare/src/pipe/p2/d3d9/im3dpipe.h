#pragma once

#include <rwcore.h>

/* functions (defined in im3dpipe.c) */
RwBool _rwIm3DCreatePlatformTransformPipeline(RxPipeline **globalPipe);
RwBool _rwIm3DCreatePlatformRenderPipelines(rwIm3DRenderPipelines *globalPipes);
void _rwIm3DDestroyPlatformTransformPipeline(RxPipeline **globalPipe);
void _rwIm3DDestroyPlatformRenderPipelines(rwIm3DRenderPipelines *globalPipes);
