// The browser window has no displays, selection dialog, Vulkan/Metal surface, diagnostics or hang watchdog of its own:
// the canvas fills the page and the game starts directly. These are the Linux port's platform API entries the web
// layer does not use, kept as no-ops so the shared osw.cpp and renderer glue link.
#include "platform.h"

#include <stdio.h>

#if defined(__EMSCRIPTEN__)
#include <pthread.h>

extern "C" int pthread_setname_np(pthread_t, const char *) { return 0; }
#endif

void PortWindowKeepAlive(const char *) {}
PortKeyboardLayout PortWindowKeyboardLayout() { return PORT_LAYOUT_UNKNOWN; }
int PortWindowRefreshRate() { return 60; }
void PortWindowSetDisplay(int) {}
int PortWindowGetNumDisplays() { return 1; }
void PortWindowGetDisplayName(int, char *name, unsigned size) { snprintf(name, size, "Web"); }
bool PortWindowSelectionDialog(PortSelectionDialog *) { return true; }
void PortWindowUseVulkan(bool) {}
void PortWindowUseMetal(bool) {}
const char *PortWindowLastError() { return ""; }
int PortWindowRenderCheck() { return 0; }
int PortWindowVulkanRenderCheck() { return 0; }
int PortWindowMetalRenderCheck() { return 0; }
int PortDiagnose() { return 0; }
int PortTakeTestModeRequest() { return 0; }
bool PortTakeScreenshotRequest(char *, unsigned) { return false; }
void PortDiagnosticsPrintLine() {}
const char *PortDiagnosticsSoftwareGL() { return ""; }
