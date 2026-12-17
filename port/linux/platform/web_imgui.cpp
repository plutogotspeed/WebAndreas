// Dear ImGui overlay in the game's WebGL 2 worker.
//
// The ImGui OpenGL3 backend draws into the same default framebuffer the game has just drawn, immediately before the
// canvas is committed. MoonLoader scripts register imgui.OnDraw callbacks; when none are registered, a small
// diagnostic window proves the shader/VAO path on the port's GL context.
#include <emscripten.h>
#include <GLES2/gl2.h>
#include <float.h>
#include <stdio.h>

#include "imgui.h"
#include "backends/imgui_impl_opengl3.h"
#include "platform.h"

extern "C" int PortImGuiMouseX();
extern "C" int PortImGuiMouseY();
extern "C" void MoonImGuiDrawScripts();

namespace {

bool imguiReady;
bool imguiFailed;
double lastFrameTime;

}  // namespace

extern "C" void PortImGuiFrame(int width, int height)
{
    if (width <= 0 || height <= 0 || imguiFailed)
        return;
    if (!imguiReady) {
        IMGUI_CHECKVERSION();
        ImGui::CreateContext();
        ImGuiIO &io = ImGui::GetIO();
        io.IniFilename = NULL;
        io.LogFilename = NULL;
        // Scripts can leave a window or a Push/Pop unbalanced; recover stacks in EndFrame/after each callback and log
        // the mistake instead of aborting the whole game from ImGui's recovery assert.
        io.ConfigErrorRecoveryEnableAssert = false;
        if (!ImGui_ImplOpenGL3_Init("#version 100")) {
            fprintf(stderr, "imgui: OpenGL3 backend init failed\n");
            if (io.BackendRendererUserData)
                ImGui_ImplOpenGL3_Shutdown();
            ImGui::DestroyContext();
            imguiFailed = true;
            return;
        }
        imguiReady = true;
    }

    ImGuiIO &io = ImGui::GetIO();
    const double now = emscripten_get_now();
    io.DeltaTime = lastFrameTime > 0.0 ? (float)((now - lastFrameTime) / 1000.0) : 1.0f / 60.0f;
    lastFrameTime = now;
    io.DisplaySize = ImVec2((float)width, (float)height);
    io.DisplayFramebufferScale = ImVec2(1.0f, 1.0f);

    io.AddMousePosEvent((float)PortImGuiMouseX(), (float)PortImGuiMouseY());
    PortMouseState mouse;
    PortWindowGetMouseState(&mouse);
    io.AddMouseButtonEvent(0, (mouse.buttons[0] & 0x80) != 0);
    io.AddMouseButtonEvent(1, (mouse.buttons[1] & 0x80) != 0);
    io.AddMouseButtonEvent(2, (mouse.buttons[2] & 0x80) != 0);
    if (mouse.wheel)
        io.AddMouseWheelEvent(0.0f, (float)mouse.wheel / 120.0f);

    ImGui_ImplOpenGL3_NewFrame();
    ImGui::NewFrame();
    MoonImGuiDrawScripts();
    ImGui::Render();
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glViewport(0, 0, width, height);
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}
