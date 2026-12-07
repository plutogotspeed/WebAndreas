#include "d3d9rendst.h"
#include "../common/barwtyp.h"
#include "d3d9raster.h"

#include <string.h>

/* The numbers left in this file: MXCSR's flush-to-zero bit (0x8000), the matrix free list's 15 entries a block and
   16-byte alignment, the depth buffer's 16 or 32 bits a pixel, a D3DMATRIX's row 3 (the position), the vertex
   declaration cache's growth by 16 and a frustum's 6 planes (#4452) */

/* The file's RCS id, which the exe holds with these bytes */
static const char rcsid[] = "@@@@(#)$Id: //RenderWare/RW36Active/rwsdk/driver/d3d9/d3d9device.c#3 $";

/* The D3D9 driver's device (the SDK's driver/d3d9/d3d9device.obj in rwcore.lib, stamped 48 build 9044, which has the
   game's bytes from 7f5ef0 to 7fae3f). Android's driver is OpenGL, so only RenderWare's names carry over: the names of
   functions and globals here are the SDK object's symbols, and the bodies come from the asm. The SDK's headers don't
   have the device's own structures, so their names are ours.

   The game has the SDK's _rwD3D9IndexBuffer32bitsCreate (7faa00) but not its RwD3D9IndexBufferCreate, as the game has its
   own (4c9970) */

#define MAX_RENDER_TARGETS 4 /* CurrentRenderSurface's entries */
#define MAX_VERTEX_STREAMS 4 /* LastVertexStreamUsed's entries, of which RWD3D9_MAX_VERTEX_STREAMS are set */
#define MAX_TRANSFORMS 260 /* D3DTS_WORLD + 4 */

/* A float's bits, to compare two without the FPU */
#define FLOATASINT(f) (*(const RwInt32 *)&(f))

/* A display mode the adapter has (DisplayModes' entries, 0x14 bytes) */
typedef struct _rwD3D9DisplayMode _rwD3D9DisplayMode;

struct _rwD3D9DisplayMode
{
    D3DDISPLAYMODE mode;
    RwInt32 flags; /* RwVideoModeFlag */
};

/* A vertex declaration the driver created (VertexDeclarations' entries, 0xc bytes), kept to give the same one back */
typedef struct _rwD3D9VertexDeclarationItem _rwD3D9VertexDeclarationItem;

struct _rwD3D9VertexDeclarationItem
{
    LPDIRECT3DVERTEXDECLARATION9 vertexdeclaration;
    RwUInt32 numElements;
    D3DVERTEXELEMENT9 *elements;
};

/* A light as last set (LightsCache's entries, 0x6c bytes) */
typedef struct _rwD3D9LightCacheEntry _rwD3D9LightCacheEntry;

struct _rwD3D9LightCacheEntry
{
    D3DLIGHT9 light;
    RwBool enabled;
};

/* The game calls this when the device has been reset (D3D9RestoreDeviceCallback) */
typedef void (*rwD3D9DeviceRestoreCallBack)(void);

/* xmmintrin.h's, which this compiler has as intrinsics but not the header */
unsigned int __cdecl _mm_getcsr(void);
void __cdecl _mm_setcsr(unsigned int csr);
#pragma intrinsic(_mm_getcsr, _mm_setcsr)

/* From the rest of the driver and RenderWare's core */
#include "d3d9vertexbuffer.h"
#include "d3d92drend.h"
#include "d3d9convrt.h"
#include "d3d9texdic.h"
#include "../common/cpuext.h"
#include "../../src/plcore/bamatrix.h"
#include "../../src/plcore/bavector.h"
#include "../common/ssematml.h"
#include "nodeD3D9SubmitNoLight.h"
#include "../common/portcpu.h"

/* Defined further down */
RwBool _rwD3D9CameraBeginUpdate(void *out, void *cameraIn, RwInt32 in);
RwBool _rwD3D9CameraEndUpdate(void *out, void *inOut, RwInt32 in);
RwBool _rwD3D9CameraClear(void *camera, void *color, RwInt32 clearFlags);
RwBool _rwD3D9RasterShowRaster(void *raster, void *inOut, RwInt32 flags);
RwBool _rwD3D9LightsEqual(const D3DLIGHT9 *light0, const D3DLIGHT9 *light1);
static void D3D9SetPresentParameters(const D3DDISPLAYMODE *mode, RwUInt32 flags, D3DFORMAT adapterFormat);


/* Globals defined in the SDK's object, declared here in the order the file had them (the ones with a value are defined
   below, in the order of the file's .data) */

extern D3DDEVTYPE _RwD3DAdapterType;
extern RwUInt32 _rwD3D9LastFVFUsed;
extern void *_rwD3D9LastVertexDeclarationUsed;
extern void *_rwD3D9LastVertexShaderUsed;
extern void *_rwD3D9LastPixelShaderUsed;
extern void *_rwD3D9LastIndexBufferUsed;
extern D3DMATRIX _RwD3D9D3D9ProjTransform;
extern HWND WindowHandle;
extern LPDIRECT3D9 _RwDirect3DObject;
extern RwUInt32 _RwD3DAdapterIndex;
extern LPDIRECT3DSURFACE9 _RwD3D9DepthStencilSurface;
extern LPDIRECT3DSURFACE9 _RwD3D9RenderSurface;
extern const D3DMATRIX *_RwD3D9ActiveViewProjTransform;
extern RwBool _rwD3D9CPUSupportsMMX;
extern RwBool _rwD3D9CPUSupportsSSE;
extern RwBool _rwD3D9CPUSupportsSSE2;
extern RwBool _rwD3D9CPUSupports3DNow;

/* The file's commons, its globals with no value, which the linker lays out after every file's .bss (c9bc80-c9c078),
   in this order: the SDK object's symbol table has them in reverse, ahead of the .data's first, as it has the file's
   other globals */
D3DMATRIX _RwD3D9D3D9ViewTransform;
RwRwDeviceGlobals dgGGlobals;
_rwD3D9AdapterInformation _RwD3D9AdapterInformation;
RwUInt32 _RwD3D9ZBufferDepth;
D3DCAPS9 _RwD3D9DeviceCaps;
D3DPRESENT_PARAMETERS Present;

/* The file's .data (8e2418-8e2510) is the SDK object's, in its order: AmbientSaturated (D3D9lights.c's extern),
   the adapter type, the statics below, the last-used caches and the projection transform, then the functions' statics */
RwRGBAReal AmbientSaturated = {0.0f, 0.0f, 0.0f, 1.0f};

D3DDEVTYPE _RwD3DAdapterType = D3DDEVTYPE_HAL;

/* Static, as in the SDK's object */
static RwUInt32 MaxMultisamplingLevels = 1;
static RwUInt32 SelectedMultisamplingLevels = 1;
static RwUInt32 MaxMultisamplingLevelsNonMask = 1;
static RwUInt32 SelectedMultisamplingLevelsNonMask = 1;
static RwUInt32 FullScreenRefreshRateInHz = 0xffffffff;

RwUInt32 _rwD3D9LastFVFUsed = 0xffffffff;
void *_rwD3D9LastVertexDeclarationUsed = (void *)0xffffffff;
void *_rwD3D9LastVertexShaderUsed = (void *)0xffffffff;
void *_rwD3D9LastPixelShaderUsed = (void *)0xffffffff;
void *_rwD3D9LastIndexBufferUsed = (void *)0xffffffff;

D3DMATRIX _RwD3D9D3D9ProjTransform = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                      0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};

/* The back buffer formats the adapter's modes are counted and listed for */
#define D3D9NUMBACKBUFFERFORMATS 3 /* real name unknown */
static const D3DFORMAT BackBufferFormats[D3D9NUMBACKBUFFERFORMATS] = {D3DFMT_R5G6B5, D3DFMT_X8R8G8B8, D3DFMT_A2R10G10B10};

/* 16-byte aligned, as at 8847a0 (a D3DXMATRIXA16 in the SDK, probably): cl gives the functions that use it an ebp frame,
   as the original has */
static const __declspec(align(16)) D3DMATRIX IdentityMatrix = {1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f,
                                         0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};

static D3DDISPLAYMODE DesktopDisplayMode;
static RxD3D9VertexStream LastVertexStreamUsed[MAX_VERTEX_STREAMS];
static RwInt32 _RwD3D9CurrentModeIndex;

/* The rest of the file's .bss (c97c1c-c980b4), with the globals declared above defined among the statics: set to 0,
   as the original's .bss has them in this order after the three above, which VC6 gives only to definitions with an
   initialiser (symptom 2026-11-19-2241) */
HWND WindowHandle = NULL;
LPDIRECT3D9 _RwDirect3DObject = NULL;
RwUInt32 _RwD3DAdapterIndex = 0;
LPDIRECT3DDEVICE9 _RwD3DDevice = NULL;
LPDIRECT3DSURFACE9 _RwD3D9DepthStencilSurface = NULL;
LPDIRECT3DSURFACE9 _RwD3D9RenderSurface = NULL;
static RwBool NeedToCopyFromBackBuffer = FALSE;
static RwBool SystemStarted = FALSE;
static RwBool _RwHasStencilBuffer = FALSE;
static RwInt32 NumDisplayModes = 0;
static RwUInt32 StencilClearValue = 0;
static _rwD3D9DisplayMode *DisplayModes = NULL;
static RwBool EnableMultithreadSafe = FALSE;
static RwBool EnableSoftwareVertexProcessing = FALSE;
static RwBool InsideScene = FALSE;
static RwUInt32 NumVertexDeclarations = 0;
static RwUInt32 MaxVertexDeclarations = 0;
static _rwD3D9VertexDeclarationItem *VertexDeclarations = NULL;
const D3DMATRIX *_RwD3D9ActiveViewProjTransform = NULL;
static RwBool LastWorldMatrixUsedIdentity = FALSE;
static D3DMATRIX *LastMatrixUsed[MAX_TRANSFORMS] = {0};
static RwFreeList *MatrixFreeList = NULL;
static RwInt32 MaxNumLights = 0;
static _rwD3D9LightCacheEntry *LightsCache = NULL;
static LPDIRECT3DSURFACE9 CurrentDepthStencilSurface = NULL;
static LPDIRECT3DSURFACE9 CurrentRenderSurface[MAX_RENDER_TARGETS] = {0};
RwBool _rwD3D9CPUSupportsMMX = FALSE;
RwBool _rwD3D9CPUSupportsSSE = FALSE;
RwBool _rwD3D9CPUSupportsSSE2 = FALSE;
RwBool _rwD3D9CPUSupports3DNow = FALSE;
static rwD3D9DeviceRestoreCallBack D3D9RestoreDeviceCallback = NULL;

void
_rwD3D9SetDepthStencilSurface(void *surface)
{
    if (CurrentDepthStencilSurface != surface)
    {
        CurrentDepthStencilSurface = surface;

        IDirect3DDevice9_SetDepthStencilSurface(_RwD3DDevice, surface);
    }
}

RwBool
_rwD3D9SetRenderTarget(RwUInt32 index, void *surface)
{
    if (CurrentRenderSurface[index] != surface)
    {
        CurrentRenderSurface[index] = surface;

        return SUCCEEDED(IDirect3DDevice9_SetRenderTarget(_RwD3DDevice, index, surface));
    }

    return TRUE;
}

RwBool
_rwDeviceRegisterPlugin(void)
{
    return _rwD3D9RasterPluginAttach();
}

/* D3D9System and the requests it hands to helpers come here, ahead of the statics they call: the SDK's object has
   D3D9System straight after _rwDeviceRegisterPlugin, followed by the statics it calls out of line in their order here
   (D3D9ClearCacheShaders, D3D9ClearCacheMatrix, D3D9CalculateMaxMultisamplingLevels, ...). Defined below its caller,
   each of those is a call where VC6 runs out of inlining for D3D9System, as in the original */
static void D3D9ClearCacheShaders(void);
static void D3D9ClearCacheMatrix(void);
static void D3D9ClearCacheLights(void);
static void D3D9CalculateMaxMultisamplingLevels(void);
static RwBool D3D9DeviceSystemStop(void *out, void *inOut, RwInt32 in);
static RwBool D3D9DeviceSystemStandards(void *out, void *inOut, RwInt32 numStandardsFunctions);
static RwInt32 D3D9FormatDepth(D3DFORMAT format);
static RwInt32 D3D9FormatRasterFormat(D3DFORMAT format);
static void D3D9CreateDisplayModesList(void);

/* rwDEVICESYSTEMOPEN, START, CLOSE and FOCUS are helpers like D3D9DeviceSystemStop and D3D9DeviceSystemStandards, which
   the SDK's object has out of line; these four are inlined into D3D9System, so it has no copy of them and their names
   are ours. Without them VC6 inlines D3D9CalculateMaxMultisamplingLevels for rwDEVICESYSTEMOPEN, and D3D9ClearCacheShaders
   and D3D9ClearCacheMatrix for START, where the original calls them */
static RwBool
D3D9DeviceSystemOpen(void *out __RWUNUSED__, void *inOut __RWUNUSED__, RwInt32 in __RWUNUSED__)
{
    RwUInt32 numAdapters;
    RwInt32 format;

    WindowHandle = (HWND)((RwEngineOpenParams *)inOut)->displayID;

    _RwDirect3DObject = Direct3DCreate9(D3D_SDK_VERSION);

    if (_RwDirect3DObject == NULL)
    {
        return FALSE;
    }

    rwstrcpy(_RwD3D9AdapterInformation.name, RWSTRING("D3D9"));

    numAdapters = IDirect3D9_GetAdapterCount(_RwDirect3DObject);

    _RwD3DAdapterIndex = 0;
    _RwD3DAdapterType = D3DDEVTYPE_HAL;

    while (_RwD3DAdapterIndex < numAdapters)
    {
        if (SUCCEEDED(IDirect3D9_GetDeviceCaps(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                               &_RwD3D9DeviceCaps)))
        {
            break;
        }

        _RwD3DAdapterIndex++;
    }

    if (_RwD3DAdapterIndex >= numAdapters)
    {
        IDirect3D9_Release(_RwDirect3DObject);
        _RwDirect3DObject = NULL;

        return FALSE;
    }

    _RwD3D9AdapterInformation.modeCount = 0;

    for (format = 0; format < D3D9NUMBACKBUFFERFORMATS; format++)
    {
        _RwD3D9AdapterInformation.modeCount +=
            IDirect3D9_GetAdapterModeCount(_RwDirect3DObject, _RwD3DAdapterIndex, BackBufferFormats[format]);
    }

    IDirect3D9_GetAdapterDisplayMode(_RwDirect3DObject, _RwD3DAdapterIndex, &_RwD3D9AdapterInformation.mode);

    _RwD3D9AdapterInformation.colorDepth = D3D9FormatDepth(_RwD3D9AdapterInformation.mode.Format);
    _RwD3D9AdapterInformation.flags = 0;

    DesktopDisplayMode = _RwD3D9AdapterInformation.mode;

    _RwD3D9CurrentModeIndex = 0;

    D3D9CalculateMaxMultisamplingLevels();

    _rwD3D9CPUSupportsMMX = _rwCPUHaveMMX();
    _rwD3D9CPUSupportsSSE = _rwCPUHaveSSE();
    _rwD3D9CPUSupportsSSE2 = _rwCPUHaveSSE2();
    _rwD3D9CPUSupports3DNow = _rwCPUHave3DNow();

    return TRUE;
}

