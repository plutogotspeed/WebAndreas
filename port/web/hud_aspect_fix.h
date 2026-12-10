// HUD/UI aspect correction for the web port.
//
// The game lays the HUD, the radar and the front end out on a 640 x 448 design screen, but scales X by the window's
// width and Y by its height. On a 16:9 canvas that makes every HUD sprite, bar, radar and text ~24% wider than tall;
// at 21:9 it is ~66%. This header is force-included after src/Game/precompiled.h (which has already read the real
// Core/dma.h), so redefining HUD_MULT_X here corrects all of the game's HUD/radar scaling without changing src/.
//
// Front-end menus use CMenuManager::StretchX instead of HUD_MULT_X; that function is wrapped at link time in
// web_moonloader.cpp (see CMakeLists.txt's --wrap=_ZN12CMenuManager8StretchXEf).
#pragma once

extern bool gWaHudAspectFix;

#undef HUD_MULT_X
#define HUD_MULT_X (gWaHudAspectFix ? ((float)RsGlobal.screenHeight / DEFAULT_HUD_HEIGHT) \
                                   : ((float)RsGlobal.screenWidth / DEFAULT_HUD_WIDTH))
