#ifndef NOMINMAX
#define NOMINMAX
#endif
#include "draw.h"
#include "../core/vm.h"
#include "../game/types.h"
#include "../game/vector.h"
#include "../../memory/process_reader.h"
#include "../../offsets/offsets.h"
#include "../../../gui/imgui/imgui.h"
#include "../../../gui/imgui/misc/freetype/imgui_freetype.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <windows.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <cstring>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace cheat::luavm::draw {
namespace {
constexpr const char* k_mt = "cheat.Drawing";

enum class Kind { line, square, circle, triangle, quad, text };

struct Obj {
    int owner = 0;
    Kind kind = Kind::line;
    bool visible = false;
    bool filled = false;
    bool center = false;
    bool outline = false;
    bool shadow = false;
    float color[3] = { 1.f, 1.f, 1.f };
    float ocolor[3] = { 0.f, 0.f, 0.f };
    float scolor[3] = { 0.f, 0.f, 0.f };
    float soff[2] = { 1.f, 1.f };
    float alpha = 1.f;
    float thickness = 1.f;
    float radius = 0.f;
    float size = 16.f;
    int sides = 0;
    int z = 0;
    int font = 0;
    float pt[4][2]{};
    std::string text;
};

struct FontReq {
    int id;
    std::string path;
    float size;
    bool smooth;
};

struct Handle {
    int id;
};

std::mutex g_mtx;
std::unordered_map<int, Obj> g_objs;
int g_next = 0;
std::vector<FontReq> g_pending;
std::unordered_map<int, ImFont*> g_fonts;
int g_next_font = 4;
bool g_builtin = false;

float g_view[4][4]{};
float g_sw = 0.f;
float g_sh = 0.f;
float g_mouse[2]{};
bool g_view_ok = false;

const char* const k_names[] = { "Line", "Square", "Circle", "Triangle", "Quad", "Text" };

Handle* check(lua_State* L, int idx) { return static_cast<Handle*>(luaL_checkudata(L, idx, k_mt)); }

ImU32 pack(const float (&c)[3], float a) {
    const auto b = [](float v) { return (int)(std::min(std::max(v, 0.f), 1.f) * 255.f + 0.5f); };
    return IM_COL32(b(c[0]), b(c[1]), b(c[2]), b(a));
}

bool vec2(lua_State* L, int idx, float (&out)[2]) {
    if (game::read_vec2(L, idx, out)) return true;
    luaL_error(L, "expected a Vector2");
    return false;
}

bool color(lua_State* L, int idx, float (&out)[3]) {
    if (game::read_color(L, idx, out)) return true;
    luaL_error(L, "expected a Color3");
    return false;
}

int l_new(lua_State* L) {
    const char* kind = luaL_checkstring(L, 1);
    int k = -1;
    for (int i = 0; i < 6; ++i)
        if (!std::strcmp(kind, k_names[i])) k = i;
    if (k < 0) return luaL_error(L, "Drawing.new: unknown type %s", kind);
    Obj o;
    o.kind = (Kind)k;
    o.owner = current();
    if (o.kind == Kind::circle) o.sides = 0;
    int id = 0;
    {
        std::lock_guard<std::mutex> lock(g_mtx);
        id = ++g_next;
        g_objs.emplace(id, o);
    }
    Handle* h = static_cast<Handle*>(lua_newuserdatauv(L, sizeof(Handle), 0));
    h->id = id;
    luaL_setmetatable(L, k_mt);
    return 1;
}

int l_remove(lua_State* L) {
    const Handle* h = check(L, 1);
    std::lock_guard<std::mutex> lock(g_mtx);
    g_objs.erase(h->id);
    return 0;
}

void push_point(lua_State* L, const float (&p)[2]) { game::push_vec2(L, p[0], p[1]); }

int get_prop(lua_State* L, const Obj& o, const char* key) {
    const auto is = [&](const char* name) { return !std::strcmp(key, name); };
    if (is("Visible")) lua_pushboolean(L, o.visible);
    else if (is("Color")) game::push_color(L, o.color[0], o.color[1], o.color[2]);
    else if (is("Transparency")) lua_pushnumber(L, o.alpha);
    else if (is("ZIndex")) lua_pushinteger(L, o.z);
    else if (is("Thickness")) lua_pushnumber(L, o.thickness);
    else if (is("Filled")) lua_pushboolean(L, o.filled);
    else if (is("Radius")) lua_pushnumber(L, o.radius);
    else if (is("NumSides")) lua_pushinteger(L, o.sides);
    else if (is("Text")) lua_pushlstring(L, o.text.data(), o.text.size());
    else if (is("Center")) lua_pushboolean(L, o.center);
    else if (is("Outline")) lua_pushboolean(L, o.outline);
    else if (is("OutlineColor")) game::push_color(L, o.ocolor[0], o.ocolor[1], o.ocolor[2]);
    else if (is("Shadow")) lua_pushboolean(L, o.shadow);
    else if (is("ShadowColor")) game::push_color(L, o.scolor[0], o.scolor[1], o.scolor[2]);
    else if (is("ShadowOffset")) game::push_vec2(L, o.soff[0], o.soff[1]);
    else if (is("Font")) lua_pushinteger(L, o.font);
    else if (is("Size") && o.kind == Kind::text) lua_pushnumber(L, o.size);
    else if (is("Size")) game::push_vec2(L, o.pt[1][0], o.pt[1][1]);
    else if (is("Position") || is("From") || is("PointA")) push_point(L, o.pt[0]);
    else if (is("To") || is("PointB")) push_point(L, o.pt[1]);
    else if (is("PointC")) push_point(L, o.pt[2]);
    else if (is("PointD")) push_point(L, o.pt[3]);
    else return 0;
    return 1;
}

int d_index(lua_State* L) {
    const Handle* h = check(L, 1);
    const char* key = luaL_checkstring(L, 2);
    if (!std::strcmp(key, "Remove") || !std::strcmp(key, "Destroy")) {
        lua_pushcfunction(L, l_remove);
        return 1;
    }
    Obj o;
    {
        std::lock_guard<std::mutex> lock(g_mtx);
        const auto it = g_objs.find(h->id);
        if (it == g_objs.end()) {
            lua_pushnil(L);
            return 1;
        }
        o = it->second;
    }
    if (!get_prop(L, o, key)) lua_pushnil(L);
    return 1;
}

int d_newindex(lua_State* L) {
    const Handle* h = check(L, 1);
    const char* key = luaL_checkstring(L, 2);
    const auto is = [&](const char* name) { return !std::strcmp(key, name); };
    Obj o;
    {
        std::lock_guard<std::mutex> lock(g_mtx);
        const auto it = g_objs.find(h->id);
        if (it == g_objs.end()) return 0;
        o = it->second;
    }
    if (is("Visible")) o.visible = lua_toboolean(L, 3) != 0;
    else if (is("Color")) color(L, 3, o.color);
    else if (is("Transparency")) o.alpha = (float)luaL_checknumber(L, 3);
    else if (is("ZIndex")) o.z = (int)luaL_checkinteger(L, 3);
    else if (is("Thickness")) o.thickness = (float)luaL_checknumber(L, 3);
    else if (is("Filled")) o.filled = lua_toboolean(L, 3) != 0;
    else if (is("Radius")) o.radius = (float)luaL_checknumber(L, 3);
    else if (is("NumSides")) o.sides = (int)luaL_checkinteger(L, 3);
    else if (is("Text")) o.text = luaL_checkstring(L, 3);
    else if (is("Center")) o.center = lua_toboolean(L, 3) != 0;
    else if (is("Outline")) o.outline = lua_toboolean(L, 3) != 0;
    else if (is("OutlineColor")) color(L, 3, o.ocolor);
    else if (is("Shadow")) o.shadow = lua_toboolean(L, 3) != 0;
    else if (is("ShadowColor")) color(L, 3, o.scolor);
    else if (is("ShadowOffset")) vec2(L, 3, o.soff);
    else if (is("Font")) o.font = (int)luaL_checkinteger(L, 3);
    else if (is("Size") && o.kind == Kind::text) o.size = (float)luaL_checknumber(L, 3);
    else if (is("Size")) vec2(L, 3, o.pt[1]);
    else if (is("Position") || is("From") || is("PointA")) vec2(L, 3, o.pt[0]);
    else if (is("To") || is("PointB")) vec2(L, 3, o.pt[1]);
    else if (is("PointC")) vec2(L, 3, o.pt[2]);
    else if (is("PointD")) vec2(L, 3, o.pt[3]);
    else return luaL_error(L, "%s has no property %s", k_names[(int)o.kind], key);
    std::lock_guard<std::mutex> lock(g_mtx);
    const auto it = g_objs.find(h->id);
    if (it != g_objs.end()) it->second = o;
    return 0;
}

int l_clear(lua_State*) {
    release(current());
    return 0;
}

int l_loadfont(lua_State* L) {
    const char* path = luaL_checkstring(L, 1);
    const float size = (float)luaL_optnumber(L, 2, 13);
    const bool smooth = lua_toboolean(L, 3) != 0;
    if (GetFileAttributesA(path) == INVALID_FILE_ATTRIBUTES) return luaL_error(L, "loadfont: %s not found", path);
    std::lock_guard<std::mutex> lock(g_mtx);
    const int id = g_next_font++;
    g_pending.push_back({ id, path, size, smooth });
    lua_pushinteger(L, id);
    return 1;
}

int l_screen(lua_State* L) {
    std::lock_guard<std::mutex> lock(g_mtx);
    game::push_vec2(L, g_sw, g_sh);
    return 1;
}

int l_mouse(lua_State* L) {
    std::lock_guard<std::mutex> lock(g_mtx);
    game::push_vec2(L, g_mouse[0], g_mouse[1]);
    return 1;
}

int l_key(lua_State* L) {
    const int vk = (int)luaL_checkinteger(L, 1);
    lua_pushboolean(L, (GetAsyncKeyState(vk) & 0x8000) != 0);
    return 1;
}

int l_w2s(lua_State* L) {
    float p[3];
    if (!game::read_vector(L, 1, p)) return luaL_error(L, "worldtoscreen expects a Vector3");
    float v[4][4];
    float sw = 0.f;
    float sh = 0.f;
    bool ok = false;
    {
        std::lock_guard<std::mutex> lock(g_mtx);
        std::memcpy(v, g_view, sizeof(v));
        sw = g_sw;
        sh = g_sh;
        ok = g_view_ok;
    }
    const float cw = v[3][0] * p[0] + v[3][1] * p[1] + v[3][2] * p[2] + v[3][3];
    if (!ok || cw < 0.1f) {
        game::push_vec2(L, 0.f, 0.f);
        lua_pushboolean(L, 0);
        return 2;
    }
    const float cx = (v[0][0] * p[0] + v[0][1] * p[1] + v[0][2] * p[2] + v[0][3]) / cw;
    const float cy = (v[1][0] * p[0] + v[1][1] * p[1] + v[1][2] * p[2] + v[1][3]) / cw;
    const float sx = sw * 0.5f * cx + sw * 0.5f;
    const float sy = -sh * 0.5f * cy + sh * 0.5f;
    game::push_vec2(L, sx, sy);
    lua_pushboolean(L, sx >= 0.f && sx <= sw && sy >= 0.f && sy <= sh);
    return 2;
}

ImFont* font_of(int id) {
    const auto it = g_fonts.find(id);
    return it != g_fonts.end() && it->second ? it->second : ImGui::GetFont();
}

void snap(ImVec2& a, ImVec2& b, float t) {
    const bool odd = ((int)(t + 0.5f) & 1) != 0;
    const float k = odd ? 0.5f : 0.f;
    a = ImVec2(std::floor(a.x) + k, std::floor(a.y) + k);
    b = ImVec2(std::floor(b.x) + k, std::floor(b.y) + k);
}

void paint(ImDrawList* list, const Obj& o) {
    const ImU32 c = pack(o.color, o.alpha);
    const float t = std::max(1.f, std::floor(o.thickness + 0.5f));
    switch (o.kind) {
    case Kind::line: {
        ImVec2 a(o.pt[0][0], o.pt[0][1]);
        ImVec2 b(o.pt[1][0], o.pt[1][1]);
        snap(a, b, t);
        list->AddLine(a, b, c, t);
        break;
    }
    case Kind::square: {
        const float x0 = std::floor(o.pt[0][0]);
        const float y0 = std::floor(o.pt[0][1]);
        const float x1 = std::floor(o.pt[0][0] + o.pt[1][0]);
        const float y1 = std::floor(o.pt[0][1] + o.pt[1][1]);
        if (o.shadow) {
            const ImU32 sc = pack(o.scolor, o.alpha);
            const float dx = o.soff[0];
            const float dy = o.soff[1];
            if (o.filled) list->AddRectFilled(ImVec2(x0 + dx, y0 + dy), ImVec2(x1 + dx, y1 + dy), sc);
            else {
                list->AddRectFilled(ImVec2(x0 + dx, y0 + dy), ImVec2(x1 + dx, y0 + dy + t), sc);
                list->AddRectFilled(ImVec2(x0 + dx, y1 + dy - t), ImVec2(x1 + dx, y1 + dy), sc);
                list->AddRectFilled(ImVec2(x0 + dx, y0 + dy + t), ImVec2(x0 + dx + t, y1 + dy - t), sc);
                list->AddRectFilled(ImVec2(x1 + dx - t, y0 + dy + t), ImVec2(x1 + dx, y1 + dy - t), sc);
            }
        }
        if (o.filled) {
            list->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y1), c);
            break;
        }
        list->AddRectFilled(ImVec2(x0, y0), ImVec2(x1, y0 + t), c);
        list->AddRectFilled(ImVec2(x0, y1 - t), ImVec2(x1, y1), c);
        list->AddRectFilled(ImVec2(x0, y0 + t), ImVec2(x0 + t, y1 - t), c);
        list->AddRectFilled(ImVec2(x1 - t, y0 + t), ImVec2(x1, y1 - t), c);
        break;
    }
    case Kind::circle: {
        const ImVec2 mid(o.pt[0][0], o.pt[0][1]);
        if (o.filled) list->AddCircleFilled(mid, o.radius, c, o.sides);
        else list->AddCircle(mid, o.radius, c, o.sides, t);
        break;
    }
    case Kind::triangle: {
        const ImVec2 a(o.pt[0][0], o.pt[0][1]);
        const ImVec2 b(o.pt[1][0], o.pt[1][1]);
        const ImVec2 d(o.pt[2][0], o.pt[2][1]);
        if (o.filled) list->AddTriangleFilled(a, b, d, c);
        else list->AddTriangle(a, b, d, c, t);
        break;
    }
    case Kind::quad: {
        const ImVec2 a(o.pt[0][0], o.pt[0][1]);
        const ImVec2 b(o.pt[1][0], o.pt[1][1]);
        const ImVec2 d(o.pt[2][0], o.pt[2][1]);
        const ImVec2 e(o.pt[3][0], o.pt[3][1]);
        if (o.filled) list->AddQuadFilled(a, b, d, e, c);
        else list->AddQuad(a, b, d, e, c, t);
        break;
    }
    case Kind::text: {
        if (o.text.empty()) break;
        ImFont* font = font_of(o.font);
        ImVec2 at(std::floor(o.pt[0][0]), std::floor(o.pt[0][1]));
        if (o.center) at.x -= std::floor(font->CalcTextSizeA(o.size, FLT_MAX, 0.f, o.text.c_str()).x * 0.5f);
        if (o.shadow) list->AddText(font, o.size, ImVec2(at.x + o.soff[0], at.y + o.soff[1]), pack(o.scolor, o.alpha), o.text.c_str());
        if (o.outline) {
            const ImU32 oc = pack(o.ocolor, o.alpha);
            const ImVec2 d[4] = { { -1.f, 0.f }, { 1.f, 0.f }, { 0.f, -1.f }, { 0.f, 1.f } };
            for (const ImVec2& e : d) list->AddText(font, o.size, ImVec2(at.x + e.x, at.y + e.y), oc, o.text.c_str());
        }
        list->AddText(font, o.size, at, c, o.text.c_str());
        break;
    }
    }
}
} // namespace