static RwBool
D3D9DeviceSystemStart(void *out __RWUNUSED__, void *inOut __RWUNUSED__, RwInt32 in __RWUNUSED__)
{
    D3DDISPLAYMODE adapterDisplayMode;
    RwUInt32 behaviorFlags;

    IDirect3D9_GetAdapterDisplayMode(_RwDirect3DObject, _RwD3DAdapterIndex, &adapterDisplayMode);

    memset(&Present, 0, sizeof(Present));

    D3D9SetPresentParameters(&_RwD3D9AdapterInformation.mode, _RwD3D9AdapterInformation.flags,
                             adapterDisplayMode.Format);

    Present.hDeviceWindow = WindowHandle;
    Present.Flags = 0;

    IDirect3D9_GetDeviceCaps(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, &_RwD3D9DeviceCaps);

    behaviorFlags = 0;

    if (EnableMultithreadSafe)
    {
        behaviorFlags = D3DCREATE_MULTITHREADED;
    }

    if (EnableSoftwareVertexProcessing)
    {
        behaviorFlags |= D3DCREATE_SOFTWARE_VERTEXPROCESSING;

        _RwD3D9DeviceCaps.DevCaps &= ~D3DDEVCAPS_HWTRANSFORMANDLIGHT;
        _RwD3D9DeviceCaps.DeclTypes = 0;
    }
    else if (_RwD3D9DeviceCaps.DevCaps & D3DDEVCAPS_HWTRANSFORMANDLIGHT)
    {
        if (_RwD3D9DeviceCaps.DevCaps & D3DDEVCAPS_PUREDEVICE)
        {
            behaviorFlags |= D3DCREATE_HARDWARE_VERTEXPROCESSING | D3DCREATE_PUREDEVICE;
        }
        else
        {
            behaviorFlags |= D3DCREATE_HARDWARE_VERTEXPROCESSING;
        }
    }
    else
    {
        behaviorFlags |= D3DCREATE_SOFTWARE_VERTEXPROCESSING;
    }

    if (FAILED(IDirect3D9_CreateDevice(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, WindowHandle,
                                       behaviorFlags, &Present, &_RwD3DDevice)))
    {
        return FALSE;
    }

    if (WindowHandle != NULL)
    {
        RECT rect;

        GetClientRect(WindowHandle, &rect);

        _RwD3D9AdapterInformation.mode.Width = rect.right;
        _RwD3D9AdapterInformation.mode.Height = rect.bottom;
    }

    IDirect3DDevice9_GetRenderTarget(_RwD3DDevice, 0, &_RwD3D9RenderSurface);
    IDirect3DSurface9_Release(_RwD3D9RenderSurface);

    IDirect3DDevice9_GetDepthStencilSurface(_RwD3DDevice, &_RwD3D9DepthStencilSurface);
    IDirect3DSurface9_Release(_RwD3D9DepthStencilSurface);

    CurrentDepthStencilSurface = NULL;
    memset(CurrentRenderSurface, 0, sizeof(CurrentRenderSurface));

    D3D9ClearCacheShaders();
    D3D9ClearCacheMatrix();
    D3D9ClearCacheLights();

    _rwD3D9RasterOpen();
    _rwD3D9Im2DRenderOpen();
    _rwD3D9RenderStateOpen();
    _rwD3D9VertexBufferManagerOpen();

    return TRUE;
}

static RwBool
D3D9DeviceSystemClose(void *out __RWUNUSED__, void *inOut __RWUNUSED__, RwInt32 in __RWUNUSED__)
{
    if (DisplayModes != NULL)
    {
        RwFree(DisplayModes);
        DisplayModes = NULL;
        NumDisplayModes = 0;
    }

    if (_RwDirect3DObject != NULL)
    {
        IDirect3D9_Release(_RwDirect3DObject);
        _RwDirect3DObject = NULL;
    }

    return TRUE;
}

static RwBool
D3D9DeviceSystemFocus(void *out __RWUNUSED__, void *inOut __RWUNUSED__, RwInt32 in __RWUNUSED__)
{
    if (_RwD3DDevice != NULL)
    {
        if (!Present.Windowed)
        {
            if (in)
            {
                ShowWindow(WindowHandle, SW_RESTORE);
            }
            else
            {
                ShowWindow(WindowHandle, SW_HIDE);
            }
        }

        return TRUE;
    }

    return FALSE;
}

/* rwDEVICESYSTEMSTART's result is stored in SystemStarted here, as the original sets it from the value it returns (the
   same eax) on both paths. behaviorFlags cleared before the multithread test gives the original's xor, cmp, je and
   mov eax, 4, where an if/else of the two stores came out as neg, sbb, and */
static RwBool
D3D9System(RwInt32 request, void *out, void *inOut, RwInt32 in)
{
    switch (request)
    {
    case rwDEVICESYSTEMUSEMODE:
        if (!SystemStarted && in >= 0 && in < NumDisplayModes)
        {
            _RwD3D9CurrentModeIndex = in;

            _RwD3D9AdapterInformation.mode = DisplayModes[in].mode;
            _RwD3D9AdapterInformation.flags = DisplayModes[in].flags;
            _RwD3D9AdapterInformation.colorDepth = D3D9FormatDepth(DisplayModes[in].mode.Format);

            D3D9CalculateMaxMultisamplingLevels();

            return TRUE;
        }
        return FALSE;

    case rwDEVICESYSTEMGETNUMMODES:
        if (DisplayModes == NULL)
        {
            D3D9CreateDisplayModesList();
        }

        *((RwInt32 *)out) = NumDisplayModes;

        return TRUE;

    case rwDEVICESYSTEMGETMODEINFO:
    {
        RwVideoMode *videoMode = (RwVideoMode *)out;

        if (DisplayModes == NULL)
        {
            D3D9CreateDisplayModesList();
        }

        if (in >= 0 && in < NumDisplayModes)
        {
            videoMode->width = DisplayModes[in].mode.Width;
            videoMode->height = DisplayModes[in].mode.Height;
            videoMode->depth = D3D9FormatDepth(DisplayModes[in].mode.Format);
            videoMode->flags = (RwVideoModeFlag)DisplayModes[in].flags;
            videoMode->refRate = DisplayModes[in].mode.RefreshRate;
            videoMode->format = D3D9FormatRasterFormat(DisplayModes[in].mode.Format);

            return TRUE;
        }
        break;
    }

    case rwDEVICESYSTEMGETMODE:
        *((RwInt32 *)out) = _RwD3D9CurrentModeIndex;

        return TRUE;

    case rwDEVICESYSTEMFOCUS:
        return D3D9DeviceSystemFocus(out, inOut, in);

    case rwDEVICESYSTEMREGISTER:
        *((RwDevice *)out) = *_rwDeviceGetHandle();
        dgGGlobals.memFuncs = (RwMemoryFunctions *)inOut;

        return TRUE;

    case rwDEVICESYSTEMOPEN:
        return D3D9DeviceSystemOpen(out, inOut, in);

    case rwDEVICESYSTEMCLOSE:
        return D3D9DeviceSystemClose(out, inOut, in);

    case rwDEVICESYSTEMGETNUMSUBSYSTEMS:
        *((RwInt32 *)out) = IDirect3D9_GetAdapterCount(_RwDirect3DObject);

        return TRUE;

    case rwDEVICESYSTEMGETSUBSYSTEMINFO:
    {
        D3DADAPTER_IDENTIFIER9 identifier;

        IDirect3D9_GetAdapterIdentifier(_RwDirect3DObject, in, 0, &identifier);

        rwstrcpy(((RwSubSystemInfo *)out)->name, identifier.Description);

        return TRUE;
    }

    case rwDEVICESYSTEMGETCURRENTSUBSYSTEM:
        *((RwInt32 *)out) = _RwD3DAdapterIndex;

        return TRUE;

    case rwDEVICESYSTEMSETSUBSYSTEM:
    {
        RwInt32 format;

        _RwD3DAdapterIndex = in;

        _RwD3D9AdapterInformation.modeCount = 0;

        for (format = 0; format < D3D9NUMBACKBUFFERFORMATS; format++)
        {
            _RwD3D9AdapterInformation.modeCount +=
                IDirect3D9_GetAdapterModeCount(_RwDirect3DObject, _RwD3DAdapterIndex, BackBufferFormats[format]);
        }

        IDirect3D9_GetAdapterDisplayMode(_RwDirect3DObject, _RwD3DAdapterIndex, &_RwD3D9AdapterInformation.mode);

        D3D9CreateDisplayModesList();

        D3D9CalculateMaxMultisamplingLevels();

        return TRUE;
    }

    case rwDEVICESYSTEMSTART:
        SystemStarted = D3D9DeviceSystemStart(out, inOut, in);

        return SystemStarted;

    case rwDEVICESYSTEMSTOP:
        return D3D9DeviceSystemStop(out, inOut, in);

    case rwDEVICESYSTEMSTANDARDS:
        return D3D9DeviceSystemStandards(out, inOut, in);

    case rwDEVICESYSTEMGETTEXMEMSIZE:
        *((RwInt32 *)out) = IDirect3DDevice9_GetAvailableTextureMem(_RwD3DDevice);

        return TRUE;

    case rwDEVICESYSTEMFINALIZESTART:
        /* the ports' (#4472): no x87 control word to set (their floats are SSE's), no assembler for baprocfp.asm,
           x86matml.asm and x86matvc.asm, and no inline asm for ssematml.c: flush to zero by the MXCSR intrinsics, and
           bamatrix.c's and bavector.c's own C multiplies (NULL picks them) */
        _rwPortSetMXCSR(_rwPortGetMXCSR() | 0x8000); /* MXCSR's flush-to-zero bit */
        _rwMatrixSetMultFn(NULL);
        _rwVectorSetMultFn(NULL, NULL, NULL, NULL);

        return TRUE;

    case rwDEVICESYSTEMGETMAXTEXTURESIZE:
        if (_RwD3D9DeviceCaps.MaxTextureWidth >= _RwD3D9DeviceCaps.MaxTextureHeight)
        {
            *((RwInt32 *)out) = _RwD3D9DeviceCaps.MaxTextureWidth;
        }
        else
        {
            *((RwInt32 *)out) = _RwD3D9DeviceCaps.MaxTextureHeight;
        }

        return TRUE;

    case rwDEVICESYSTEMGETID:
        *((RwUInt16 *)out) = rwDEVICE_D3D9;

        return TRUE;

    default:
        break;
    }

    return FALSE;
}



static void
D3D9ClearCacheShaders(void)
{
    RwUInt32 n;

    _rwD3D9LastFVFUsed = 0xffffffff;
    _rwD3D9LastVertexDeclarationUsed = (void *)0xffffffff;
    _rwD3D9LastVertexShaderUsed = (void *)0xffffffff;
    _rwD3D9LastPixelShaderUsed = (void *)0xffffffff;
    _rwD3D9LastIndexBufferUsed = (void *)0xffffffff;

    for (n = 0; n < MAX_VERTEX_STREAMS; n++)
    {
        LastVertexStreamUsed[n].vertexBuffer = (void *)0xffffffff;
        LastVertexStreamUsed[n].offset = 0;
        LastVertexStreamUsed[n].stride = 0;
    }
}

static void
D3D9ClearCacheMatrix(void)
{
    RwUInt32 n;

    LastWorldMatrixUsedIdentity = FALSE;

    if (MatrixFreeList != NULL)
    {
        for (n = 0; n < MAX_TRANSFORMS; n++)
        {
            if (LastMatrixUsed[n] != NULL)
            {
                RwFreeListFree(MatrixFreeList, LastMatrixUsed[n]);
                LastMatrixUsed[n] = NULL;
            }
        }

        RwFreeListPurge(MatrixFreeList);
    }
    else
    {
        MatrixFreeList = RwFreeListCreate(sizeof(D3DMATRIX), 15, 16, rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);

        memset(LastMatrixUsed, 0, sizeof(LastMatrixUsed));
    }

    LastMatrixUsed[D3DTS_WORLD] = (D3DMATRIX *)RwFreeListAlloc(MatrixFreeList, rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);
    memcpy(LastMatrixUsed[D3DTS_WORLD], &IdentityMatrix, sizeof(D3DMATRIX));
}

/* The lights' part of the cache (inlined everywhere: the SDK's object has no copy of it, so its name is ours) */
static void
D3D9ClearCacheLights(void)
{
    MaxNumLights = 0;

    if (LightsCache != NULL)
    {
        RwFree(LightsCache);
        LightsCache = NULL;
    }
}

static void
D3D9CalculateMaxMultisamplingLevels(void)
{
    RwUInt32 levels;
    RwUInt32 windowed;

    MaxMultisamplingLevels = 1;
    SelectedMultisamplingLevels = 1;
    MaxMultisamplingLevelsNonMask = 1;
    SelectedMultisamplingLevelsNonMask = 1;

    windowed = (_RwD3D9AdapterInformation.flags & rwVIDEOMODEEXCLUSIVE) == 0;

    for (levels = D3DMULTISAMPLE_2_SAMPLES; levels <= D3DMULTISAMPLE_16_SAMPLES; levels++)
    {
        if (SUCCEEDED(IDirect3D9_CheckDeviceMultiSampleType(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                                            _RwD3D9AdapterInformation.mode.Format, windowed,
                                                            (D3DMULTISAMPLE_TYPE)levels, NULL)))
        {
            MaxMultisamplingLevels = levels;
        }
    }

    if (SUCCEEDED(IDirect3D9_CheckDeviceMultiSampleType(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                                        _RwD3D9AdapterInformation.mode.Format, windowed,
                                                        D3DMULTISAMPLE_NONMASKABLE, &levels)))
    {
        MaxMultisamplingLevelsNonMask = levels + 1;

        if (MaxMultisamplingLevelsNonMask > MaxMultisamplingLevels)
        {
            MaxMultisamplingLevels = MaxMultisamplingLevelsNonMask;
        }
    }
}

