#include "net.h"
#include "../game/instance.h"

extern "C" {
#include "lua.h"
#include "lauxlib.h"
}

#include <windows.h>
#include <winhttp.h>

#include <cstdlib>
#include <string>

#pragma comment(lib, "winhttp.lib")

namespace cheat::luavm::net {
namespace {
struct Url {
    bool https = true;
    std::wstring host;
    std::wstring path = L"/";
    INTERNET_PORT port = INTERNET_DEFAULT_HTTPS_PORT;
};

bool wide(const std::string& in, std::wstring& out) {
    if (in.empty()) {
        out.clear();
        return true;
    }
    const int n = MultiByteToWideChar(CP_UTF8, 0, in.data(), (int)in.size(), nullptr, 0);
    if (n <= 0) return false;
    out.resize((std::size_t)n);
    return MultiByteToWideChar(CP_UTF8, 0, in.data(), (int)in.size(), out.data(), n) == n;
}

bool parse_url(const std::string& text, Url& url) {
    std::string rest = text;
    url.https = true;
    url.port = INTERNET_DEFAULT_HTTPS_PORT;
    if (rest.rfind("https://", 0) == 0) rest.erase(0, 8);
    else if (rest.rfind("http://", 0) == 0) {
        rest.erase(0, 7);
        url.https = false;
        url.port = INTERNET_DEFAULT_HTTP_PORT;
    } else return false;
    const std::size_t slash = rest.find('/');
    std::string host = slash == std::string::npos ? rest : rest.substr(0, slash);
    std::string path = slash == std::string::npos ? "/" : rest.substr(slash);
    const std::size_t colon = host.find(':');
    if (colon != std::string::npos) {
        url.port = (INTERNET_PORT)std::strtoul(host.c_str() + colon + 1, nullptr, 10);
        host.erase(colon);
    }
    if (host.empty() || !wide(host, url.host) || !wide(path, url.path)) return false;
    return true;
}

bool exchange(const Url& url, const std::wstring& method, const std::string& body, const std::wstring& headers, int& status, std::string& out, std::string& err) {
    HINTERNET ses = WinHttpOpen(L"luavm", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) { err = "open"; return false; }
    HINTERNET con = WinHttpConnect(ses, url.host.c_str(), url.port, 0);
    if (!con) { WinHttpCloseHandle(ses); err = "connect"; return false; }
    HINTERNET req = WinHttpOpenRequest(con, method.c_str(), url.path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, url.https ? WINHTTP_FLAG_SECURE : 0);
    if (!req) { WinHttpCloseHandle(con); WinHttpCloseHandle(ses); err = "request"; return false; }
    const bool sent = WinHttpSendRequest(req, headers.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : headers.c_str(), headers.empty() ? 0 : (DWORD)-1, body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(), (DWORD)body.size(), (DWORD)body.size(), 0);
    if (!sent || !WinHttpReceiveResponse(req, nullptr)) {
        WinHttpCloseHandle(req);
        WinHttpCloseHandle(con);
        WinHttpCloseHandle(ses);
        err = "send";
        return false;
    }
    DWORD code = 0;
    DWORD sz = sizeof(code);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &sz, WINHTTP_NO_HEADER_INDEX);
    status = (int)code;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(req, &avail)) break;
        if (!avail) break;
        std::string chunk(avail, '\0');
        DWORD got = 0;
        if (!WinHttpReadData(req, chunk.data(), avail, &got)) break;
        chunk.resize(got);
        out += chunk;
    }
    WinHttpCloseHandle(req);
    WinHttpCloseHandle(con);
    WinHttpCloseHandle(ses);
    return true;
}

int load_string(lua_State* L) {
    std::size_t len = 0;
    const char* src = luaL_checklstring(L, 1, &len);
    const char* name = luaL_optstring(L, 2, "=loadstring");
    if (luaL_loadbufferx(L, src, len, name, "t") != LUA_OK) {
        lua_pushnil(L);
        lua_insert(L, -2);
        return 2;
    }
    return 1;
}

int request(lua_State* L) {
    luaL_checktype(L, 1, LUA_TTABLE);
    lua_getfield(L, 1, "Url");
    const char* url_text = luaL_checkstring(L, -1);
    lua_pop(L, 1);
    Url url;
    if (!parse_url(url_text, url)) return luaL_error(L, "request: bad Url");
    lua_getfield(L, 1, "Method");
    const char* method = luaL_optstring(L, -1, "GET");
    lua_pop(L, 1);
    std::wstring wmethod;
    if (!wide(method, wmethod)) return luaL_error(L, "request: bad Method");
    lua_getfield(L, 1, "Body");
    std::size_t blen = 0;
    const char* body = lua_tolstring(L, -1, &blen);
    std::string payload = body ? std::string(body, blen) : std::string();
    lua_pop(L, 1);
    std::wstring headers;
    lua_getfield(L, 1, "Headers");
    if (lua_istable(L, -1)) {
        lua_pushnil(L);
        while (lua_next(L, -2) != 0) {
            const char* k = lua_tostring(L, -2);
            const char* v = lua_tostring(L, -1);
            if (k && v) {
                std::wstring wk;
                std::wstring wv;
                if (wide(k, wk) && wide(v, wv)) headers += wk + L": " + wv + L"\r\n";
            }
            lua_pop(L, 1);
        }
    }
    lua_pop(L, 1);
    int status = 0;
    std::string out;
    std::string err;
    const bool ok = exchange(url, wmethod, payload, headers, status, out, err);
    lua_createtable(L, 0, 4);
    lua_pushboolean(L, ok);
    lua_setfield(L, -2, "Success");
    lua_pushinteger(L, status);
    lua_setfield(L, -2, "StatusCode");
    lua_pushlstring(L, out.data(), out.size());
    lua_setfield(L, -2, "Body");
    if (!ok) {
        lua_pushstring(L, err.c_str());
        lua_setfield(L, -2, "Error");
    }
    return 1;
}
} // namespace

int http_get(lua_State* L) {
    std::uint64_t inst = 0;
    const int idx = cheat::luavm::game::read_instance(L, 1, inst) ? 2 : 1;
    const char* text = luaL_checkstring(L, idx);
    Url url;
    if (!parse_url(text, url)) return luaL_error(L, "HttpGet: bad url");
    int status = 0;
    std::string out;
    std::string err;
    if (!exchange(url, L"GET", "", L"", status, out, err)) return luaL_error(L, "HttpGet failed: %s", err.c_str());
    lua_pushlstring(L, out.data(), out.size());
    return 1;
}

void open(lua_State* L) {
    lua_pushcfunction(L, http_get);
    lua_setglobal(L, "HttpGet");
    lua_pushcfunction(L, request);
    lua_setglobal(L, "request");
    lua_pushcfunction(L, load_string);
    lua_setglobal(L, "loadstring");
}
} // namespace cheat::luavm::net