void open(lua_State* L) {
    luaL_newmetatable(L, k_mt);
    lua_pushcfunction(L, d_index);
    lua_setfield(L, -2, "__index");
    lua_pushcfunction(L, d_newindex);
    lua_setfield(L, -2, "__newindex");
    lua_pop(L, 1);
    lua_createtable(L, 0, 4);
    lua_pushcfunction(L, l_new);
    lua_setfield(L, -2, "new");
    lua_pushcfunction(L, l_loadfont);
    lua_setfield(L, -2, "loadfont");
    lua_pushcfunction(L, l_clear);
    lua_setfield(L, -2, "clear");
    lua_createtable(L, 0, 4);
    const char* const fonts[] = { "UI", "System", "Plex", "Monospace" };
    for (int i = 0; i < 4; ++i) {
        lua_pushinteger(L, i);
        lua_setfield(L, -2, fonts[i]);
    }
    lua_setfield(L, -2, "Fonts");
    lua_setglobal(L, "Drawing");
    lua_pushcfunction(L, l_w2s);
    lua_setglobal(L, "worldtoscreen");
    lua_pushcfunction(L, l_w2s);
    lua_setglobal(L, "WorldToScreen");
    lua_pushcfunction(L, l_screen);
    lua_setglobal(L, "getscreensize");
    lua_pushcfunction(L, l_mouse);
    lua_setglobal(L, "getmouse");
    lua_pushcfunction(L, l_key);
    lua_setglobal(L, "keydown");
}

