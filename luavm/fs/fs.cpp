#include "fs.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <string>

namespace cheat::luavm::fs {
namespace {
namespace fs = std::filesystem;

fs::path root() {
    wchar_t buf[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    fs::path dir = fs::path(buf).parent_path() / "workspace";
    std::error_code ec;
    fs::create_directories(dir, ec);
    return dir;
}

bool resolve(const char* text, fs::path& out) {
    if (!text || !text[0]) return false;
    std::string s = text;
    for (char& c : s)
        if (c == '\\') c = '/';
    if (s[0] == '/' || (s.size() > 1 && s[1] == ':')) return false;
    fs::path rel;
    std::size_t i = 0;
    while (i < s.size()) {
        const std::size_t n = s.find('/', i);
        const std::string part = s.substr(i, n == std::string::npos ? std::string::npos : n - i);
        i = n == std::string::npos ? s.size() : n + 1;
        if (part.empty() || part == ".") continue;
        if (part == "..") return false;
        rel /= part;
    }
    out = root() / rel;
    return true;
}

int read_file(lua_State* L) {
    fs::path path;
    if (!resolve(luaL_checkstring(L, 1), path)) return luaL_error(L, "readfile: bad path");
    std::ifstream in(path, std::ios::binary);
    if (!in) return luaL_error(L, "readfile: cannot open %s", lua_tostring(L, 1));
    std::string data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    lua_pushlstring(L, data.data(), data.size());
    return 1;
}

int write_file(lua_State* L, bool append) {
    fs::path path;
    if (!resolve(luaL_checkstring(L, 1), path)) return luaL_error(L, "writefile: bad path");
    std::size_t len = 0;
    const char* data = luaL_checklstring(L, 2, &len);
    std::error_code ec;
    if (path.has_parent_path()) fs::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | (append ? std::ios::app : std::ios::trunc));
    if (!out) return luaL_error(L, "writefile: cannot open");
    out.write(data, (std::streamsize)len);
    lua_pushboolean(L, out.good());
    return 1;
}

int l_write(lua_State* L) { return write_file(L, false); }
int l_append(lua_State* L) { return write_file(L, true); }

int is_file(lua_State* L) {
    fs::path path;
    lua_pushboolean(L, resolve(luaL_checkstring(L, 1), path) && fs::is_regular_file(path));
    return 1;
}

int is_folder(lua_State* L) {
    fs::path path;
    lua_pushboolean(L, resolve(luaL_checkstring(L, 1), path) && fs::is_directory(path));
    return 1;
}

int list_files(lua_State* L) {
    fs::path path;
    const char* text = luaL_optstring(L, 1, "");
    if (text[0] == 0) path = root();
    else if (!resolve(text, path)) return luaL_error(L, "listfiles: bad path");
    lua_newtable(L);
    if (!fs::is_directory(path)) return 1;
    int i = 1;
    for (const fs::directory_entry& ent : fs::directory_iterator(path)) {
        lua_pushstring(L, ent.path().filename().string().c_str());
        lua_rawseti(L, -2, i++);
    }
    return 1;
}

int make_folder(lua_State* L) {
    fs::path path;
    if (!resolve(luaL_checkstring(L, 1), path)) return luaL_error(L, "makefolder: bad path");
    std::error_code ec;
    fs::create_directories(path, ec);
    lua_pushboolean(L, !ec);
    return 1;
}

int del_file(lua_State* L) {
    fs::path path;
    if (!resolve(luaL_checkstring(L, 1), path)) return luaL_error(L, "delfile: bad path");
    std::error_code ec;
    const bool ok = fs::is_regular_file(path) && fs::remove(path, ec);
    lua_pushboolean(L, ok && !ec);
    return 1;
}

int del_folder(lua_State* L) {
    fs::path path;
    if (!resolve(luaL_checkstring(L, 1), path)) return luaL_error(L, "delfolder: bad path");
    std::error_code ec;
    const auto n = fs::remove_all(path, ec);
    lua_pushboolean(L, n > 0 && !ec);
    return 1;
}
} // namespace

void open(lua_State* L) {
    lua_pushcfunction(L, read_file);
    lua_setglobal(L, "readfile");
    lua_pushcfunction(L, l_write);
    lua_setglobal(L, "writefile");
    lua_pushcfunction(L, l_append);
    lua_setglobal(L, "appendfile");
    lua_pushcfunction(L, is_file);
    lua_setglobal(L, "isfile");
    lua_pushcfunction(L, is_folder);
    lua_setglobal(L, "isfolder");
    lua_pushcfunction(L, list_files);
    lua_setglobal(L, "listfiles");
    lua_pushcfunction(L, make_folder);
    lua_setglobal(L, "makefolder");
    lua_pushcfunction(L, del_file);
    lua_setglobal(L, "delfile");
    lua_pushcfunction(L, del_folder);
    lua_setglobal(L, "delfolder");
}
} // namespace cheat::luavm::fs