static void
D3D9SetPresentParameters(const D3DDISPLAYMODE *mode, RwUInt32 flags, D3DFORMAT adapterFormat)
{
    D3DFORMAT format;

    if (flags & rwVIDEOMODEEXCLUSIVE)
    {
        /* Full screen */
        format = mode->Format;

        Present.Windowed = FALSE;
        Present.BackBufferCount = 1;

        if (mode->RefreshRate < FullScreenRefreshRateInHz)
        {
            Present.FullScreen_RefreshRateInHz = mode->RefreshRate;
        }
        else
        {
            Present.FullScreen_RefreshRateInHz = FullScreenRefreshRateInHz;
        }

        Present.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;

        Present.BackBufferWidth = mode->Width;
        Present.BackBufferHeight = mode->Height;

        Present.SwapEffect = D3DSWAPEFFECT_FLIP;
    }
    else
    {
        RECT rect;

        /* In a window */
        Present.Windowed = TRUE;
        Present.BackBufferCount = 1;
        Present.FullScreen_RefreshRateInHz = 0;
        Present.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;

        GetWindowRect(WindowHandle, &rect);

        Present.SwapEffect = D3DSWAPEFFECT_COPY;

        /* 0 takes the window's size, so an empty window gets 1 */
        Present.BackBufferWidth = (rect.right - rect.left) == 0;
        Present.BackBufferHeight = (rect.bottom - rect.top) == 0;

        format = adapterFormat;
    }

    /* Use an alpha back buffer if there's one */
    if (format == D3DFMT_X8R8G8B8)
    {
        if (SUCCEEDED(IDirect3D9_CheckDeviceType(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                                 D3DFMT_A8R8G8B8, Present.Windowed)))
        {
            Present.BackBufferFormat = D3DFMT_A8R8G8B8;
        }
        else
        {
            Present.BackBufferFormat = D3DFMT_X8R8G8B8;
        }
    }
    else
    {
        Present.BackBufferFormat = format;
    }

    /* The Z buffer */
    Present.EnableAutoDepthStencil = TRUE;

    _RwD3D9ZBufferDepth = D3D9FormatDepth(Present.BackBufferFormat);

    if (_RwD3D9ZBufferDepth == 32)
    {
        if (IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                         D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D24S8) == D3D_OK &&
            IDirect3D9_CheckDepthStencilMatch(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                              Present.BackBufferFormat, D3DFMT_D24S8) == D3D_OK)
        {
            Present.AutoDepthStencilFormat = D3DFMT_D24S8;
            _RwHasStencilBuffer = TRUE;
        }
        else if (IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                              D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D24X4S4) == D3D_OK &&
                 IDirect3D9_CheckDepthStencilMatch(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                                   Present.BackBufferFormat, D3DFMT_D24X4S4) == D3D_OK)
        {
            Present.AutoDepthStencilFormat = D3DFMT_D24X4S4;
            _RwHasStencilBuffer = TRUE;
        }
        else if (IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                              D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D32) == D3D_OK &&
                 IDirect3D9_CheckDepthStencilMatch(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                                   Present.BackBufferFormat, D3DFMT_D32) == D3D_OK)
        {
            Present.AutoDepthStencilFormat = D3DFMT_D32;
            _RwHasStencilBuffer = FALSE;
        }
        else if (IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                              D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D24X8) == D3D_OK &&
                 IDirect3D9_CheckDepthStencilMatch(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                                   Present.BackBufferFormat, D3DFMT_D24X8) == D3D_OK)
        {
            Present.AutoDepthStencilFormat = D3DFMT_D24X8;
            _RwHasStencilBuffer = FALSE;
        }
        else
        {
            _RwD3D9ZBufferDepth = 16;
        }
    }

    if (_RwD3D9ZBufferDepth == 16)
    {
        if (IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                         D3DUSAGE_DEPTHSTENCIL, D3DRTYPE_SURFACE, D3DFMT_D15S1) == D3D_OK &&
            IDirect3D9_CheckDepthStencilMatch(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType, format,
                                              Present.BackBufferFormat, D3DFMT_D15S1) == D3D_OK)
        {
            Present.AutoDepthStencilFormat = D3DFMT_D15S1;
            _RwHasStencilBuffer = TRUE;
        }
        else
        {
            Present.AutoDepthStencilFormat = D3DFMT_D16;
            _RwHasStencilBuffer = FALSE;
        }
    }

    /* Multisampling */
    Present.MultiSampleType = D3DMULTISAMPLE_NONE;
    Present.MultiSampleQuality = 0;

    if (SelectedMultisamplingLevels > 1 || SelectedMultisamplingLevelsNonMask > 1)
    {
        DWORD qualityLevels;

        qualityLevels = 0;

        if (SUCCEEDED(IDirect3D9_CheckDeviceMultiSampleType(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                                            Present.BackBufferFormat, Present.Windowed,
                                                            (D3DMULTISAMPLE_TYPE)SelectedMultisamplingLevels,
                                                            &qualityLevels)) &&
            qualityLevels > 0)
        {
            Present.MultiSampleType = (D3DMULTISAMPLE_TYPE)SelectedMultisamplingLevels;
            Present.MultiSampleQuality = qualityLevels - 1;
        }
        else
        {
            qualityLevels = 0;

            if (SUCCEEDED(IDirect3D9_CheckDeviceMultiSampleType(_RwDirect3DObject, _RwD3DAdapterIndex,
                                                                _RwD3DAdapterType, Present.BackBufferFormat,
                                                                Present.Windowed, D3DMULTISAMPLE_NONMASKABLE,
                                                                &qualityLevels)) &&
                qualityLevels > 0)
            {
                DWORD quality = SelectedMultisamplingLevelsNonMask - 2;

                if (quality > qualityLevels - 1)
                {
                    quality = qualityLevels - 1;
                }

                Present.MultiSampleType = D3DMULTISAMPLE_NONMASKABLE;
                Present.MultiSampleQuality = quality;
            }
        }

        if (Present.MultiSampleType != D3DMULTISAMPLE_NONE)
        {
            Present.SwapEffect = D3DSWAPEFFECT_DISCARD;
        }
    }
}

static RwBool
D3D9DeviceSystemStop(void *out __RWUNUSED__, void *inOut __RWUNUSED__, RwInt32 in __RWUNUSED__)
{
    RwUInt32 n;

    SystemStarted = FALSE;

    if (DisplayModes != NULL)
    {
        RwFree(DisplayModes);
        DisplayModes = NULL;
        NumDisplayModes = 0;
    }

    /* the ports' (#4472): flush to zero off, by the MXCSR intrinsics (no x87 control word to put back) */
    _rwPortSetMXCSR(_rwPortGetMXCSR() & ~0x8000u); /* MXCSR's flush-to-zero bit */

    for (n = 0; n < MAX_TRANSFORMS; n++)
    {
        if (LastMatrixUsed[n] != NULL)
        {
            RwFreeListFree(MatrixFreeList, LastMatrixUsed[n]);
            LastMatrixUsed[n] = NULL;
        }
    }

    RwFreeListDestroy(MatrixFreeList);
    MatrixFreeList = NULL;

    D3D9ClearCacheLights();

    for (n = 0; n < RWD3D9_MAX_TEXTURE_STAGES; n++)
    {
        IDirect3DDevice9_SetTexture(_RwD3DDevice, n, NULL);
    }

    IDirect3DDevice9_SetIndices(_RwD3DDevice, NULL);

    for (n = 0; n < MAX_VERTEX_STREAMS; n++)
    {
        IDirect3DDevice9_SetStreamSource(_RwD3DDevice, n, NULL, 0, 0);
    }

    IDirect3DDevice9_SetPixelShader(_RwD3DDevice, NULL);
    IDirect3DDevice9_SetVertexDeclaration(_RwD3DDevice, NULL);
    IDirect3DDevice9_SetVertexShader(_RwD3DDevice, NULL);

    for (n = 0; n < NumVertexDeclarations; n++)
    {
        if (VertexDeclarations[n].vertexdeclaration != NULL)
        {
            while (IDirect3DVertexDeclaration9_Release(VertexDeclarations[n].vertexdeclaration) > 0)
            {
            }
        }

        if (VertexDeclarations[n].elements != NULL)
        {
            RwFree(VertexDeclarations[n].elements);
        }
    }

    if (VertexDeclarations != NULL)
    {
        RwFree(VertexDeclarations);
        VertexDeclarations = NULL;
    }

    NumVertexDeclarations = 0;
    MaxVertexDeclarations = 0;

    _rwD3D9RasterClose();
    _rwD3D9VertexBufferManagerClose();
    _rwD3D9Im2DRenderClose();

    IDirect3DDevice9_Release(_RwD3DDevice);
    _RwD3DDevice = NULL;

    return TRUE;
}

static RwBool
D3D9NullStandard(void *pOut, void *pInOut, RwInt32 nI)
{
    return FALSE;
}

static RwBool
D3D9DeviceSystemStandards(void *out, void *inOut __RWUNUSED__, RwInt32 numStandardsFunctions)
{
    RwInt32 i;
    RwInt32 numDriverFunctions;
    RwStandardFunc *standardFunctions;
    RwStandard rwStandards[] = {
        /* Camera ops */
        {rwSTANDARDCAMERABEGINUPDATE, _rwD3D9CameraBeginUpdate},
        {rwSTANDARDCAMERAENDUPDATE, _rwD3D9CameraEndUpdate},
        {rwSTANDARDCAMERACLEAR, _rwD3D9CameraClear},

        /* Raster/Pixel operations */
        {rwSTANDARDRASTERSHOWRASTER, _rwD3D9RasterShowRaster},
        {rwSTANDARDRGBTOPIXEL, _rwD3D9RGBToPixel},
        {rwSTANDARDPIXELTORGB, _rwD3D9PixelToRGB},
        {rwSTANDARDRASTERSETIMAGE, _rwD3D9RasterSetFromImage},
        {rwSTANDARDIMAGEGETRASTER, _rwD3D9ImageGetFromRaster},

        /* Raster creation and destruction */
        {rwSTANDARDRASTERDESTROY, _rwD3D9RasterDestroy},
        {rwSTANDARDRASTERCREATE, _rwD3D9RasterCreate},

        /* Finding about a raster type */
        {rwSTANDARDIMAGEFINDRASTERFORMAT, _rwD3D9ImageFindRasterFormat},

        /* Texture operations */
        {rwSTANDARDTEXTURESETRASTER, _rwD3D9TextureSetRaster},

        /* Locking and releasing */
        {rwSTANDARDRASTERLOCK, _rwD3D9RasterLock},
        {rwSTANDARDRASTERUNLOCK, _rwD3D9RasterUnlock},
        {rwSTANDARDRASTERLOCKPALETTE, _rwD3D9RasterLockPalette},
        {rwSTANDARDRASTERUNLOCKPALETTE, _rwD3D9RasterUnlockPalette},

        /* Raster operations */
        {rwSTANDARDRASTERCLEAR, _rwD3D9RasterClear},
        {rwSTANDARDRASTERCLEARRECT, _rwD3D9RasterClearRect},

        /* These don't work as yet, but are needed for the camera texture rendering */
        {rwSTANDARDRASTERRENDER, _rwD3D9RasterRender},
        {rwSTANDARDRASTERRENDERSCALED, _rwD3D9RasterRenderScaled},
        {rwSTANDARDRASTERRENDERFAST, _rwD3D9RasterRenderFast},

        /* Setting the context */
        {rwSTANDARDSETRASTERCONTEXT, _rwD3D9SetRasterContext},

        /* Creating sub rasters */
        {rwSTANDARDRASTERSUBRASTER, _rwD3D9RasterSubRaster},

        /* Native texture serialization */
        {rwSTANDARDNATIVETEXTUREGETSIZE, _rwD3D9NativeTextureGetSize},
        {rwSTANDARDNATIVETEXTUREWRITE, _rwD3D9NativeTextureWrite},
        {rwSTANDARDNATIVETEXTUREREAD, _rwD3D9NativeTextureRead},

        /* Raster Mip Levels */
        {rwSTANDARDRASTERGETMIPLEVELS, _rwD3D9RasterGetMipLevels}};

    standardFunctions = (RwStandardFunc *)out;
    numDriverFunctions = sizeof(rwStandards) / sizeof(RwStandard);

    /* Clear out all of the standards initially */
    for (i = 0; i < numStandardsFunctions; i++)
    {
        standardFunctions[i] = D3D9NullStandard;
    }

    /* Fill in all of the standards. Android's test (bastdogl.cpp's standards->nStandard, where its pointer steps through
       the table): here nothing steps it, so it reads the first entry each time round, and the binary tests
       numStandardsFunctions > 1 */
    while (numDriverFunctions--)
    {
        if ((rwStandards->nStandard < numStandardsFunctions) && (rwStandards->nStandard >= 0))
        {
            standardFunctions[rwStandards[numDriverFunctions].nStandard] =
                rwStandards[numDriverFunctions].fpStandard;
        }
    }

    return TRUE;
}

/* Bits per pixel of a back buffer format (inlined everywhere: the SDK's object has no copy of it, so its name is ours) */
static RwInt32
D3D9FormatDepth(D3DFORMAT format)
{
    RwInt32 depth;

    switch (format)
    {
    case D3DFMT_A8R8G8B8:
    case D3DFMT_X8R8G8B8:
    case D3DFMT_A2R10G10B10:
        depth = 32;
        break;

    case D3DFMT_R5G6B5:
    case D3DFMT_X1R5G5B5:
    case D3DFMT_A1R5G5B5:
        depth = 16;
        break;

    default:
        depth = 0;
        break;
    }

    return depth;
}

/* The raster format of a back buffer format (likewise inlined, and its name ours) */
static RwInt32
D3D9FormatRasterFormat(D3DFORMAT format)
{
    switch (format)
    {
    case D3DFMT_A8R8G8B8:
    case D3DFMT_A2R10G10B10:
        return rwRASTERFORMAT8888;

    case D3DFMT_X8R8G8B8:
        return rwRASTERFORMAT888;

    case D3DFMT_R5G6B5:
        return rwRASTERFORMAT565;

    case D3DFMT_A1R5G5B5:
        return rwRASTERFORMAT1555;

    case D3DFMT_X1R5G5B5:
        return rwRASTERFORMAT555;

    default:
        return 0;
    }
}

