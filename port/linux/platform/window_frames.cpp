// The frame budget of an unattended run (platform.h): `--frames <n>` (osw_linux.cpp takes it out of argv) or
// $GTASA_HEADLESS_FRAMES, both windows' to honour — the headless one quits when it runs out (that is all that ends a
// headless run), the SDL2 one quits as SDL_QUIT does. Shared, so the two layers cannot drift.
#include "platform.h"

#include <stdio.h>

namespace {
int framesLeft = -1;
bool quitSent;
}  // namespace

void PortWindowSetFrameLimit(int frames)
{
    if (frames > 0)
        framesLeft = frames;
}

void PortWindowFrameDrawn()
{
    if (framesLeft > 0) {
        framesLeft--;
        if (framesLeft % 100 == 0)
            fprintf(stderr, "frames: %d to go\n", framesLeft);
    }
}

bool PortWindowFrameLimitReached()
{
    if (framesLeft == 0 && !quitSent) {
        quitSent = true;
        return true;
    }
    return false;
}