void release(int script) {
    if (!script) return;
    std::lock_guard<std::mutex> lock(g_mtx);
    for (auto it = g_objs.begin(); it != g_objs.end();) {
        if (it->second.owner == script) it = g_objs.erase(it);
        else ++it;
    }
}

void pump() {
    std::vector<FontReq> todo;
    {
        std::lock_guard<std::mutex> lock(g_mtx);
        if (!g_builtin) {
            g_builtin = true;
            g_pending.push_back({ 1, "C:\\Windows\\Fonts\\segoeui.ttf", 14.f, true });
            g_pending.push_back({ 2, "C:\\Windows\\Fonts\\verdana.ttf", 13.f, true });
            g_pending.push_back({ 3, "C:\\Windows\\Fonts\\consola.ttf", 13.f, true });
        }
        todo.swap(g_pending);
    }
    ImGuiIO& io = ImGui::GetIO();
    const unsigned int mono = ImGuiFreeTypeLoaderFlags_MonoHinting | ImGuiFreeTypeLoaderFlags_Monochrome;
    for (const FontReq& r : todo) {
        ImFontConfig cfg{};
        cfg.PixelSnapH = true;
        cfg.OversampleH = 1;
        cfg.OversampleV = 1;
        cfg.Flags |= ImFontFlags_NoLoadError;
        cfg.FontLoaderFlags = r.smooth ? 0u : mono;
        ImFont* font = io.Fonts->AddFontFromFileTTF(r.path.c_str(), r.size, &cfg);
        std::lock_guard<std::mutex> lock(g_mtx);
        g_fonts[r.id] = font;
    }
}