static void
D3D9CreateDisplayModesList(void)
{
    RwInt32 format;

    if (DisplayModes != NULL)
    {
        DisplayModes = (_rwD3D9DisplayMode *)RwRealloc(DisplayModes,
                                                       (_RwD3D9AdapterInformation.modeCount + 1) *
                                                           sizeof(_rwD3D9DisplayMode),
                                                       rwMEMHINTDUR_GLOBAL | rwID_DRIVERMODULE |
                                                           rwMEMHINTFLAG_RESIZABLE);
    }
    else
    {
        DisplayModes = (_rwD3D9DisplayMode *)RwMalloc((_RwD3D9AdapterInformation.modeCount + 1) *
                                                          sizeof(_rwD3D9DisplayMode),
                                                      rwMEMHINTDUR_GLOBAL | rwID_DRIVERMODULE |
                                                          rwMEMHINTFLAG_RESIZABLE);
    }

    /* The first mode is the desktop's, in a window */
    IDirect3D9_GetAdapterDisplayMode(_RwDirect3DObject, _RwD3DAdapterIndex, &DisplayModes[0].mode);

    if (D3D9FormatDepth(DisplayModes[0].mode.Format) != 0)
    {
        DisplayModes[0].flags = 0;
        NumDisplayModes = 1;
    }
    else
    {
        NumDisplayModes = 0;
    }

    /* Then the full screen ones, one per size and format, at its highest refresh rate */
    for (format = 0; format < D3D9NUMBACKBUFFERFORMATS; format++)
    {
        const RwInt32 numAdapterModes = IDirect3D9_GetAdapterModeCount(_RwDirect3DObject, _RwD3DAdapterIndex,
                                                                       BackBufferFormats[format]);
        RwInt32 modeIndex;

        for (modeIndex = 0; modeIndex < numAdapterModes; modeIndex++)
        {
            RwInt32 n;

            IDirect3D9_EnumAdapterModes(_RwDirect3DObject, _RwD3DAdapterIndex, BackBufferFormats[format], modeIndex,
                                        &DisplayModes[NumDisplayModes].mode);

            for (n = 1; n < NumDisplayModes; n++)
            {
                if (DisplayModes[NumDisplayModes].mode.Width == DisplayModes[n].mode.Width &&
                    DisplayModes[NumDisplayModes].mode.Height == DisplayModes[n].mode.Height &&
                    DisplayModes[NumDisplayModes].mode.Format == DisplayModes[n].mode.Format)
                {
                    break;
                }
            }

            if (n >= NumDisplayModes)
            {
                DisplayModes[NumDisplayModes].flags = rwVIDEOMODEEXCLUSIVE;
                NumDisplayModes++;
            }
            else if (DisplayModes[n].mode.RefreshRate < DisplayModes[NumDisplayModes].mode.RefreshRate)
            {
                DisplayModes[n].mode.RefreshRate = DisplayModes[NumDisplayModes].mode.RefreshRate;
            }
        }
    }

    if (NumDisplayModes < _RwD3D9AdapterInformation.modeCount + 1)
    {
        DisplayModes = (_rwD3D9DisplayMode *)RwRealloc(DisplayModes, NumDisplayModes * sizeof(_rwD3D9DisplayMode),
                                                       rwMEMHINTDUR_GLOBAL | rwID_DRIVERMODULE |
                                                           rwMEMHINTFLAG_RESIZABLE);
    }
}

static RwBool
D3D9DeviceReleaseVideoMemory(void)
{
    RwUInt32 n;

    D3D9ClearCacheShaders();
    D3D9ClearCacheMatrix();

    for (n = 0; n < RWD3D9_MAX_TEXTURE_STAGES; n++)
    {
        IDirect3DDevice9_SetTexture(_RwD3DDevice, n, NULL);
    }

    IDirect3DDevice9_SetIndices(_RwD3DDevice, NULL);

    for (n = 0; n < MAX_VERTEX_STREAMS; n++)
    {
        IDirect3DDevice9_SetStreamSource(_RwD3DDevice, n, NULL, 0, 0);
    }

    IDirect3DDevice9_SetPixelShader(_RwD3DDevice, NULL);
    IDirect3DDevice9_SetVertexDeclaration(_RwD3DDevice, NULL);
    IDirect3DDevice9_SetVertexShader(_RwD3DDevice, NULL);

    _rwD3D9SetRenderTarget(0, _RwD3D9RenderSurface);

    for (n = 1; n < MAX_RENDER_TARGETS; n++)
    {
        _rwD3D9SetRenderTarget(n, NULL);
    }

    _rwD3D9SetDepthStencilSurface(_RwD3D9DepthStencilSurface);

    _rwD3D9Im2DRenderClose();
    _rwD3D9Im3DRenderClose();
    _rwD3D9DynamicVertexBufferRelease();
    _rxD3D9VideoMemoryRasterListRelease();
    RwFreeListPurgeAllFreeLists();

    return TRUE;
}

/* What a reset device needs back after D3D9DeviceReleaseVideoMemory (inlined everywhere: the SDK's object has no copy of
   it, so its name is ours). __inline, as the SDK writes its inline helpers (rwplcore.h): VC6 calls it otherwise */
static __inline RwBool
D3D9RestoreVideoMemory(void)
{
    RwBool result;

    IDirect3DDevice9_GetRenderTarget(_RwD3DDevice, 0, &_RwD3D9RenderSurface);
    IDirect3DSurface9_Release(_RwD3D9RenderSurface);

    IDirect3DDevice9_GetDepthStencilSurface(_RwD3DDevice, &_RwD3D9DepthStencilSurface);
    IDirect3DSurface9_Release(_RwD3D9DepthStencilSurface);

    if (_rxD3D9VideoMemoryRasterListRestore() && _rwD3D9DynamicVertexBufferRestore())
    {
        RwInt32 n;
        HRESULT hr = D3D_OK;

        _rwD3D9RenderStateReset();

        for (n = 0; n < MaxNumLights; n++)
        {
            IDirect3DDevice9_SetLight(_RwD3DDevice, n, &LightsCache[n].light);
            hr = IDirect3DDevice9_LightEnable(_RwD3DDevice, n, LightsCache[n].enabled);
        }

        result = SUCCEEDED(hr) && _rwD3D9Im2DRenderOpen() && _rwD3D9Im3DRenderOpen();
    }
    else
    {
        result = FALSE;
    }

    if (D3D9RestoreDeviceCallback != NULL)
    {
        D3D9RestoreDeviceCallback();
    }

    return result;
}

/* VC6 numbers a function's parameters and locals in the order of their first use, 1 to 31; once those are taken, later
   ones get numbers above the globals' (32 up), and an add puts the higher-numbered operand first, which decides a
   [base + index]. zTopRaster is one function-level variable, used first in the swap chain's arm, so it's numbered 16
   and the extension's [offset + zTopRaster] is the original's in both arms (in a block of its own, numbered 261, it
   came out as [zTopRaster + offset]). The clear-image test reads clearFlags itself, without a clearImage local: with
   one, the 31 numbers run out before rect.top's first use and the window's size comparisons turn round (sdkreg) */
RwBool
_rwD3D9CameraClear(void *camera, void *color, RwInt32 clearFlags)
{
    static const RwUInt32 clearFlagsConvTable[8] = {
        0,
        D3DCLEAR_TARGET,
        D3DCLEAR_ZBUFFER,
        D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER,
        D3DCLEAR_STENCIL,
        D3DCLEAR_TARGET | D3DCLEAR_STENCIL,
        D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL,
        D3DCLEAR_TARGET | D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL};

    D3DCOLOR packedColor = 0;
    RwCamera *cam;
    RwRaster *raster;
    RwRaster *topRaster;
    _rwD3D9RasterExt *topRasterExt;
    const RwRaster *zTopRaster;
    RECT rect;

    if (clearFlags & rwCAMERACLEARIMAGE)
    {
        const RwRGBA *rgba = (const RwRGBA *)color;

        packedColor = D3DCOLOR_ARGB(rgba->alpha, rgba->red, rgba->green, rgba->blue);
    }

    cam = (RwCamera *)camera;
    raster = RwCameraGetRaster(cam);
    topRaster = RwRasterGetParent(raster);
    topRasterExt = RASTEREXTFROMRASTER(topRaster);

    if (topRasterExt->swapChain)
    {
        RwRaster *zRaster;
        D3DVIEWPORT9 viewport;

        GetClientRect(topRasterExt->window, &rect);

        if (!rect.right || !rect.bottom)
        {
            return FALSE;
        }

        if (rect.right == topRaster->originalWidth && rect.bottom == topRaster->originalHeight)
        {
            zRaster = RwCameraGetZRaster(cam);

            if (zRaster && zRaster == RwRasterGetParent(zRaster))
            {
                if (rect.right != zRaster->width || rect.bottom != zRaster->height)
                {
                    RwCameraSetZRaster(cam, NULL);
                    RwRasterDestroy(zRaster);

                    zRaster = RwRasterCreate(rect.right, rect.bottom, 0, rwRASTERTYPEZBUFFER);
                    if (zRaster)
                    {
                        RwCameraSetZRaster(cam, zRaster);
                    }
                }
            }
        }
        else
        {
            if (raster == topRaster)
            {
                RwD3D9CameraAttachWindow(cam, topRasterExt->window);

                raster = RwCameraGetRaster(cam);
                topRasterExt = RASTEREXTFROMRASTER(RwRasterGetParent(raster));
            }

            zRaster = RwCameraGetZRaster(cam);
        }

        _rwD3D9SetRenderTarget(0, topRasterExt->texture);

        if (zRaster)
        {
            zTopRaster = RwRasterGetParent(zRaster);
            _rwD3D9SetDepthStencilSurface(RASTEREXTFROMRASTER(zTopRaster)->texture);
        }
        else
        {
            _rwD3D9SetDepthStencilSurface(NULL);
        }

        viewport.X = 0;
        viewport.Y = 0;
        viewport.Width = raster->width;
        viewport.Height = raster->height;
        viewport.MinZ = 0.0f;
        viewport.MaxZ = 1.0f;

        IDirect3DDevice9_SetViewport(_RwD3DDevice, &viewport);

        IDirect3DDevice9_Clear(_RwD3DDevice, 0, NULL, clearFlagsConvTable[clearFlags], packedColor, 1.0f,
                               StencilClearValue);

        return TRUE;
    }
    else
    {
        RwBool restored;

        GetClientRect(WindowHandle, &rect);

        if (!rect.right || !rect.bottom || IsIconic(WindowHandle))
        {
            return FALSE;
        }

        if ((RwUInt32)rect.right != _RwD3D9AdapterInformation.mode.Width ||
            (RwUInt32)rect.bottom != _RwD3D9AdapterInformation.mode.Height)
        {
            D3D9DeviceReleaseVideoMemory();

            if (SUCCEEDED(IDirect3DDevice9_TestCooperativeLevel(_RwD3DDevice)) && Present.Windowed)
            {
                Present.BackBufferWidth = rect.right;
                Present.BackBufferHeight = rect.bottom;
            }

            restored = FALSE;
            if (SUCCEEDED(IDirect3DDevice9_Reset(_RwD3DDevice, &Present)))
            {
                restored = D3D9RestoreVideoMemory();
                if (!restored)
                {
                    D3D9DeviceReleaseVideoMemory();
                }
            }

            if (!restored)
            {
                if (!Present.Windowed)
                {
                    return FALSE;
                }

                Present.BackBufferWidth = _RwD3D9AdapterInformation.mode.Width;
                Present.BackBufferHeight = _RwD3D9AdapterInformation.mode.Height;

                if (FAILED(IDirect3DDevice9_Reset(_RwD3DDevice, &Present)))
                {
                    return FALSE;
                }

                rect.right = rect.left + _RwD3D9AdapterInformation.mode.Width;
                rect.bottom = rect.top + _RwD3D9AdapterInformation.mode.Height;

                if (GetWindowLong(WindowHandle, GWL_STYLE) & WS_MAXIMIZE)
                {
                    SetWindowLong(WindowHandle, GWL_STYLE, GetWindowLong(WindowHandle, GWL_STYLE) & ~WS_MAXIMIZE);
                }

                AdjustWindowRectEx(&rect, GetWindowLong(WindowHandle, GWL_STYLE), GetMenu(WindowHandle) != NULL,
                                   GetWindowLong(WindowHandle, GWL_EXSTYLE));

                SetWindowPos(WindowHandle, NULL, rect.left, rect.bottom, rect.right - rect.left,
                             rect.bottom - rect.top, SWP_NOMOVE | SWP_NOZORDER);

                D3D9RestoreVideoMemory();
            }
            else
            {
                _RwD3D9AdapterInformation.mode.Width = rect.right;
                _RwD3D9AdapterInformation.mode.Height = rect.bottom;
            }
        }
    }

    if (topRaster->cType == rwRASTERTYPECAMERATEXTURE)
    {
        LPDIRECT3DSURFACE9 surface;
        D3DSURFACE_DESC desc;
        D3DVIEWPORT9 viewport;
        RwUInt32 flags;
        HRESULT hr;

        if (topRasterExt->cube)
        {
            IDirect3DCubeTexture9_GetCubeMapSurface((LPDIRECT3DCUBETEXTURE9)topRasterExt->texture,
                                                    (D3DCUBEMAP_FACES)topRasterExt->face, 0, &surface);
        }
        else
        {
            IDirect3DTexture9_GetSurfaceLevel((LPDIRECT3DTEXTURE9)topRasterExt->texture, 0, &surface);
        }

        IDirect3DSurface9_GetDesc(surface, &desc);

        if (desc.Usage & D3DUSAGE_RENDERTARGET)
        {
            RwRaster *zRaster;

            _rwD3D9SetRenderTarget(0, surface);

            zRaster = RwCameraGetZRaster(cam);
            if (zRaster)
            {
                const _rwD3D9RasterExt *zRasterExt;

                zTopRaster = RwRasterGetParent(zRaster);
                zRasterExt = RASTEREXTFROMRASTER(zTopRaster);

                if (RwRasterGetType(zTopRaster) == rwRASTERTYPEZBUFFER)
                {
                    _rwD3D9SetDepthStencilSurface(zRasterExt->texture);
                }
                else
                {
                    LPDIRECT3DSURFACE9 zSurface;

                    IDirect3DTexture9_GetSurfaceLevel((LPDIRECT3DTEXTURE9)zRasterExt->texture, 0, &zSurface);

                    _rwD3D9SetDepthStencilSurface(zSurface);

                    IDirect3DSurface9_Release(zSurface);
                }
            }
            else
            {
                _rwD3D9SetDepthStencilSurface(NULL);
            }

            hr = D3D_OK;
        }
        else
        {
            hr = E_FAIL;
        }

        viewport.X = raster->nOffsetX;
        viewport.Y = raster->nOffsetY;
        viewport.Width = raster->width;
        viewport.Height = raster->height;
        viewport.MinZ = 0.0f;
        viewport.MaxZ = 1.0f;

        IDirect3DDevice9_SetViewport(_RwD3DDevice, &viewport);

        flags = clearFlagsConvTable[clearFlags];
        if ((flags & (D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL)) && RwCameraGetZRaster(cam) == NULL)
        {
            flags &= ~(D3DCLEAR_ZBUFFER | D3DCLEAR_STENCIL);
        }

        IDirect3DDevice9_Clear(_RwD3DDevice, 0, NULL, flags, packedColor, 1.0f, StencilClearValue);

        if (FAILED(hr))
        {
            RECT rect;

            rect.left = raster->nOffsetX;
            rect.top = raster->nOffsetY;
            rect.right = rect.left + raster->width;
            rect.bottom = rect.top + raster->height;

            if (_RwD3D9DeviceCaps.StretchRectFilterCaps & (D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MAGFPOINT))
            {
                IDirect3DDevice9_StretchRect(_RwD3DDevice, _RwD3D9RenderSurface, &rect, surface, &rect, D3DTEXF_POINT);
            }
            else
            {
                IDirect3DDevice9_StretchRect(_RwD3DDevice, _RwD3D9RenderSurface, &rect, surface, &rect, D3DTEXF_NONE);
            }
        }

        IDirect3DSurface9_Release(surface);

        return TRUE;
    }
    else
    {
        D3DVIEWPORT9 viewport;
        RwUInt32 flags = 0;

        _rwD3D9SetRenderTarget(0, _RwD3D9RenderSurface);
        _rwD3D9SetDepthStencilSurface(_RwD3D9DepthStencilSurface);

        viewport.X = raster->nOffsetX;
        viewport.Y = raster->nOffsetY;
        viewport.Width = raster->width;
        viewport.Height = raster->height;
        viewport.MinZ = 0.0f;
        viewport.MaxZ = 1.0f;

        IDirect3DDevice9_SetViewport(_RwD3DDevice, &viewport);

        if (clearFlags & rwCAMERACLEARIMAGE)
        {
            flags = D3DCLEAR_TARGET;
        }

        if (clearFlags & rwCAMERACLEARZ)
        {
            flags |= D3DCLEAR_ZBUFFER;

            if (_RwHasStencilBuffer)
            {
                flags |= D3DCLEAR_STENCIL;
            }
        }
        else if (clearFlags & rwCAMERACLEARSTENCIL)
        {
            if (_RwHasStencilBuffer)
            {
                flags |= D3DCLEAR_STENCIL;
            }
        }

        IDirect3DDevice9_Clear(_RwD3DDevice, 0, NULL, flags, packedColor, 1.0f, StencilClearValue);

        return TRUE;
    }
}

