// Lua bindings for the ImGui overlay. MoonLoader's ImGui support is usually a separate library; these are direct
// imgui.Begin/Text/Button-style functions plus imgui.OnDraw(callback). The callbacks run during the game's ImGui frame,
// so they must not call wait().
extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <stdio.h>
#include <string.h>

#include "imgui.h"

namespace {

const int MAX_IMGUI_STATES = 24;

struct MoonImGuiState
{
    lua_State *L;
    int drawRef;
};

MoonImGuiState imguiStates[MAX_IMGUI_STATES];
int imguiStateCount;
char imguiStateKey;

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

int lua_imgui_begin(lua_State *L)
{
    const char *name = luaL_checkstring(L, 1);
    lua_pushboolean(L, ImGui::Begin(name));
    return 1;
}

int lua_imgui_end(lua_State *L)
{
    (void)L;
    ImGui::End();
    return 0;
}

int lua_imgui_text(lua_State *L)
{
    ImGui::TextUnformatted(luaL_checkstring(L, 1));
    return 0;
}

int lua_imgui_textcolored(lua_State *L)
{
    const float r = (float)luaL_checknumber(L, 1);
    const float g = (float)luaL_checknumber(L, 2);
    const float b = (float)luaL_checknumber(L, 3);
    const float a = (float)luaL_checknumber(L, 4);
    const char *text = luaL_checkstring(L, 5);
    ImGui::TextColored(ImVec4(r, g, b, a), "%s", text);
    return 0;
}

int lua_imgui_button(lua_State *L)
{
    const char *label = luaL_checkstring(L, 1);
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
    bool value = lua_toboolean(L, 2) != 0;
    const bool changed = ImGui::Checkbox(label, &value);
    lua_pushboolean(L, changed);
    lua_pushboolean(L, value);
    return 2;
}

int lua_imgui_sliderfloat(lua_State *L)
{
    const char *label = luaL_checkstring(L, 1);
    float value = (float)luaL_checknumber(L, 2);
    const float minimum = (float)luaL_checknumber(L, 3);
    const float maximum = (float)luaL_checknumber(L, 4);
    const bool changed = ImGui::SliderFloat(label, &value, minimum, maximum);
    lua_pushboolean(L, changed);
    lua_pushnumber(L, value);
    return 2;
}

int lua_imgui_separator(lua_State *L)
{
    (void)L;
    ImGui::Separator();
    return 0;
}

int lua_imgui_sameline(lua_State *L)
{
    (void)L;
    ImGui::SameLine();
    return 0;
}

int lua_imgui_spacing(lua_State *L)
{
    (void)L;
    ImGui::Spacing();
    return 0;
}

int lua_imgui_setnextwindowpos(lua_State *L)
{
    ImGui::SetNextWindowPos(ImVec2((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2)),
                            ImGuiCond_Always);
    return 0;
}

int lua_imgui_setnextwindowsize(lua_State *L)
{
    ImGui::SetNextWindowSize(ImVec2((float)luaL_checknumber(L, 1), (float)luaL_checknumber(L, 2)),
                             ImGuiCond_Always);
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
    {NULL, NULL},
};

}  // namespace

extern "C" void MoonImGuiRegister(lua_State *L)
{
    if (!FindState(L) && imguiStateCount < MAX_IMGUI_STATES) {
        MoonImGuiState *state = &imguiStates[imguiStateCount];
        state->L = L;
        state->drawRef = 0;
        lua_pushlightuserdata(L, &imguiStateKey);
        lua_pushlightuserdata(L, state);
        lua_rawset(L, LUA_REGISTRYINDEX);
        imguiStateCount++;
    }
    luaL_register(L, "imgui", imguiLibrary);
}

extern "C" bool MoonImGuiHasDrawings()
{
    for (int i = 0; i < imguiStateCount; i++) {
        if (imguiStates[i].drawRef)
            return true;
    }
    return false;
}

extern "C" void MoonImGuiDrawScripts()
{
    for (int i = 0; i < imguiStateCount; i++) {
        MoonImGuiState &state = imguiStates[i];
        if (!state.drawRef)
            continue;
        lua_rawgeti(state.L, LUA_REGISTRYINDEX, state.drawRef);
        if (lua_pcall(state.L, 0, 0, 0) != 0) {
            const char *error = lua_tostring(state.L, -1);
            fprintf(stderr, "imgui: script draw error: %s\n", error ? error : "unknown");
            lua_pop(state.L, 1);
            luaL_unref(state.L, LUA_REGISTRYINDEX, state.drawRef);
            state.drawRef = 0;
        }
    }
}