void render(ImDrawList* list) {
    std::vector<Obj> frame;
    {
        std::lock_guard<std::mutex> lock(g_mtx);
        frame.reserve(g_objs.size());
        for (const auto& e : g_objs)
            if (e.second.visible) frame.push_back(e.second);
    }
    std::stable_sort(frame.begin(), frame.end(), [](const Obj& a, const Obj& b) { return a.z < b.z; });
    for (const Obj& o : frame) paint(list, o);
}

void tick(memory::ProcessReader& io, std::uintptr_t module_base, int w, int h, HWND__* hwnd) {
    float view[4][4]{};
    std::uintptr_t ve = 0;
    const bool ok = module_base && io.read(module_base + Offsets::VisualEngine::Pointer, ve) && ve >= 0x10000 && io.read(ve + Offsets::VisualEngine::ViewMatrix, view);
    POINT pt{};
    GetCursorPos(&pt);
    if (hwnd) ScreenToClient(hwnd, &pt);
    std::lock_guard<std::mutex> lock(g_mtx);
    g_view_ok = ok;
    if (ok) std::memcpy(g_view, view, sizeof(view));
    g_sw = (float)w;
    g_sh = (float)h;
    g_mouse[0] = (float)pt.x;
    g_mouse[1] = (float)pt.y;
}
} // namespace cheat::luavm::draw