RwBool
_rwD3D9TestState(void)
{
    HRESULT hr;

    hr = IDirect3DDevice9_TestCooperativeLevel(_RwD3DDevice);

    if (hr == D3DERR_DEVICENOTRESET)
    {
        D3D9DeviceReleaseVideoMemory();

        hr = IDirect3DDevice9_Reset(_RwD3DDevice, &Present);

        if (hr == D3DERR_INVALIDCALL)
        {
            /* The desktop's format may have changed */
            if (Present.Windowed)
            {
                D3DDISPLAYMODE adapterDisplayMode;

                IDirect3D9_GetAdapterDisplayMode(_RwDirect3DObject, _RwD3DAdapterIndex, &adapterDisplayMode);

                _RwD3D9AdapterInformation.mode.Format = adapterDisplayMode.Format;
                Present.BackBufferFormat = adapterDisplayMode.Format;

                _RwD3D9AdapterInformation.colorDepth = D3D9FormatDepth(adapterDisplayMode.Format);

                hr = IDirect3DDevice9_Reset(_RwD3DDevice, &Present);
            }
        }

        if (SUCCEEDED(hr))
        {
            D3D9RestoreVideoMemory();
        }
    }

    return SUCCEEDED(hr);
}

RwBool
_rwD3D9BeginScene(void)
{
    if (_rwD3D9TestState())
    {
        if (!InsideScene)
        {
            if (SUCCEEDED(IDirect3DDevice9_BeginScene(_RwD3DDevice)))
            {
                InsideScene = TRUE;
            }
        }
    }
    else
    {
        InsideScene = FALSE;
    }

    return InsideScene;
}

RwUInt32
RwD3D9EngineGetMaxMultiSamplingLevels(void)
{
    return MaxMultisamplingLevels;
}

void
RwD3D9EngineSetMultiSamplingLevels(RwUInt32 numLevels)
{
    if (numLevels > MaxMultisamplingLevels)
    {
        numLevels = MaxMultisamplingLevels;
    }

    SelectedMultisamplingLevels = numLevels;

    if (numLevels < 2)
    {
        SelectedMultisamplingLevels = 1;
        SelectedMultisamplingLevelsNonMask = 1;
    }
    else
    {
        const RwUInt32 windowed = (_RwD3D9AdapterInformation.flags & rwVIDEOMODEEXCLUSIVE) == 0;

        do
        {
            if (SUCCEEDED(IDirect3D9_CheckDeviceMultiSampleType(_RwDirect3DObject, _RwD3DAdapterIndex,
                                                                _RwD3DAdapterType, _RwD3D9AdapterInformation.mode.Format,
                                                                windowed,
                                                                (D3DMULTISAMPLE_TYPE)SelectedMultisamplingLevels, NULL)))
            {
                break;
            }

            SelectedMultisamplingLevels--;
        } while (SelectedMultisamplingLevels >= 2);

        SelectedMultisamplingLevelsNonMask = (MaxMultisamplingLevelsNonMask * numLevels) / MaxMultisamplingLevels;
    }
}

void
RwD3D9EngineSetRefreshRate(RwUInt32 refreshRate)
{
    FullScreenRefreshRateInHz = refreshRate;

    if (refreshRate)
    {
        RwUInt32 maxRefreshRate = 0;
        RwInt32 format;

        for (format = 0; format < D3D9NUMBACKBUFFERFORMATS; format++)
        {
            RwUInt32 numModes = IDirect3D9_GetAdapterModeCount(_RwDirect3DObject, _RwD3DAdapterIndex,
                                                               BackBufferFormats[format]);

            while (numModes)
            {
                D3DDISPLAYMODE mode;

                numModes--;

                IDirect3D9_EnumAdapterModes(_RwDirect3DObject, _RwD3DAdapterIndex, BackBufferFormats[format],
                                            numModes, &mode);

                if (mode.RefreshRate == FullScreenRefreshRateInHz)
                {
                    maxRefreshRate = FullScreenRefreshRateInHz;
                    break;
                }

                if (mode.RefreshRate < FullScreenRefreshRateInHz && maxRefreshRate < mode.RefreshRate)
                {
                    maxRefreshRate = mode.RefreshRate;
                }
            }
        }

        if (FullScreenRefreshRateInHz != maxRefreshRate)
        {
            FullScreenRefreshRateInHz = maxRefreshRate;
        }
    }
}

void
RwD3D9EngineSetMultiThreadSafe(RwBool enable)
{
    EnableMultithreadSafe = enable;
}

void
RwD3D9EngineSetSoftwareVertexProcessing(RwBool enable)
{
    EnableSoftwareVertexProcessing = enable;
}

/* The first Reset's result is a local that the failed restore sets to E_FAIL, and one FAILED(hr) test takes both
   failures back to the old mode (VC6 threads the restore's failure straight there). VC6's constant temporaries admit a
   compare with 0 only when its other operand is a variable: a call's result tested directly isn't one, and a local
   with one assignment and one test is folded into the call's result, but one with two assignments reaching the test
   stays a variable. So the test is `cmp eax, edi` against the zero the inlined light loop keeps in edi, which then
   starts before it, as in the original (written with a result flag, it was `test eax, eax` and 13 bytes off) */
RwBool
RwD3D9ChangeVideoMode(RwInt32 modeIndex)
{
    if (SystemStarted && modeIndex >= 0 && modeIndex < NumDisplayModes && _RwD3D9CurrentModeIndex != modeIndex)
    {
        D3DPRESENT_PARAMETERS oldPresent = Present;
        HRESULT hr;
        RECT rect;

        D3D9DeviceReleaseVideoMemory();

        IDirect3DDevice9_TestCooperativeLevel(_RwD3DDevice);

        D3D9SetPresentParameters(&DisplayModes[modeIndex].mode, DisplayModes[modeIndex].flags,
                                 DesktopDisplayMode.Format);

        hr = IDirect3DDevice9_Reset(_RwD3DDevice, &Present);

        if (SUCCEEDED(hr))
        {
            if (!D3D9RestoreVideoMemory())
            {
                D3D9DeviceReleaseVideoMemory();

                hr = E_FAIL;
            }
        }

        if (FAILED(hr))
        {
            /* Back to the mode it had */
            Present = oldPresent;

            if (FAILED(IDirect3DDevice9_Reset(_RwD3DDevice, &Present)))
            {
                return FALSE;
            }

            D3D9RestoreVideoMemory();

            return TRUE;
        }

        _RwD3D9CurrentModeIndex = modeIndex;

        _RwD3D9AdapterInformation.mode = DisplayModes[modeIndex].mode;
        _RwD3D9AdapterInformation.flags = DisplayModes[modeIndex].flags;
        _RwD3D9AdapterInformation.colorDepth = D3D9FormatDepth(DisplayModes[modeIndex].mode.Format);

        if (!Present.Windowed)
        {
            rect.left = 0;
            rect.top = 0;
            rect.right = _RwD3D9AdapterInformation.mode.Width;
            rect.bottom = _RwD3D9AdapterInformation.mode.Height;

            AdjustWindowRectEx(&rect, GetWindowLong(WindowHandle, GWL_STYLE), GetMenu(WindowHandle) != NULL,
                               GetWindowLong(WindowHandle, GWL_EXSTYLE));

            SetWindowPos(WindowHandle, NULL, rect.left, rect.bottom, rect.right - rect.left,
                         rect.bottom - rect.top, SWP_NOMOVE | SWP_NOZORDER);
        }
        else
        {
            SetWindowLong(WindowHandle, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE);

            rect.left = 0;
            rect.top = 0;
            rect.right = Present.BackBufferWidth;
            rect.bottom = Present.BackBufferHeight;

            AdjustWindowRectEx(&rect, GetWindowLong(WindowHandle, GWL_STYLE), GetMenu(WindowHandle) != NULL,
                               GetWindowLong(WindowHandle, GWL_EXSTYLE));

            SetWindowPos(WindowHandle, NULL, rect.left, rect.bottom, rect.right - rect.left,
                         rect.bottom - rect.top, SWP_NOMOVE | SWP_NOZORDER | SWP_FRAMECHANGED);

            GetClientRect(WindowHandle, &rect);

            _RwD3D9AdapterInformation.mode.Width = rect.right;
            _RwD3D9AdapterInformation.mode.Height = rect.bottom;
        }
    }

    return TRUE;
}

RwBool
RwD3D9ChangeMultiSamplingLevels(RwUInt32 numLevels)
{
    if (SystemStarted && SelectedMultisamplingLevels != numLevels)
    {
        RwUInt32 oldSelectedMultisamplingLevels;
        RwUInt32 oldSelectedMultisamplingLevelsNonMask;
        D3DPRESENT_PARAMETERS oldPresent;

        oldPresent = Present;
        oldSelectedMultisamplingLevels = SelectedMultisamplingLevels;
        oldSelectedMultisamplingLevelsNonMask = SelectedMultisamplingLevelsNonMask;

        RwD3D9EngineSetMultiSamplingLevels(numLevels);

        D3D9DeviceReleaseVideoMemory();

        IDirect3DDevice9_TestCooperativeLevel(_RwD3DDevice);

        D3D9SetPresentParameters(&_RwD3D9AdapterInformation.mode, _RwD3D9AdapterInformation.flags,
                                 DesktopDisplayMode.Format);

        if (SUCCEEDED(IDirect3DDevice9_Reset(_RwD3DDevice, &Present)))
        {
            if (D3D9RestoreVideoMemory())
            {
                return TRUE;
            }

            D3D9DeviceReleaseVideoMemory();
        }

        /* Back to the levels it had */
        Present = oldPresent;
        SelectedMultisamplingLevels = oldSelectedMultisamplingLevels;
        SelectedMultisamplingLevelsNonMask = oldSelectedMultisamplingLevelsNonMask;

        if (FAILED(IDirect3DDevice9_Reset(_RwD3DDevice, &Present)))
        {
            return FALSE;
        }

        D3D9RestoreVideoMemory();
    }

    return TRUE;
}

RwBool
RwD3D9CameraAttachWindow(void *camera, void *hwnd)
{
    RwCamera *cam = (RwCamera *)camera;
    HWND window = (HWND)hwnd;
    RwBool result = FALSE;

    if (Present.Windowed && WindowHandle != window)
    {
        RECT rect;
        RwRaster *raster;
        D3DPRESENT_PARAMETERS present;
        LPDIRECT3DSWAPCHAIN9 swapChain;

        GetWindowRect(window, &rect);

        raster = RwCameraGetRaster(cam);
        if (raster != NULL)
        {
            RwCameraSetRaster(cam, NULL);
            RwRasterDestroy(raster);
        }

        raster = RwCameraGetZRaster(cam);
        if (raster != NULL)
        {
            RwCameraSetZRaster(cam, NULL);
            RwRasterDestroy(raster);
        }

        present = Present;

        /* 0 takes the window's size, so an empty window gets 1 */
        present.BackBufferWidth = (rect.right - rect.left) == 0;
        present.BackBufferHeight = (rect.bottom - rect.top) == 0;
        present.hDeviceWindow = window;
        present.EnableAutoDepthStencil = FALSE;

        if (IDirect3DDevice9_CreateAdditionalSwapChain(_RwD3DDevice, &present, &swapChain) == D3D_OK)
        {
            LPDIRECT3DSURFACE9 surface;
            D3DSURFACE_DESC desc;

            IDirect3DSwapChain9_GetBackBuffer(swapChain, 0, D3DBACKBUFFER_TYPE_MONO, &surface);

            IDirect3DSurface9_GetDesc(surface, &desc);

            raster = RwRasterCreate(desc.Width, desc.Height, 0, rwRASTERTYPECAMERA | rwRASTERDONTALLOCATE);
            if (raster != NULL)
            {
                _rwD3D9RasterExt *rasExt;

                raster->width = desc.Width;
                raster->height = desc.Height;
                raster->depth = _rwD3D9PixelFormatInfo[desc.Format].depth;
                raster->cFormat = _rwD3D9PixelFormatInfo[desc.Format].rwFormat;

                rasExt = RASTEREXTFROMRASTER(raster);
                rasExt->texture = surface;
                rasExt->alpha = _rwD3D9PixelFormatInfo[desc.Format].alpha;
                rasExt->d3dFormat = desc.Format;
                rasExt->window = window;
                rasExt->swapChain = swapChain;

                RwCameraSetRaster(cam, raster);
            }

            raster = RwRasterCreate(desc.Width, desc.Height, 0, rwRASTERTYPEZBUFFER);
            if (raster != NULL)
            {
                RwCameraSetZRaster(cam, raster);
            }

            IDirect3DSurface9_Release(surface);

            result = TRUE;
        }
    }

    return result;
}

/* Written from the asm, with _rwD3D9CameraClear's draft for the window and the camera texture. The projection's z scale
   divides straight from the subtraction, without a range local; the brackets round _31's product put _32's in the
   original's operand order; one rect for the whole function gives the original's frame; and SetWindowPos gets
   rect.bottom as y, as the binary has it (SWP_NOMOVE ignores it) */
