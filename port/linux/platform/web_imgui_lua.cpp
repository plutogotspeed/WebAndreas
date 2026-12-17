// Lua bindings for the ImGui overlay. MoonLoader's ImGui support is usually a separate library; these are direct
// imgui.Begin/Text/Button-style functions plus imgui.OnDraw(callback). The callbacks run during the game's ImGui frame,
// so they must not call wait().
extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <float.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "imgui.h"
#include "imgui_internal.h"

namespace {

const int MAX_IMGUI_STATES = 24;
const int MAX_IMGUI_WINDOW_DEPTH = 32;
const int MAX_MOON_FONTS = 64;

struct MoonImGuiState
{
    lua_State *L;
    int drawRef;
    unsigned char windowKinds[MAX_IMGUI_WINDOW_DEPTH];
    int windowDepth;
};

// States are owned here and removed when their lua_State closes. Keeping pointers (and removing entries) means a
// script that fails to load or finishes never leaves MoonImGuiDrawScripts with a dangling lua_State or a registry
// reference that pins its callback closure forever.
MoonImGuiState *imguiStates[MAX_IMGUI_STATES];
int imguiStateCount;
char imguiStateKey;

// Custom fonts are cached by resolved path and size and reference counted, so a draw loop calling renderCreateFont
// every frame reuses one atlas font instead of allocating a new TTF copy and GPU atlas entry per call.
struct MoonFontSlot
{
    bool used;
    int refs;
    float size;
    ImFont *font;
    char path[256];
};

MoonFontSlot moonFonts[MAX_MOON_FONTS];

// Called from the main state and from each script's coroutine: the registry is shared, so the key works for both
// without trying to match the coroutine pointer to the main lua_State.
MoonImGuiState *FindState(lua_State *L)
{
    lua_pushlightuserdata(L, &imguiStateKey);
    lua_rawget(L, LUA_REGISTRYINDEX);
    MoonImGuiState *state = (MoonImGuiState *)lua_touserdata(L, -1);
    lua_pop(L, 1);
    return state;
}

void MoonPushWindow(MoonImGuiState *state, unsigned char kind)
{
    if (state && state->windowDepth < MAX_IMGUI_WINDOW_DEPTH)
        state->windowKinds[state->windowDepth++] = kind;
}

// ImGui calls are only valid between NewFrame() and Render(). Scripts that call imgui.* from their main loop (outside
// an OnDraw callback) made Dear ImGui assert and abort the game; outside a frame the widgets become no-ops.
bool MoonImGuiInFrame()
{
    ImGuiContext *context = ImGui::GetCurrentContext();
    return context && context->WithinFrameScope && context->CurrentWindowStack.Size > 0;
}

int lua_imgui_begin(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    MoonImGuiState *state = FindState(L);
    if (!MoonImGuiInFrame()) {
        lua_pushboolean(L, false);
        return 1;
    }
    const bool open = ImGui::Begin(name);
    MoonPushWindow(state, 0);
    lua_pushboolean(L, open);
    return 1;
}

int lua_imgui_end(lua_State *L)
{
    MoonImGuiState *state = FindState(L);
    if (!state || state->windowDepth <= 0 || state->windowKinds[state->windowDepth - 1] != 0)
        return 0;  // stray End: never pop a window this callback did not open
    state->windowDepth--;
    if (MoonImGuiInFrame())
        ImGui::End();
    return 0;
}

int lua_imgui_text(lua_State *L)
{
    const char *text = luaL_checkstring(L, 1);
    if (MoonImGuiInFrame())
        ImGui::TextUnformatted(text);
    return 0;
}

int lua_imgui_textcolored(lua_State *L)
{
    const float r = (float)luaL_checknumber(L, 1);
    const float g = (float)luaL_checknumber(L, 2);
    const float b = (float)luaL_checknumber(L, 3);
    const float a = (float)luaL_checknumber(L, 4);
    const char *text = luaL_checkstring(L, 5);
    if (MoonImGuiInFrame())
        ImGui::TextColored(ImVec4(r, g, b, a), "%s", text);
    return 0;
}

int lua_imgui_button(lua_State *L)
{
    const char *label = luaL_checkstring(L, 1);
    if (!MoonImGuiInFrame()) {
        lua_pushboolean(L, false);
        return 1;
    }
    if (lua_gettop(L) >= 3)
        lua_pushboolean(L, ImGui::Button(label, ImVec2((float)luaL_checknumber(L, 2),
                                                      (float)luaL_checknumber(L, 3))));
    else
        lua_pushboolean(L, ImGui::Button(label));
    return 1;
}

int lua_imgui_checkbox(lua_State *L)
{
    const char *label = luaL_checkstring(L, 1);
    bool value;
    const bool boxed = lua_istable(L, 2) != 0;
    if (boxed) {
        lua_getfield(L, 2, "v");
        value = lua_toboolean(L, -1) != 0;
        lua_pop(L, 1);
    } else {
        value = lua_toboolean(L, 2) != 0;
    }
    const bool changed = MoonImGuiInFrame() && ImGui::Checkbox(label, &value);
    if (boxed) {
        lua_pushboolean(L, value);
        lua_setfield(L, 2, "v");
    }
    lua_pushboolean(L, changed);
    lua_pushboolean(L, value);
    return 2;
}

int lua_imgui_sliderfloat(lua_State *L)
{
    const char *label = luaL_checkstring(L, 1);
    const bool boxed = lua_istable(L, 2) != 0;
    float value;
    if (boxed) {
        lua_getfield(L, 2, "v");
        value = (float)lua_tonumber(L, -1);
        lua_pop(L, 1);
    } else {
        value = (float)luaL_checknumber(L, 2);
    }
    const float minimum = (float)luaL_checknumber(L, 3);
    const float maximum = (float)luaL_checknumber(L, 4);
    const bool changed = MoonImGuiInFrame() && ImGui::SliderFloat(label, &value, minimum, maximum);
    if (boxed) {
        lua_pushnumber(L, value);
        lua_setfield(L, 2, "v");
    }
    lua_pushboolean(L, changed);
    lua_pushnumber(L, value);
    return 2;
}

int lua_imgui_separator(lua_State *L)
{
    (void)L;
    if (MoonImGuiInFrame())
        ImGui::Separator();
    return 0;
}

int lua_imgui_sameline(lua_State *L)
{
    (void)L;
    if (MoonImGuiInFrame())
        ImGui::SameLine();
    return 0;
}

int lua_imgui_spacing(lua_State *L)
{
    (void)L;
    if (MoonImGuiInFrame())
        ImGui::Spacing();
    return 0;
}

bool MoonLuaField(lua_State *L, int index, const char *field, float &value)
{
    lua_getfield(L, index, field);
    if (!lua_isnumber(L, -1)) {
        lua_pop(L, 1);
        return false;
    }
    value = (float)lua_tonumber(L, -1);
    lua_pop(L, 1);
    return true;
}

void MoonLuaPosition(lua_State *L, int index, float &x, float &y)
{
    if (lua_istable(L, index)) {
        MoonLuaField(L, index, "x", x);
        MoonLuaField(L, index, "y", y);
    } else {
        x = (float)luaL_checknumber(L, index);
        y = (float)luaL_checknumber(L, index + 1);
    }
}

int lua_imgui_setnextwindowpos(lua_State *L)
{
    float x = 0.0f, y = 0.0f;
    MoonLuaPosition(L, 1, x, y);
    if (MoonImGuiInFrame())
        ImGui::SetNextWindowPos(ImVec2(x, y), ImGuiCond_Always);
    return 0;
}

int lua_imgui_setnextwindowsize(lua_State *L)
{
    float x = 0.0f, y = 0.0f;
    MoonLuaPosition(L, 1, x, y);
    if (MoonImGuiInFrame())
        ImGui::SetNextWindowSize(ImVec2(x, y), ImGuiCond_Always);
    return 0;
}

int lua_imgui_ondraw(lua_State *L)
{
    MoonImGuiState *state = FindState(L);
    if (!state)
        return 0;
    if (state->drawRef)
        luaL_unref(L, LUA_REGISTRYINDEX, state->drawRef);
    state->drawRef = 0;
    if (lua_isnil(L, 1))
        return 0;
    luaL_checktype(L, 1, LUA_TFUNCTION);
    lua_pushvalue(L, 1);
    state->drawRef = luaL_ref(L, LUA_REGISTRYINDEX);
    return 0;
}

int lua_imgui_imvec2(lua_State *L)
{
    lua_newtable(L);
    lua_pushnumber(L, luaL_checknumber(L, 1));
    lua_setfield(L, -2, "x");
    lua_pushnumber(L, luaL_checknumber(L, 2));
    lua_setfield(L, -2, "y");
    return 1;
}

int lua_imgui_imbool(lua_State *L)
{
    lua_newtable(L);
    lua_pushboolean(L, lua_toboolean(L, 1));
    lua_setfield(L, -2, "v");
    return 1;
}

int lua_imgui_imfloat(lua_State *L)
{
    lua_newtable(L);
    lua_pushnumber(L, luaL_checknumber(L, 1));
    lua_setfield(L, -2, "v");
    return 1;
}

int lua_imgui_imbuffer(lua_State *L)
{
    lua_newtable(L);
    lua_pushstring(L, luaL_optstring(L, 1, ""));
    lua_setfield(L, -2, "v");
    return 1;
}

int lua_imgui_beginchild(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    float width = 0.0f, height = 0.0f;
    if (lua_gettop(L) >= 2)
        MoonLuaPosition(L, 2, width, height);
    const bool border = lua_toboolean(L, 3) != 0;
    MoonImGuiState *state = FindState(L);
    if (!MoonImGuiInFrame()) {
        lua_pushboolean(L, false);
        return 1;
    }
    const bool open = ImGui::BeginChild(name, ImVec2(width, height), border ? ImGuiChildFlags_Borders : 0, 0);
    MoonPushWindow(state, 1);
    lua_pushboolean(L, open);
    return 1;
}

int lua_imgui_endchild(lua_State *L)
{
    MoonImGuiState *state = FindState(L);
    if (!state || state->windowDepth <= 0 || state->windowKinds[state->windowDepth - 1] != 1)
        return 0;  // stray EndChild: ignore instead of popping the parent window
    state->windowDepth--;
    if (MoonImGuiInFrame())
        ImGui::EndChild();
    return 0;
}

int lua_imgui_selectable(lua_State *L)
{
    const char *label = luaL_checkstring(L, 1);
    const bool selected = lua_toboolean(L, 2) != 0;
    lua_pushboolean(L, MoonImGuiInFrame() && ImGui::Selectable(label, selected));
    return 1;
}

int lua_imgui_columns(lua_State *L)
{
    const int count = luaL_optint(L, 1, 1);
    const char *id = luaL_optstring(L, 2, NULL);
    const bool borders = lua_gettop(L) < 3 || lua_toboolean(L, 3) != 0;
    if (MoonImGuiInFrame())
        ImGui::Columns(count, id, borders);
    return 0;
}

int lua_imgui_nextcolumn(lua_State *L)
{
    (void)L;
    if (MoonImGuiInFrame())
        ImGui::NextColumn();
    return 0;
}

int lua_imgui_inputtext(lua_State *L)
{
    const char *label = luaL_checkstring(L, 1);
    luaL_checktype(L, 2, LUA_TTABLE);
    lua_getfield(L, 2, "v");
    const char *value = lua_tostring(L, -1);
    lua_pop(L, 1);
    char buffer[512];
    strncpy(buffer, value ? value : "", sizeof(buffer) - 1);
    buffer[sizeof(buffer) - 1] = 0;
    const bool changed = MoonImGuiInFrame() && ImGui::InputText(label, buffer, sizeof(buffer));
    if (changed) {
        lua_pushstring(L, buffer);
        lua_setfield(L, 2, "v");
    }
    lua_pushboolean(L, changed);
    return 1;
}

void MoonLuaSetInt(lua_State *L, int table, const char *name, int value)
{
    lua_pushinteger(L, value);
    lua_setfield(L, table, name);
}

ImU32 MoonArgb(lua_State *L, int index)
{
    const unsigned int argb = (unsigned int)(long long)luaL_checknumber(L, index);
    return IM_COL32((argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF, (argb >> 24) & 0xFF);
}

ImFont *MoonLuaFont(lua_State *L, int index)
{
    const int fontId = luaL_optint(L, index, 0);
    if (fontId > 0 && fontId < MAX_MOON_FONTS && moonFonts[fontId].used)
        return moonFonts[fontId].font;
    return NULL;
}

// Resolves a Lua font path against the game folder when the relative form does not exist, and rejects files too small
// for stb_truetype (AddFontFromMemoryTTF asserts on those).
bool MoonResolveFontPath(const char *path, char *out, size_t cap)
{
    if (!path || !*path || cap == 0)
        return false;
    const char *candidates[2] = {path, NULL};
    char gamePath[512];
    if (path[0] != '/')
    {
        snprintf(gamePath, sizeof(gamePath), "/game/%s", path);
        candidates[1] = gamePath;
    }
    for (int i = 0; i < 2 && candidates[i]; i++)
    {
        FILE *file = fopen(candidates[i], "rb");
        if (!file)
            continue;
        fseek(file, 0, SEEK_END);
        const long size = ftell(file);
        fclose(file);
        if (size <= 100)
            continue;
        const size_t length = strlen(candidates[i]);
        if (length >= cap)
            continue;
        memcpy(out, candidates[i], length + 1);
        return true;
    }
    return false;
}

int lua_render_drawline(lua_State *L)
{
    const float x1 = (float)luaL_checknumber(L, 1);
    const float y1 = (float)luaL_checknumber(L, 2);
    const float x2 = (float)luaL_checknumber(L, 3);
    const float y2 = (float)luaL_checknumber(L, 4);
    const float width = (float)luaL_optnumber(L, 5, 1.0);
    const ImU32 color = MoonArgb(L, 6);
    if (MoonImGuiInFrame())
        ImGui::GetForegroundDrawList()->AddLine(ImVec2(x1, y1), ImVec2(x2, y2), color, width);
    return 0;
}

int lua_render_drawbox(lua_State *L)
{
    const float x = (float)luaL_checknumber(L, 1);
    const float y = (float)luaL_checknumber(L, 2);
    const float width = (float)luaL_checknumber(L, 3);
    const float height = (float)luaL_checknumber(L, 4);
    const ImU32 color = MoonArgb(L, 5);
    if (MoonImGuiInFrame())
        ImGui::GetForegroundDrawList()->AddRectFilled(ImVec2(x, y), ImVec2(x + width, y + height), color);
    return 0;
}

int lua_render_drawboxborder(lua_State *L)
{
    const float x = (float)luaL_checknumber(L, 1);
    const float y = (float)luaL_checknumber(L, 2);
    const float width = (float)luaL_checknumber(L, 3);
    const float height = (float)luaL_checknumber(L, 4);
    const ImU32 color = MoonArgb(L, 5);
    const float border = (float)luaL_optnumber(L, 6, 1.0);
    const ImU32 borderColor = MoonArgb(L, 7);
    if (MoonImGuiInFrame()) {
        ImDrawList *draw = ImGui::GetForegroundDrawList();
        draw->AddRectFilled(ImVec2(x, y), ImVec2(x + width, y + height), color);
        draw->AddRect(ImVec2(x, y), ImVec2(x + width, y + height), borderColor, 0.0f, 0, border);
    }
    return 0;
}

int lua_render_drawpolygon(lua_State *L)
{
    const float x = (float)luaL_checknumber(L, 1);
    const float y = (float)luaL_checknumber(L, 2);
    const float width = (float)luaL_checknumber(L, 3);
    const float height = (float)luaL_checknumber(L, 4);
    const int corners = luaL_optint(L, 5, 3);
    const float rotation = (float)luaL_optnumber(L, 6, 0.0);
    const ImU32 color = MoonArgb(L, 7);
    if (MoonImGuiInFrame()) {
        ImVec2 points[32];
        const int count = corners > 32 ? 32 : (corners < 3 ? 3 : corners);
        for (int i = 0; i < count; i++) {
            const float angle = rotation + (float)i * 6.28318530718f / (float)count;
            points[i] = ImVec2(x + cosf(angle) * width * 0.5f, y + sinf(angle) * height * 0.5f);
        }
        ImGui::GetForegroundDrawList()->AddConvexPolyFilled(points, count, color);
    }
    return 0;
}

int lua_render_textlength(lua_State *L)
{
    const char *text = luaL_checkstring(L, 2);
    if (!MoonImGuiInFrame()) {
        lua_pushnumber(L, 0);
        return 1;
    }
    ImFont *font = MoonLuaFont(L, 1);
    const ImVec2 size = font ? font->CalcTextSizeA(font->LegacySize, FLT_MAX, 0.0f, text) : ImGui::CalcTextSize(text);
    lua_pushnumber(L, size.x);
    return 1;
}

int lua_render_textheight(lua_State *L)
{
    if (!MoonImGuiInFrame()) {
        lua_pushnumber(L, 0);
        return 1;
    }
    ImFont *font = MoonLuaFont(L, 1);
    lua_pushnumber(L, font ? font->LegacySize : ImGui::GetTextLineHeight());
    return 1;
}

int lua_render_fonttext(lua_State *L)
{
    const char *text = luaL_checkstring(L, 2);
    const float x = (float)luaL_checknumber(L, 3);
    const float y = (float)luaL_checknumber(L, 4);
    const ImU32 color = MoonArgb(L, 5);
    if (MoonImGuiInFrame()) {
        ImFont *font = MoonLuaFont(L, 1);
        if (font)
            ImGui::PushFont(font);
        ImGui::GetForegroundDrawList()->AddText(ImVec2(x, y), color, text);
        if (font)
            ImGui::PopFont();
    }
    return 0;
}

int lua_render_createfont(lua_State *L)
{
    const char *path = luaL_optstring(L, 1, NULL);
    float size = (float)luaL_optnumber(L, 2, 16.0);
    if (!path || !*path) {
        lua_pushnumber(L, 1);
        return 1;
    }
    // Clamp absurd sizes: a script passing a huge value would otherwise make stb_truetype try to allocate an
    // enormous glyph atlas (or abort the wasm heap).
    if (size < 4.0f)
        size = 4.0f;
    if (size > 256.0f)
        size = 256.0f;
    char resolved[256];
    if (!MoonResolveFontPath(path, resolved, sizeof(resolved))) {
        lua_pushnumber(L, 0);
        return 1;
    }
    for (int i = 1; i < MAX_MOON_FONTS; i++) {
        if (moonFonts[i].used && moonFonts[i].font && moonFonts[i].size == size &&
            strcmp(moonFonts[i].path, resolved) == 0) {
            moonFonts[i].refs++;
            lua_pushnumber(L, i);
            return 1;
        }
    }
    ImFontAtlas *atlas = ImGui::GetCurrentContext() ? ImGui::GetIO().Fonts : NULL;
    if (!atlas || atlas->Locked) {
        lua_pushnumber(L, 0);
        return 1;
    }
    int slot = -1;
    for (int i = 1; i < MAX_MOON_FONTS; i++) {
        if (!moonFonts[i].used) {
            slot = i;
            break;
        }
    }
    if (slot < 0) {
        lua_pushnumber(L, 0);
        return 1;
    }
    // With ImGuiBackendFlags_RendererHasTextures the dynamic atlas uploads new glyphs as it draws them; the legacy
    // Fonts->Build() call is not needed and rebuilding the whole atlas on every font creation leaks/rebuilds state.
    ImFont *font = atlas->AddFontFromFileTTF(resolved, size);
    if (!font) {
        lua_pushnumber(L, 0);
        return 1;
    }
    MoonFontSlot &entry = moonFonts[slot];
    entry.used = true;
    entry.refs = 1;
    entry.size = size;
    entry.font = font;
    snprintf(entry.path, sizeof(entry.path), "%s", resolved);
    lua_pushnumber(L, slot);
    return 1;
}

int lua_render_releasefont(lua_State *L)
{
    const int fontId = luaL_optint(L, 1, 0);
    if (fontId <= 0 || fontId >= MAX_MOON_FONTS || !moonFonts[fontId].used)
        return 0;
    MoonFontSlot &entry = moonFonts[fontId];
    if (--entry.refs > 0)
        return 0;
    ImFontAtlas *atlas = ImGui::GetCurrentContext() ? ImGui::GetIO().Fonts : NULL;
    if (atlas && entry.font && !atlas->Locked)
        atlas->RemoveFont(entry.font);
    entry.used = false;
    entry.refs = 0;
    entry.size = 0.0f;
    entry.font = NULL;
    entry.path[0] = 0;
    return 0;
}

int lua_render_nop(lua_State *L)
{
    (void)L;
    return 0;
}

int lua_render_zero(lua_State *L)
{
    (void)L;
    lua_pushnumber(L, 0);
    return 1;
}

int lua_render_texturesize(lua_State *L)
{
    (void)L;
    lua_pushnumber(L, 0);
    lua_pushnumber(L, 0);
    return 2;
}

const luaL_Reg imguiLibrary[] = {
    {"Begin", lua_imgui_begin},
    {"End", lua_imgui_end},
    {"Text", lua_imgui_text},
    {"TextColored", lua_imgui_textcolored},
    {"Button", lua_imgui_button},
    {"Checkbox", lua_imgui_checkbox},
    {"SliderFloat", lua_imgui_sliderfloat},
    {"Separator", lua_imgui_separator},
    {"SameLine", lua_imgui_sameline},
    {"Spacing", lua_imgui_spacing},
    {"SetNextWindowPos", lua_imgui_setnextwindowpos},
    {"SetNextWindowSize", lua_imgui_setnextwindowsize},
    {"OnDraw", lua_imgui_ondraw},
    {"OnDrawFrame", lua_imgui_ondraw},
    {"OnFrame", lua_imgui_ondraw},
    {"ImVec2", lua_imgui_imvec2},
    {"ImBool", lua_imgui_imbool},
    {"ImFloat", lua_imgui_imfloat},
    {"ImBuffer", lua_imgui_imbuffer},
    {"BeginChild", lua_imgui_beginchild},
    {"EndChild", lua_imgui_endchild},
    {"Selectable", lua_imgui_selectable},
    {"Columns", lua_imgui_columns},
    {"NextColumn", lua_imgui_nextcolumn},
    {"InputText", lua_imgui_inputtext},
    {NULL, NULL},
};

}  // namespace

extern "C" void MoonImGuiRegister(lua_State *L)
{
    if (!FindState(L) && imguiStateCount < MAX_IMGUI_STATES) {
        MoonImGuiState *state = new MoonImGuiState();
        state->L = L;
        state->drawRef = 0;
        state->windowDepth = 0;
        memset(state->windowKinds, 0, sizeof(state->windowKinds));
        lua_pushlightuserdata(L, &imguiStateKey);
        lua_pushlightuserdata(L, state);
        lua_rawset(L, LUA_REGISTRYINDEX);
        imguiStates[imguiStateCount++] = state;
    }
    luaL_register(L, "imgui", imguiLibrary);

    lua_register(L, "renderDrawLine", lua_render_drawline);
    lua_register(L, "renderDrawBox", lua_render_drawbox);
    lua_register(L, "renderDrawRect", lua_render_drawbox);
    lua_register(L, "renderDrawBoxWithBorder", lua_render_drawboxborder);
    lua_register(L, "renderDrawPolygon", lua_render_drawpolygon);
    lua_register(L, "renderGetFontDrawTextLength", lua_render_textlength);
    lua_register(L, "renderGetFontDrawHeight", lua_render_textheight);
    lua_register(L, "renderFontDrawText", lua_render_fonttext);
    lua_register(L, "renderCreateFont", lua_render_createfont);
    lua_register(L, "renderLoadFont", lua_render_createfont);
    lua_register(L, "renderReleaseFont", lua_render_releasefont);
    lua_register(L, "renderSetRenderState", lua_render_nop);
    lua_register(L, "renderBegin", lua_render_nop);
    lua_register(L, "renderEnd", lua_render_nop);
    lua_register(L, "renderColor", lua_render_nop);
    lua_register(L, "renderVertex", lua_render_nop);
    lua_register(L, "renderSetTexCoord", lua_render_nop);
    lua_register(L, "renderBindTexture", lua_render_nop);
    lua_register(L, "renderDrawTexture", lua_render_nop);
    lua_register(L, "renderReleaseTexture", lua_render_nop);
    lua_register(L, "renderLoadTextureFromFile", lua_render_zero);
    lua_register(L, "renderLoadTextureFromFileInMemory", lua_render_zero);
    lua_register(L, "renderGetTextureStruct", lua_render_zero);
    lua_register(L, "renderGetTextureSprite", lua_render_zero);
    lua_register(L, "renderGetTextureSize", lua_render_texturesize);
    lua_register(L, "renderGetFontCharWidth", lua_render_zero);
    lua_register(L, "renderGetFontCharIndexAt", lua_render_zero);

    lua_getglobal(L, "imgui");
    if (lua_istable(L, -1)) {
        lua_newtable(L);
        int table = lua_gettop(L);
        MoonLuaSetInt(L, table, "Always", ImGuiCond_Always);
        MoonLuaSetInt(L, table, "Once", ImGuiCond_Once);
        MoonLuaSetInt(L, table, "FirstUseEver", ImGuiCond_FirstUseEver);
        MoonLuaSetInt(L, table, "Appearing", ImGuiCond_Appearing);
        lua_setfield(L, -2, "Cond");

        lua_newtable(L);
        table = lua_gettop(L);
        MoonLuaSetInt(L, table, "NoTitleBar", ImGuiWindowFlags_NoTitleBar);
        MoonLuaSetInt(L, table, "NoResize", ImGuiWindowFlags_NoResize);
        MoonLuaSetInt(L, table, "NoMove", ImGuiWindowFlags_NoMove);
        MoonLuaSetInt(L, table, "NoScrollbar", ImGuiWindowFlags_NoScrollbar);
        MoonLuaSetInt(L, table, "NoScrollWithMouse", ImGuiWindowFlags_NoScrollWithMouse);
        MoonLuaSetInt(L, table, "NoCollapse", ImGuiWindowFlags_NoCollapse);
        MoonLuaSetInt(L, table, "AlwaysAutoResize", ImGuiWindowFlags_AlwaysAutoResize);
        MoonLuaSetInt(L, table, "NoBackground", ImGuiWindowFlags_NoBackground);
        MoonLuaSetInt(L, table, "NoSavedSettings", ImGuiWindowFlags_NoSavedSettings);
        MoonLuaSetInt(L, table, "NoInputs", ImGuiWindowFlags_NoInputs);
        MoonLuaSetInt(L, table, "MenuBar", ImGuiWindowFlags_MenuBar);
        MoonLuaSetInt(L, table, "NoFocusOnAppearing", ImGuiWindowFlags_NoFocusOnAppearing);
        MoonLuaSetInt(L, table, "NoBringToFrontOnFocus", ImGuiWindowFlags_NoBringToFrontOnFocus);
        lua_setfield(L, -2, "WindowFlags");
        lua_pop(L, 1);
    }

    lua_getglobal(L, "package");
    if (lua_istable(L, -1)) {
        lua_getfield(L, -1, "loaded");
        if (lua_istable(L, -1)) {
            lua_getglobal(L, "imgui");
            lua_setfield(L, -2, "imgui");
            lua_getglobal(L, "imgui");
            lua_setfield(L, -2, "mimgui");
        }
        lua_pop(L, 2);
    }
}

// Called before lua_close(): drops the draw callback reference and removes the state from the draw list so a closed
// lua_State is never touched again (a failed script load or a finished script used to leave a dangling pointer here).
extern "C" void MoonImGuiUnregister(lua_State *L)
{
    if (!L)
        return;
    for (int i = 0; i < imguiStateCount; i++) {
        MoonImGuiState *state = imguiStates[i];
        if (!state || state->L != L)
            continue;
        if (state->drawRef)
            luaL_unref(L, LUA_REGISTRYINDEX, state->drawRef);
        lua_pushlightuserdata(L, &imguiStateKey);
        lua_pushnil(L);
        lua_rawset(L, LUA_REGISTRYINDEX);
        delete state;
        imguiStates[i] = imguiStates[imguiStateCount - 1];
        imguiStates[imguiStateCount - 1] = NULL;
        imguiStateCount--;
        return;
    }
}

extern "C" void MoonImGuiDrawScripts()
{
    for (int i = 0; i < imguiStateCount; i++) {
        MoonImGuiState *state = imguiStates[i];
        if (!state || !state->L || !state->drawRef)
            continue;
        state->windowDepth = 0;
        // A Lua error or a missing End() inside one script must not leave ImGui's window/style/font stacks dirty:
        // record the stack state, run the callback, then unwind whatever it left open before the next script draws.
        ImGuiErrorRecoveryState before;
        ImGui::ErrorRecoveryStoreState(&before);
        lua_rawgeti(state->L, LUA_REGISTRYINDEX, state->drawRef);
        const int status = lua_pcall(state->L, 0, 0, 0);
        if (status != 0) {
            const char *error = lua_tostring(state->L, -1);
            fprintf(stderr, "imgui: script draw error: %s\n", error ? error : "unknown");
            lua_pop(state->L, 1);
        }
        ImGui::ErrorRecoveryTryToRecoverState(&before);
        state->windowDepth = 0;
        if (status != 0) {
            luaL_unref(state->L, LUA_REGISTRYINDEX, state->drawRef);
            state->drawRef = 0;
        }
    }
}

