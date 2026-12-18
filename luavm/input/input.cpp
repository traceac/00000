#include "input.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <windows.h>

namespace cheat::luavm::input {
namespace {
void send(INPUT in) { SendInput(1, &in, sizeof(in)); }

int move_rel(lua_State* L) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = (LONG)luaL_checkinteger(L, 1);
    in.mi.dy = (LONG)luaL_checkinteger(L, 2);
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    send(in);
    return 0;
}

int move_abs(lua_State* L) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dx = (LONG)(luaL_checknumber(L, 1) * 65535.0 / (GetSystemMetrics(SM_CXSCREEN) > 1 ? GetSystemMetrics(SM_CXSCREEN) - 1 : 1));
    in.mi.dy = (LONG)(luaL_checknumber(L, 2) * 65535.0 / (GetSystemMetrics(SM_CYSCREEN) > 1 ? GetSystemMetrics(SM_CYSCREEN) - 1 : 1));
    in.mi.dwFlags = MOUSEEVENTF_MOVE | MOUSEEVENTF_ABSOLUTE;
    send(in);
    return 0;
}

int mouse1press(lua_State*) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_LEFTDOWN;
    send(in);
    return 0;
}

int mouse1release(lua_State*) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_LEFTUP;
    send(in);
    return 0;
}

int mouse1click(lua_State*) {
    mouse1press(nullptr);
    mouse1release(nullptr);
    return 0;
}

int mouse2press(lua_State*) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_RIGHTDOWN;
    send(in);
    return 0;
}

int mouse2release(lua_State*) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_RIGHTUP;
    send(in);
    return 0;
}

int mouse2click(lua_State*) {
    mouse2press(nullptr);
    mouse2release(nullptr);
    return 0;
}

int scroll(lua_State* L) {
    INPUT in{};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_WHEEL;
    in.mi.mouseData = (DWORD)luaL_checkinteger(L, 1);
    send(in);
    return 0;
}

int key(lua_State* L, bool down) {
    INPUT in{};
    in.type = INPUT_KEYBOARD;
    in.ki.wVk = (WORD)luaL_checkinteger(L, 1);
    in.ki.dwFlags = down ? 0 : KEYEVENTF_KEYUP;
    send(in);
    return 0;
}

int key_press(lua_State* L) { return key(L, true); }
int key_release(lua_State* L) { return key(L, false); }
} // namespace

void open(lua_State* L) {
    lua_pushcfunction(L, move_rel);
    lua_setglobal(L, "mousemoverel");
    lua_pushcfunction(L, move_abs);
    lua_setglobal(L, "mousemoveabs");
    lua_pushcfunction(L, mouse1press);
    lua_setglobal(L, "mouse1press");
    lua_pushcfunction(L, mouse1release);
    lua_setglobal(L, "mouse1release");
    lua_pushcfunction(L, mouse1click);
    lua_setglobal(L, "mouse1click");
    lua_pushcfunction(L, mouse2press);
    lua_setglobal(L, "mouse2press");
    lua_pushcfunction(L, mouse2release);
    lua_setglobal(L, "mouse2release");
    lua_pushcfunction(L, mouse2click);
    lua_setglobal(L, "mouse2click");
    lua_pushcfunction(L, scroll);
    lua_setglobal(L, "mousescroll");
    lua_pushcfunction(L, key_press);
    lua_setglobal(L, "keypress");
    lua_pushcfunction(L, key_release);
    lua_setglobal(L, "keyrelease");
}
} // namespace cheat::luavm::input