RwBool
_rwD3D9CameraBeginUpdate(void *out __RWUNUSED__, void *cameraIn, RwInt32 in __RWUNUSED__)
{
    RwCamera *camera = (RwCamera *)cameraIn;
    RwRaster *raster;
    RwRaster *topRaster;
    _rwD3D9RasterExt *topRasterExt;
    D3DVIEWPORT9 viewport;
    RECT rect;

    /* the ports' (#4472): their floats are SSE's, single precision without an x87 control word */

    dgGGlobals.curCamera = camera;

    /* The view matrix: the inverse of the camera's, with x flipped */
    RwMatrixInvert((RwMatrix *)&_RwD3D9D3D9ViewTransform, RwFrameGetLTM(RwCameraGetFrame(camera)));

    _RwD3D9D3D9ViewTransform._11 = -_RwD3D9D3D9ViewTransform._11;
    _RwD3D9D3D9ViewTransform._21 = -_RwD3D9D3D9ViewTransform._21;
    _RwD3D9D3D9ViewTransform._31 = -_RwD3D9D3D9ViewTransform._31;
    _RwD3D9D3D9ViewTransform._41 = -_RwD3D9D3D9ViewTransform._41;

    _RwD3D9D3D9ViewTransform._14 = 0.0f;
    _RwD3D9D3D9ViewTransform._24 = 0.0f;
    _RwD3D9D3D9ViewTransform._34 = 0.0f;
    _RwD3D9D3D9ViewTransform._44 = 1.0f;

    RwD3D9SetTransform(D3DTS_VIEW, &_RwD3D9D3D9ViewTransform);

    /* The projection matrix */
    _RwD3D9D3D9ProjTransform._11 = camera->recipViewWindow.x;
    _RwD3D9D3D9ProjTransform._22 = camera->recipViewWindow.y;

    _RwD3D9D3D9ProjTransform._31 = (camera->viewOffset.x * camera->recipViewWindow.x);
    _RwD3D9D3D9ProjTransform._32 = camera->viewOffset.y * camera->recipViewWindow.y;

    _RwD3D9D3D9ProjTransform._41 = -(camera->viewOffset.x * camera->recipViewWindow.x);
    _RwD3D9D3D9ProjTransform._42 = -(camera->viewOffset.y * camera->recipViewWindow.y);

    if (camera->projectionType == rwPARALLEL)
    {
        _RwD3D9D3D9ProjTransform._33 = 1.0f / (camera->farPlane - camera->nearPlane);
        _RwD3D9D3D9ProjTransform._34 = 0.0f;
        _RwD3D9D3D9ProjTransform._44 = 1.0f;
    }
    else
    {
        _RwD3D9D3D9ProjTransform._33 = camera->farPlane / (camera->farPlane - camera->nearPlane);
        _RwD3D9D3D9ProjTransform._34 = 1.0f;
        _RwD3D9D3D9ProjTransform._44 = 0.0f;
    }

    _RwD3D9D3D9ProjTransform._43 = -_RwD3D9D3D9ProjTransform._33 * camera->nearPlane;

    RwD3D9SetTransform(D3DTS_PROJECTION, &_RwD3D9D3D9ProjTransform);

    _RwD3D9ActiveViewProjTransform = NULL;

    raster = RwCameraGetRaster(camera);
    topRaster = RwRasterGetParent(raster);
    topRasterExt = RASTEREXTFROMRASTER(topRaster);

    if (topRasterExt->swapChain)
    {
        RwRaster *zRaster;

        GetClientRect(topRasterExt->window, &rect);

        if (!rect.right || !rect.bottom)
        {
            return FALSE;
        }

        if (rect.right == topRaster->originalWidth && rect.bottom == topRaster->originalHeight)
        {
            zRaster = RwCameraGetZRaster(camera);

            if (zRaster && zRaster == RwRasterGetParent(zRaster))
            {
                if (rect.right != zRaster->width || rect.bottom != zRaster->height)
                {
                    RwCameraSetZRaster(camera, NULL);
                    RwRasterDestroy(zRaster);

                    zRaster = RwRasterCreate(rect.right, rect.bottom, 0, rwRASTERTYPEZBUFFER);
                    if (zRaster)
                    {
                        RwCameraSetZRaster(camera, zRaster);
                    }
                }
            }
        }
        else
        {
            if (raster == topRaster)
            {
                RwD3D9CameraAttachWindow(camera, topRasterExt->window);

                raster = RwCameraGetRaster(camera);
                topRasterExt = RASTEREXTFROMRASTER(RwRasterGetParent(raster));
            }

            zRaster = RwCameraGetZRaster(camera);
        }

        _rwD3D9SetRenderTarget(0, topRasterExt->texture);

        if (zRaster)
        {
            _rwD3D9SetDepthStencilSurface(RASTEREXTFROMRASTER(RwRasterGetParent(zRaster))->texture);
        }
        else
        {
            _rwD3D9SetDepthStencilSurface(NULL);
        }
    }
    else
    {
        GetClientRect(WindowHandle, &rect);

        if (!rect.right || !rect.bottom || IsIconic(WindowHandle))
        {
            return FALSE;
        }

        if ((RwUInt32)rect.right != _RwD3D9AdapterInformation.mode.Width ||
            (RwUInt32)rect.bottom != _RwD3D9AdapterInformation.mode.Height)
        {
            RwBool restored;

            D3D9DeviceReleaseVideoMemory();

            if (SUCCEEDED(IDirect3DDevice9_TestCooperativeLevel(_RwD3DDevice)) && Present.Windowed)
            {
                Present.BackBufferWidth = rect.right;
                Present.BackBufferHeight = rect.bottom;
            }

            restored = FALSE;
            if (SUCCEEDED(IDirect3DDevice9_Reset(_RwD3DDevice, &Present)))
            {
                restored = D3D9RestoreVideoMemory();
                if (!restored)
                {
                    D3D9DeviceReleaseVideoMemory();
                }
            }

            if (!restored)
            {
                if (!Present.Windowed)
                {
                    return FALSE;
                }

                Present.BackBufferWidth = _RwD3D9AdapterInformation.mode.Width;
                Present.BackBufferHeight = _RwD3D9AdapterInformation.mode.Height;

                if (FAILED(IDirect3DDevice9_Reset(_RwD3DDevice, &Present)))
                {
                    return FALSE;
                }

                rect.right = rect.left + _RwD3D9AdapterInformation.mode.Width;
                rect.bottom = rect.top + _RwD3D9AdapterInformation.mode.Height;

                if (GetWindowLong(WindowHandle, GWL_STYLE) & WS_MAXIMIZE)
                {
                    SetWindowLong(WindowHandle, GWL_STYLE, GetWindowLong(WindowHandle, GWL_STYLE) & ~WS_MAXIMIZE);
                }

                AdjustWindowRectEx(&rect, GetWindowLong(WindowHandle, GWL_STYLE), GetMenu(WindowHandle) != NULL,
                                   GetWindowLong(WindowHandle, GWL_EXSTYLE));

                SetWindowPos(WindowHandle, NULL, rect.left, rect.bottom, rect.right - rect.left,
                             rect.bottom - rect.top, SWP_NOMOVE | SWP_NOZORDER);

                D3D9RestoreVideoMemory();
            }
            else
            {
                _RwD3D9AdapterInformation.mode.Width = rect.right;
                _RwD3D9AdapterInformation.mode.Height = rect.bottom;
            }
        }

        if (topRaster->cType == rwRASTERTYPECAMERATEXTURE)
        {
            LPDIRECT3DSURFACE9 surface;
            D3DSURFACE_DESC desc;

            if (topRasterExt->cube)
            {
                IDirect3DCubeTexture9_GetCubeMapSurface((LPDIRECT3DCUBETEXTURE9)topRasterExt->texture,
                                                        (D3DCUBEMAP_FACES)topRasterExt->face, 0, &surface);
            }
            else
            {
                IDirect3DTexture9_GetSurfaceLevel((LPDIRECT3DTEXTURE9)topRasterExt->texture, 0, &surface);
            }

            IDirect3DSurface9_GetDesc(surface, &desc);

            if (desc.Usage & D3DUSAGE_RENDERTARGET)
            {
                RwRaster *zRaster;

                _rwD3D9SetRenderTarget(0, surface);

                zRaster = RwCameraGetZRaster(camera);
                if (zRaster)
                {
                    const RwRaster *zTopRaster = RwRasterGetParent(zRaster);
                    const _rwD3D9RasterExt *zRasterExt = RASTEREXTFROMRASTER(zTopRaster);

                    if (RwRasterGetType(zTopRaster) == rwRASTERTYPEZBUFFER)
                    {
                        _rwD3D9SetDepthStencilSurface(zRasterExt->texture);
                    }
                    else
                    {
                        LPDIRECT3DSURFACE9 zSurface;

                        IDirect3DTexture9_GetSurfaceLevel((LPDIRECT3DTEXTURE9)zRasterExt->texture, 0, &zSurface);

                        _rwD3D9SetDepthStencilSurface(zSurface);

                        IDirect3DSurface9_Release(zSurface);
                    }
                }
                else
                {
                    _rwD3D9SetDepthStencilSurface(NULL);
                }
            }
            else
            {
                /* Not a render target: render to the back buffer and copy it over at the end */
                NeedToCopyFromBackBuffer = TRUE;

                _rwD3D9SetRenderTarget(0, _RwD3D9RenderSurface);
                _rwD3D9SetDepthStencilSurface(_RwD3D9DepthStencilSurface);
            }

            IDirect3DSurface9_Release(surface);
        }
        else
        {
            _rwD3D9SetRenderTarget(0, _RwD3D9RenderSurface);
            _rwD3D9SetDepthStencilSurface(_RwD3D9DepthStencilSurface);
        }
    }

    viewport.X = raster->nOffsetX;
    viewport.Y = raster->nOffsetY;
    viewport.Width = raster->width;
    viewport.Height = raster->height;
    viewport.MinZ = 0.0f;
    viewport.MaxZ = 1.0f;

    IDirect3DDevice9_SetViewport(_RwD3DDevice, &viewport);

    return _rwD3D9BeginScene();
}

/* A StretchRect for each filter: cl merges the two calls up to the filter's push (push 1 or push edi), as the original
   has it, where one call with the filter as a ?: gives a neg/sbb */
RwBool
_rwD3D9CameraEndUpdate(void *out __RWUNUSED__, void *inOut __RWUNUSED__, RwInt32 in __RWUNUSED__)
{
    RwRaster *raster = RwCameraGetRaster(dgGGlobals.curCamera);
    RwRaster *topRaster = raster->parent;
    const _rwD3D9RasterExt *rasExt = RASTEREXTFROMRASTER(topRaster);

    /* A camera texture drawn to the back buffer gets copied to its texture */
    if (rasExt->swapChain == NULL && topRaster->cType == rwRASTERTYPECAMERATEXTURE && NeedToCopyFromBackBuffer)
    {
        LPDIRECT3DSURFACE9 surface;
        RECT rect;

        if (rasExt->cube)
        {
            IDirect3DCubeTexture9_GetCubeMapSurface((LPDIRECT3DCUBETEXTURE9)rasExt->texture,
                                                    (D3DCUBEMAP_FACES)rasExt->face, 0, &surface);
        }
        else
        {
            IDirect3DTexture9_GetSurfaceLevel((LPDIRECT3DTEXTURE9)rasExt->texture, 0, &surface);
        }

        rect.left = raster->nOffsetX;
        rect.top = raster->nOffsetY;
        rect.right = rect.left + raster->width;
        rect.bottom = rect.top + raster->height;

        if (_RwD3D9DeviceCaps.StretchRectFilterCaps & (D3DPTFILTERCAPS_MINFPOINT | D3DPTFILTERCAPS_MAGFPOINT))
        {
            IDirect3DDevice9_StretchRect(_RwD3DDevice, _RwD3D9RenderSurface, &rect, surface, &rect, D3DTEXF_POINT);
        }
        else
        {
            IDirect3DDevice9_StretchRect(_RwD3DDevice, _RwD3D9RenderSurface, &rect, surface, &rect, D3DTEXF_NONE);
        }

        IDirect3DSurface9_Release(surface);

        NeedToCopyFromBackBuffer = FALSE;
    }

    dgGGlobals.curCamera = NULL;

    return TRUE;
}

RwBool
_rwD3D9RasterShowRaster(void *raster, void *inOut __RWUNUSED__, RwInt32 flags)
{
    const _rwD3D9RasterExt *rasExt;
    HRESULT hr;
    RwBool reset;

    if (InsideScene)
    {
        IDirect3DDevice9_EndScene(_RwD3DDevice);

        InsideScene = FALSE;
    }

    /* Waiting for the vertical blank takes a reset */
    reset = FALSE;

    if (flags & rwRASTERFLIPWAITVSYNC)
    {
        if (Present.PresentationInterval == D3DPRESENT_INTERVAL_IMMEDIATE)
        {
            Present.PresentationInterval = D3DPRESENT_INTERVAL_ONE;
            reset = TRUE;
        }
    }
    else if (Present.PresentationInterval == D3DPRESENT_INTERVAL_ONE)
    {
        Present.PresentationInterval = D3DPRESENT_INTERVAL_IMMEDIATE;
        reset = TRUE;
    }

    if (reset)
    {
        D3D9DeviceReleaseVideoMemory();
        IDirect3DDevice9_Reset(_RwD3DDevice, &Present);
        D3D9RestoreVideoMemory();
    }

    rasExt = RASTEREXTFROMRASTER(((RwRaster *)raster)->parent);

    if (rasExt->swapChain != NULL)
    {
        hr = IDirect3DSwapChain9_Present(rasExt->swapChain, NULL, NULL, NULL, NULL, 0);
    }
    else
    {
        hr = IDirect3DDevice9_Present(_RwD3DDevice, NULL, NULL, NULL, NULL);
    }

    if (hr == D3DERR_DEVICELOST)
    {
        hr = IDirect3DDevice9_TestCooperativeLevel(_RwD3DDevice);

        if (hr == D3DERR_DEVICENOTRESET)
        {
            D3D9DeviceReleaseVideoMemory();
            IDirect3DDevice9_Reset(_RwD3DDevice, &Present);
            D3D9RestoreVideoMemory();
        }
    }

    _rwD3D9DynamicVertexBufferManagerForceDiscard();

    return SUCCEEDED(hr);
}

RwDevice *
_rwDeviceGetHandle(void)
{
    static RwDevice rwD3D9DriverDevice = {
        1.0f,
        D3D9System,
        0.0f,
        1.0f,
        _rwD3D9RWSetRenderState,
        _rwD3D9RWGetRenderState,
        _rwD3D9Im2DRenderLine,
        _rwD3D9Im2DRenderTriangle,
        _rwD3D9Im2DRenderPrimitive,
        _rwD3D9Im2DRenderIndexedPrimitive,
        NULL,
        NULL,
        NULL,
        NULL,
    };

    return &rwD3D9DriverDevice;
}

RwBool
RwD3D9DeviceSupportsDXTTexture(void)
{
    RwBool result = FALSE;

    if (SUCCEEDED(IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                               _RwD3D9AdapterInformation.mode.Format, 0, D3DRTYPE_TEXTURE,
                                               D3DFMT_DXT1)) ||
        SUCCEEDED(IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                               _RwD3D9AdapterInformation.mode.Format, 0, D3DRTYPE_TEXTURE,
                                               D3DFMT_DXT2)) ||
        SUCCEEDED(IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                               _RwD3D9AdapterInformation.mode.Format, 0, D3DRTYPE_TEXTURE,
                                               D3DFMT_DXT3)) ||
        SUCCEEDED(IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                               _RwD3D9AdapterInformation.mode.Format, 0, D3DRTYPE_TEXTURE,
                                               D3DFMT_DXT4)) ||
        SUCCEEDED(IDirect3D9_CheckDeviceFormat(_RwDirect3DObject, _RwD3DAdapterIndex, _RwD3DAdapterType,
                                               _RwD3D9AdapterInformation.mode.Format, 0, D3DRTYPE_TEXTURE,
                                               D3DFMT_DXT5)))
    {
        result = TRUE;
    }

    return result;
}

void
RwD3D9SetStencilClear(RwUInt32 stencilClear)
{
    StencilClearValue = stencilClear;
}

RwUInt32
RwD3D9GetStencilClear(void)
{
    return StencilClearValue;
}

/* The render targets are cleared in a loop, whose 0 the stream loop counts on from */
void *
RwD3D9GetCurrentD3DDevice(void)
{
    RwUInt32 n;

    for (n = 0; n < MAX_RENDER_TARGETS; n++)
    {
        CurrentRenderSurface[n] = NULL;
    }

    CurrentDepthStencilSurface = NULL;

    D3D9ClearCacheShaders();
    D3D9ClearCacheMatrix();
    D3D9ClearCacheLights();

    return _RwD3DDevice;
}

void *
RwD3D9GetCurrentD3DRenderTarget(RwUInt32 index)
{
    return CurrentRenderSurface[index];
}

RwBool
RwD3D9SetRenderTarget(RwUInt32 index, RwRaster *raster)
{
    LPDIRECT3DSURFACE9 surface = NULL;
    RwBool result;

    if (raster != NULL)
    {
        const _rwD3D9RasterExt *rasExt = RASTEREXTFROMRASTER(raster->parent);

        if (rasExt->cube)
        {
            IDirect3DCubeTexture9_GetCubeMapSurface((LPDIRECT3DCUBETEXTURE9)rasExt->texture,
                                                    (D3DCUBEMAP_FACES)rasExt->face, 0, &surface);
        }
        else
        {
            IDirect3DTexture9_GetSurfaceLevel((LPDIRECT3DTEXTURE9)rasExt->texture, 0, &surface);
        }
    }

    result = _rwD3D9SetRenderTarget(index, surface);

    if (surface != NULL)
    {
        IDirect3DSurface9_Release(surface);
    }

    return result;
}

void
_rwD3D9SetFVF(RwUInt32 fvf)
{
    if (_rwD3D9LastFVFUsed != fvf)
    {
        if (FAILED(IDirect3DDevice9_SetFVF(_RwD3DDevice, fvf)))
        {
            _rwD3D9LastFVFUsed = 0xffffffff;
        }
        else
        {
            _rwD3D9LastFVFUsed = fvf;
        }

        _rwD3D9LastVertexDeclarationUsed = (void *)0xffffffff;
    }
}

void
_rwD3D9SetVertexDeclaration(void *vertexDeclaration)
{
    if (_rwD3D9LastVertexDeclarationUsed != vertexDeclaration)
    {
        if (FAILED(IDirect3DDevice9_SetVertexDeclaration(_RwD3DDevice, vertexDeclaration)))
        {
            _rwD3D9LastVertexDeclarationUsed = (void *)0xffffffff;
        }
        else
        {
            _rwD3D9LastVertexDeclarationUsed = vertexDeclaration;
        }

        _rwD3D9LastFVFUsed = 0xffffffff;
    }
}

void
_rwD3D9SetVertexShader(void *shader)
{
    if (_rwD3D9LastVertexShaderUsed != shader)
    {
        if (FAILED(IDirect3DDevice9_SetVertexShader(_RwD3DDevice, shader)))
        {
            _rwD3D9LastVertexShaderUsed = (void *)0xffffffff;
        }
        else
        {
            _rwD3D9LastVertexShaderUsed = shader;
        }
    }
}

void
_rwD3D9SetPixelShader(void *shader)
{
    if (_rwD3D9LastPixelShaderUsed != shader)
    {
        if (FAILED(IDirect3DDevice9_SetPixelShader(_RwD3DDevice, shader)))
        {
            _rwD3D9LastPixelShaderUsed = (void *)0xffffffff;
        }
        else
        {
            _rwD3D9LastPixelShaderUsed = shader;
        }
    }
}

void
RwD3D9SetStreamSource(RwUInt32 streamNumber, void *streamData, RwUInt32 offset, RwUInt32 stride)
{
    if (LastVertexStreamUsed[streamNumber].vertexBuffer != streamData ||
        LastVertexStreamUsed[streamNumber].offset != offset || LastVertexStreamUsed[streamNumber].stride != stride)
    {
        LastVertexStreamUsed[streamNumber].vertexBuffer = streamData;
        LastVertexStreamUsed[streamNumber].offset = offset;
        LastVertexStreamUsed[streamNumber].stride = stride;

        IDirect3DDevice9_SetStreamSource(_RwD3DDevice, streamNumber, streamData, offset, stride);
    }
}

void
_rwD3D9SetStreams(const RxD3D9VertexStream *streams, RwBool useOffsets)
{
    RwUInt32 n;

    if (useOffsets == FALSE)
    {
        for (n = 0; n < RWD3D9_MAX_VERTEX_STREAMS; n++)
        {
            void *vertexBuffer = streams[n].vertexBuffer;

            if (vertexBuffer != NULL)
            {
                if (LastVertexStreamUsed[n].vertexBuffer != vertexBuffer ||
                    LastVertexStreamUsed[n].offset != 0 || LastVertexStreamUsed[n].stride != streams[n].stride)
                {
                    LastVertexStreamUsed[n].vertexBuffer = vertexBuffer;
                    LastVertexStreamUsed[n].offset = 0;
                    LastVertexStreamUsed[n].stride = streams[n].stride;

                    IDirect3DDevice9_SetStreamSource(_RwD3DDevice, n, vertexBuffer, 0, streams[n].stride);
                }
            }
            else if (LastVertexStreamUsed[n].vertexBuffer != NULL)
            {
                LastVertexStreamUsed[n].vertexBuffer = NULL;
                LastVertexStreamUsed[n].offset = 0;
                LastVertexStreamUsed[n].stride = 0;

                IDirect3DDevice9_SetStreamSource(_RwD3DDevice, n, NULL, 0, 0);
            }
        }
    }
    else
    {
        for (n = 0; n < RWD3D9_MAX_VERTEX_STREAMS; n++)
        {
            void *vertexBuffer = streams[n].vertexBuffer;

            if (vertexBuffer != NULL)
            {
                if (LastVertexStreamUsed[n].vertexBuffer != vertexBuffer ||
                    LastVertexStreamUsed[n].offset != streams[n].offset ||
                    LastVertexStreamUsed[n].stride != streams[n].stride)
                {
                    LastVertexStreamUsed[n].vertexBuffer = vertexBuffer;
                    LastVertexStreamUsed[n].offset = streams[n].offset;
                    LastVertexStreamUsed[n].stride = streams[n].stride;

                    IDirect3DDevice9_SetStreamSource(_RwD3DDevice, n, vertexBuffer, streams[n].offset,
                                                     streams[n].stride);
                }
            }
            else if (LastVertexStreamUsed[n].vertexBuffer != NULL)
            {
                LastVertexStreamUsed[n].vertexBuffer = NULL;
                LastVertexStreamUsed[n].offset = 0;
                LastVertexStreamUsed[n].stride = 0;

                IDirect3DDevice9_SetStreamSource(_RwD3DDevice, n, NULL, 0, 0);
            }
        }
    }
}

void
_rwD3D9SetIndices(void *indexBuffer)
{
    if (_rwD3D9LastIndexBufferUsed != indexBuffer)
    {
        _rwD3D9LastIndexBufferUsed = indexBuffer;

        IDirect3DDevice9_SetIndices(_RwD3DDevice, indexBuffer);
    }
}

void
_rwD3D9DrawIndexedPrimitiveUP(RwUInt32 primitiveType, RwUInt32 minIndex, RwUInt32 numVertices,
                              RwUInt32 primitiveCount, const void *indexData, const void *vertexStreamZeroData,
                              RwUInt32 vertexStreamZeroStride)
{
    RwD3D9SetStreamSource(0, NULL, 0, 0);
    _rwD3D9SetIndices(NULL);
    _rwD3D9RenderStateFlushCache();
    IDirect3DDevice9_DrawIndexedPrimitiveUP(_RwD3DDevice, primitiveType, minIndex, numVertices, primitiveCount,
                                            indexData, D3DFMT_INDEX16, vertexStreamZeroData, vertexStreamZeroStride);
}

void
_rwD3D9DrawPrimitiveUP(RwUInt32 primitiveType, RwUInt32 primitiveCount, const void *vertexStreamZeroData,
                       RwUInt32 vertexStreamZeroStride)
{
    RwD3D9SetStreamSource(0, NULL, 0, 0);
    _rwD3D9SetIndices(NULL);
    _rwD3D9RenderStateFlushCache();
    IDirect3DDevice9_DrawPrimitiveUP(_RwD3DDevice, primitiveType, primitiveCount, vertexStreamZeroData,
                                     vertexStreamZeroStride);
}

void
_rwD3D9DrawIndexedPrimitive(RwUInt32 primitiveType, RwInt32 baseVertexIndex, RwUInt32 minIndex, RwUInt32 numVertices,
                            RwUInt32 startIndex, RwUInt32 primitiveCount)
{
    _rwD3D9RenderStateFlushCache();
    IDirect3DDevice9_DrawIndexedPrimitive(_RwD3DDevice, primitiveType, baseVertexIndex, minIndex, numVertices,
                                          startIndex, primitiveCount);
}

void
_rwD3D9DrawPrimitive(RwUInt32 primitiveType, RwUInt32 startVertex, RwUInt32 primitiveCount)
{
    _rwD3D9RenderStateFlushCache();
    IDirect3DDevice9_DrawPrimitive(_RwD3DDevice, primitiveType, startVertex, primitiveCount);
}

/* A placeholder name: its callers inline it, and the SDK's object has no symbol for it. The original compares a dword
   at a time with a counter, where memcmp gives repe cmpsd or cmpsb */
static RwBool
D3D9MemoryEqual(const void *a, const void *b, RwUInt32 size)
{
    const RwUInt32 *current = (const RwUInt32 *)b;
    const RwUInt32 *last = (const RwUInt32 *)a;
    RwUInt32 n = size / sizeof(RwUInt32);

    while (n)
    {
        if (*last != *current)
        {
            return FALSE;
        }
        last++;
        current++;
        n--;
    }

    return TRUE;
}

RwBool
RwD3D9SetTransform(RwUInt32 state, const void *matrix)
{
    HRESULT hr;

    if (matrix != NULL)
    {
        if (LastMatrixUsed[state] != NULL && D3D9MemoryEqual(LastMatrixUsed[state], matrix, sizeof(D3DMATRIX)))
        {
            return TRUE;
        }

        if (LastMatrixUsed[state] == NULL)
        {
            LastMatrixUsed[state] =
                (D3DMATRIX *)RwFreeListAlloc(MatrixFreeList, rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);
        }

        memcpy(LastMatrixUsed[state], matrix, sizeof(D3DMATRIX));

        hr = IDirect3DDevice9_SetTransform(_RwD3DDevice, state, matrix);

        if (state == D3DTS_WORLD)
        {
            LastWorldMatrixUsedIdentity = FALSE;
        }
    }
    else
    {
        if (LastMatrixUsed[state] != NULL &&
            D3D9MemoryEqual(LastMatrixUsed[state], &IdentityMatrix, sizeof(D3DMATRIX)))
        {
            return TRUE;
        }

        if (LastMatrixUsed[state] == NULL)
        {
            LastMatrixUsed[state] =
                (D3DMATRIX *)RwFreeListAlloc(MatrixFreeList, rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE);
        }

        memcpy(LastMatrixUsed[state], &IdentityMatrix, sizeof(D3DMATRIX));

        hr = IDirect3DDevice9_SetTransform(_RwD3DDevice, state, &IdentityMatrix);

        if (state == D3DTS_WORLD)
        {
            LastWorldMatrixUsedIdentity = TRUE;
        }
    }

    return SUCCEEDED(hr);
}

void
RwD3D9GetTransform(RwUInt32 state, void *matrix)
{
    if (matrix != NULL)
    {
        if (LastMatrixUsed[state] != NULL)
        {
            memcpy(matrix, LastMatrixUsed[state], sizeof(D3DMATRIX));
        }
        else
        {
            memcpy(matrix, &IdentityMatrix, sizeof(D3DMATRIX));
        }
    }
}

RwBool
RwD3D9SetTransformWorld(const RwMatrix *matrix)
{
    /* 8-byte aligned: the SDK object's .data is 8-aligned with it at +0xb8, right after rwD3D9DriverDevice, as the
       exe has it (16 would put it at +0xc0). The over-alignment still gives the function its ebp frame */
    static __declspec(align(8)) D3DMATRIX d3dMatrix = {0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                                  0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f};
    HRESULT hr;

    if (matrix != NULL && !rwMatrixTestFlags(matrix, rwMATRIXINTERNALIDENTITY))
    {
        d3dMatrix.m[0][0] = matrix->right.x;
        d3dMatrix.m[0][1] = matrix->right.y;
        d3dMatrix.m[0][2] = matrix->right.z;

        d3dMatrix.m[1][0] = matrix->up.x;
        d3dMatrix.m[1][1] = matrix->up.y;
        d3dMatrix.m[1][2] = matrix->up.z;

        d3dMatrix.m[2][0] = matrix->at.x;
        d3dMatrix.m[2][1] = matrix->at.y;
        d3dMatrix.m[2][2] = matrix->at.z;

        d3dMatrix.m[3][0] = matrix->pos.x;
        d3dMatrix.m[3][1] = matrix->pos.y;
        d3dMatrix.m[3][2] = matrix->pos.z;

        if (!LastWorldMatrixUsedIdentity &&
            D3D9MemoryEqual(LastMatrixUsed[D3DTS_WORLD], &d3dMatrix, sizeof(D3DMATRIX)))
        {
            return TRUE;
        }

        memcpy(LastMatrixUsed[D3DTS_WORLD], &d3dMatrix, sizeof(D3DMATRIX));

        hr = IDirect3DDevice9_SetTransform(_RwD3DDevice, D3DTS_WORLD, &d3dMatrix);

        LastWorldMatrixUsedIdentity = FALSE;

        return SUCCEEDED(hr);
    }
    else if (!LastWorldMatrixUsedIdentity)
    {
        memcpy(LastMatrixUsed[D3DTS_WORLD], &IdentityMatrix, sizeof(D3DMATRIX));

        hr = IDirect3DDevice9_SetTransform(_RwD3DDevice, D3DTS_WORLD, &IdentityMatrix);

        LastWorldMatrixUsedIdentity = TRUE;

        return SUCCEEDED(hr);
    }

    return TRUE;
}

/* The cache test's result goes in a flag, tested once after the growing (#1915, VC6 blocks log): VC6 threads the
   growing's path past that test straight into the copy (`retarget known`), so the compare's block, laid out after the
   growing, falls into the copy, with `return TRUE` last, as in the original. `else if (_rwD3D9LightsEqual(...)) return
   TRUE;` leaves a jump between the compare and the copy, so the layout `pull`s the copy up after the growing and the
   compare goes after the function's return (168 bytes) */
RwBool
RwD3D9SetLight(RwInt32 index, const void *light)
{
    RwBool equal = FALSE;

    if (index >= MaxNumLights)
    {
        RwInt32 n = MaxNumLights;

        MaxNumLights = index + 1;

        if (LightsCache != NULL)
        {
            LightsCache = (_rwD3D9LightCacheEntry *)RwRealloc(LightsCache,
                                                              MaxNumLights * sizeof(_rwD3D9LightCacheEntry),
                                                              rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE |
                                                                  rwMEMHINTFLAG_RESIZABLE);
        }
        else
        {
            LightsCache = (_rwD3D9LightCacheEntry *)RwMalloc(MaxNumLights * sizeof(_rwD3D9LightCacheEntry),
                                                             rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE |
                                                                 rwMEMHINTFLAG_RESIZABLE);
        }

        for (; n < MaxNumLights; n++)
        {
            LightsCache[n].enabled = FALSE;
        }
    }
    else
    {
        equal = _rwD3D9LightsEqual((const D3DLIGHT9 *)light, &LightsCache[index].light);
    }

    if (!equal)
    {
        memcpy(&LightsCache[index].light, light, sizeof(D3DLIGHT9));

        return SUCCEEDED(IDirect3DDevice9_SetLight(_RwD3DDevice, index, (const D3DLIGHT9 *)light));
    }

    return TRUE;
}

RwBool
_rwD3D9ForceLight(RwInt32 index, const void *light)
{
    if (index >= MaxNumLights)
    {
        RwInt32 n = MaxNumLights;

        MaxNumLights = index + 1;

        if (LightsCache != NULL)
        {
            LightsCache = (_rwD3D9LightCacheEntry *)RwRealloc(LightsCache,
                                                              MaxNumLights * sizeof(_rwD3D9LightCacheEntry),
                                                              rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE |
                                                                  rwMEMHINTFLAG_RESIZABLE);
        }
        else
        {
            LightsCache = (_rwD3D9LightCacheEntry *)RwMalloc(MaxNumLights * sizeof(_rwD3D9LightCacheEntry),
                                                             rwMEMHINTDUR_EVENT | rwID_DRIVERMODULE |
                                                                 rwMEMHINTFLAG_RESIZABLE);
        }

        for (; n < MaxNumLights; n++)
        {
            LightsCache[n].enabled = FALSE;
        }
    }

    memcpy(&LightsCache[index].light, light, sizeof(D3DLIGHT9));

    return SUCCEEDED(IDirect3DDevice9_SetLight(_RwD3DDevice, index, (const D3DLIGHT9 *)light));
}

void
RwD3D9GetLight(RwInt32 index, void *light)
{
    if (index < MaxNumLights)
    {
        memcpy(light, &LightsCache[index].light, sizeof(D3DLIGHT9));
    }
    else
    {
        memset(light, 0, sizeof(D3DLIGHT9));
    }
}

RwBool
RwD3D9EnableLight(RwInt32 index, RwBool enable)
{
    if (index < MaxNumLights && LightsCache[index].enabled != enable)
    {
        LightsCache[index].enabled = enable;

        return SUCCEEDED(IDirect3DDevice9_LightEnable(_RwD3DDevice, index, enable));
    }

    return TRUE;
}

RwBool
_rwD3D9LightsEqual(const D3DLIGHT9 *light0, const D3DLIGHT9 *light1)
{
    if (light0->Type != light1->Type || FLOATASINT(light0->Diffuse.r) != FLOATASINT(light1->Diffuse.r) ||
        FLOATASINT(light0->Diffuse.g) != FLOATASINT(light1->Diffuse.g) ||
        FLOATASINT(light0->Diffuse.b) != FLOATASINT(light1->Diffuse.b))
    {
        return FALSE;
    }

    switch (light0->Type)
    {
    case D3DLIGHT_POINT:
        if (FLOATASINT(light0->Position.x) != FLOATASINT(light1->Position.x) ||
            FLOATASINT(light0->Position.y) != FLOATASINT(light1->Position.y) ||
            FLOATASINT(light0->Position.z) != FLOATASINT(light1->Position.z) ||
            FLOATASINT(light0->Range) != FLOATASINT(light1->Range))
        {
            return FALSE;
        }
        break;

    case D3DLIGHT_SPOT:
        if (FLOATASINT(light0->Position.x) != FLOATASINT(light1->Position.x) ||
            FLOATASINT(light0->Position.y) != FLOATASINT(light1->Position.y) ||
            FLOATASINT(light0->Position.z) != FLOATASINT(light1->Position.z) ||
            FLOATASINT(light0->Direction.x) != FLOATASINT(light1->Direction.x) ||
            FLOATASINT(light0->Direction.y) != FLOATASINT(light1->Direction.y) ||
            FLOATASINT(light0->Direction.z) != FLOATASINT(light1->Direction.z) ||
            FLOATASINT(light0->Range) != FLOATASINT(light1->Range) ||
            FLOATASINT(light0->Theta) != FLOATASINT(light1->Theta) ||
            FLOATASINT(light0->Phi) != FLOATASINT(light1->Phi))
        {
            return FALSE;
        }
        break;

    case D3DLIGHT_DIRECTIONAL:
        if (FLOATASINT(light0->Direction.x) != FLOATASINT(light1->Direction.x) ||
            FLOATASINT(light0->Direction.y) != FLOATASINT(light1->Direction.y) ||
            FLOATASINT(light0->Direction.z) != FLOATASINT(light1->Direction.z))
        {
            return FALSE;
        }
        break;
    }

    return TRUE;
}

RwInt32
_rwD3D9FindSimilarLight(const void *light)
{
    RwInt32 index;

    for (index = 0; index < MaxNumLights; index++)
    {
        if (_rwD3D9LightsEqual((const D3DLIGHT9 *)light, &LightsCache[index].light))
        {
            break;
        }
    }

    if (index < MaxNumLights)
    {
        return index;
    }

    return -1;
}

/* The SDK's object has RwD3D9IndexBufferCreate (16-bit indices) before this. The game has its own RwD3D9IndexBufferCreate
   (4c9970, which calls gtaD3D9IndexBufferCreate), so the SDK's isn't linked in, and this one is left unreferenced */
RwBool
_rwD3D9IndexBuffer32bitsCreate(RwUInt32 numIndices, void **indexBuffer)
{
    return SUCCEEDED(IDirect3DDevice9_CreateIndexBuffer(_RwD3DDevice, numIndices * sizeof(RwUInt32),
                                                        D3DUSAGE_WRITEONLY, D3DFMT_INDEX32, D3DPOOL_MANAGED,
                                                        (LPDIRECT3DINDEXBUFFER9 *)indexBuffer, NULL));
}

RwBool
RwD3D9CreateVertexDeclaration(const void *elements, void **vertexdeclaration)
{
    const D3DVERTEXELEMENT9 *element = (const D3DVERTEXELEMENT9 *)elements;
    RwUInt32 numElements = 0;
    RwUInt32 n;

    while (element->Type != D3DDECLTYPE_UNUSED)
    {
        element++;
        numElements++;
    }

    numElements++;

    for (n = 0; n < NumVertexDeclarations; n++)
    {
        if (VertexDeclarations[n].numElements == numElements &&
            D3D9MemoryEqual(VertexDeclarations[n].elements, elements, numElements * sizeof(D3DVERTEXELEMENT9)))
        {
            break;
        }
    }

    if (n >= NumVertexDeclarations)
    {
        if (NumVertexDeclarations >= MaxVertexDeclarations)
        {
            MaxVertexDeclarations += 16;

            if (VertexDeclarations == NULL)
            {
                VertexDeclarations = (_rwD3D9VertexDeclarationItem *)RwMalloc(
                    MaxVertexDeclarations * sizeof(_rwD3D9VertexDeclarationItem),
                    rwMEMHINTDUR_GLOBAL | rwID_DRIVERMODULE | rwMEMHINTFLAG_RESIZABLE);
            }
            else
            {
                VertexDeclarations = (_rwD3D9VertexDeclarationItem *)RwRealloc(
                    VertexDeclarations, MaxVertexDeclarations * sizeof(_rwD3D9VertexDeclarationItem),
                    rwMEMHINTDUR_GLOBAL | rwID_DRIVERMODULE | rwMEMHINTFLAG_RESIZABLE);
            }
        }

        if (SUCCEEDED(IDirect3DDevice9_CreateVertexDeclaration(_RwD3DDevice, (const D3DVERTEXELEMENT9 *)elements,
                                                               (LPDIRECT3DVERTEXDECLARATION9 *)vertexdeclaration)))
        {
            VertexDeclarations[NumVertexDeclarations].vertexdeclaration = *vertexdeclaration;
            VertexDeclarations[NumVertexDeclarations].numElements = numElements;
            VertexDeclarations[NumVertexDeclarations].elements = (D3DVERTEXELEMENT9 *)RwMalloc(
                numElements * sizeof(D3DVERTEXELEMENT9), rwMEMHINTDUR_GLOBAL | rwID_DRIVERMODULE);
            memcpy(VertexDeclarations[NumVertexDeclarations].elements, elements,
                   numElements * sizeof(D3DVERTEXELEMENT9));

            NumVertexDeclarations++;
        }
        else
        {
            *vertexdeclaration = NULL;
        }
    }
    else
    {
        if (VertexDeclarations[n].vertexdeclaration != NULL)
        {
            IDirect3DVertexDeclaration9_AddRef(VertexDeclarations[n].vertexdeclaration);
        }
        else
        {
            IDirect3DDevice9_CreateVertexDeclaration(_RwD3DDevice, VertexDeclarations[n].elements,
                                                     &VertexDeclarations[n].vertexdeclaration);
        }

        *vertexdeclaration = VertexDeclarations[n].vertexdeclaration;
    }

    return (*vertexdeclaration != NULL);
}

void
RwD3D9DeleteVertexDeclaration(void *vertexdeclaration)
{
    RwUInt32 n;

    for (n = 0; n < NumVertexDeclarations; n++)
    {
        if (VertexDeclarations[n].vertexdeclaration == vertexdeclaration)
        {
            if (IDirect3DVertexDeclaration9_Release(VertexDeclarations[n].vertexdeclaration) <= 0)
            {
                VertexDeclarations[n].vertexdeclaration = NULL;
            }

            break;
        }
    }
}

RwBool
RwD3D9CreateVertexShader(const RwUInt32 *function, void **shader)
{
    HRESULT hr;

    hr = IDirect3DDevice9_CreateVertexShader(_RwD3DDevice, (const DWORD *)function,
                                             (LPDIRECT3DVERTEXSHADER9 *)shader);

    if (SUCCEEDED(hr))
    {
        _rwD3D9LastVertexShaderUsed = (void *)0xffffffff;
    }

    return SUCCEEDED(hr);
}

void
RwD3D9DeleteVertexShader(void *shader)
{
    IDirect3DVertexShader9_Release((LPDIRECT3DVERTEXSHADER9)shader);
}

void
_rwD3D9SetVertexShaderConstant(RwUInt32 registerAddress, const void *constantData, RwUInt32 constantCount)
{
    IDirect3DDevice9_SetVertexShaderConstantF(_RwD3DDevice, registerAddress, (const float *)constantData,
                                              constantCount);
}

RwBool
RwD3D9CreatePixelShader(const RwUInt32 *function, void **shader)
{
    return SUCCEEDED(IDirect3DDevice9_CreatePixelShader(_RwD3DDevice, (const DWORD *)function,
                                                        (LPDIRECT3DPIXELSHADER9 *)shader));
}

void
RwD3D9DeletePixelShader(void *shader)
{
    IDirect3DPixelShader9_Release((LPDIRECT3DPIXELSHADER9)shader);
}

void
_rwD3D9SetPixelShaderConstant(RwUInt32 registerAddress, const void *constantData, RwUInt32 constantCount)
{
    IDirect3DDevice9_SetPixelShaderConstantF(_RwD3DDevice, registerAddress, (const float *)constantData,
                                             constantCount);
}

const void *
RwD3D9GetCaps(void)
{
    return &_RwD3D9DeviceCaps;
}

RwBool
RwD3D9CameraIsSphereFullyInsideFrustum(const void *camera, const void *sphere)
{
    const RwFrustumPlane *frustumPlane = ((const RwCamera *)camera)->frustumPlanes;
    const RwSphere *s = (const RwSphere *)sphere;
    RwInt32 numPlanes = 6;
    const RwReal negRadius = -s->radius;

    do
    {
        if (RwV3dDotProduct(&frustumPlane->plane.normal, &s->center) - frustumPlane->plane.distance > negRadius)
        {
            return FALSE;
        }

        frustumPlane++;
    } while (--numPlanes);

    return TRUE;
}

RwBool
RwD3D9CameraIsBBoxFullyInsideFrustum(const void *camera, const void *boundingBox)
{
    const RwV3d *bbox = (const RwV3d *)boundingBox;
    const RwFrustumPlane *frustumPlane = ((const RwCamera *)camera)->frustumPlanes;
    RwInt32 numPlanes = 6;

    do
    {
        RwV3d vCorner;

        vCorner.x = bbox[1 - frustumPlane->closestX].x;
        vCorner.y = bbox[1 - frustumPlane->closestY].y;
        vCorner.z = bbox[1 - frustumPlane->closestZ].z;

        if (RwV3dDotProduct(&vCorner, &frustumPlane->plane.normal) > frustumPlane->plane.distance)
        {
            return FALSE;
        }

        frustumPlane++;
    } while (--numPlanes);

    return TRUE;
}

void
_rwD3D9DeviceSetRestoreCallback(rwD3D9DeviceRestoreCallBack callback)
{
    D3D9RestoreDeviceCallback = callback;
}

rwD3D9DeviceRestoreCallBack
_rwD3D9DeviceGetRestoreCallback(void)
{
    return D3D9RestoreDeviceCallback;
}
