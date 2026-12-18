#include "mcp.h"

#include "../panel/panel.h"
#include "../core/vm.h"
#include "../../visuals/explorer/explorer.h"
#include "../../visuals/explorer/decompiler.h"

#include <winsock2.h>
#include <ws2tcpip.h>

#include <atomic>
#include <cctype>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>
#include <utility>
#include <vector>

namespace cheat::luavm::mcp {
namespace {

constexpr unsigned short k_port = 8765;

std::atomic<bool> g_run{ false };
std::mutex g_mu;
SOCKET g_listen = INVALID_SOCKET;
std::thread g_thread;
std::string g_status = "off";

struct Val {
    enum Kind { nul, str, num, boolean, obj, arr } kind = nul;
    std::string s;
    double n = 0;
    bool b = false;
    std::vector<std::pair<std::string, Val>> o;
    std::vector<Val> a;

    const Val* find(const char* key) const {
        if (kind != obj) return nullptr;
        for (const auto& kv : o)
            if (kv.first == key) return &kv.second;
        return nullptr;
    }
};

struct Parser {
    const char* p;
    const char* end;
    bool ok = true;
    int depth = 0;

    void ws() {
        while (p < end && (*p == ' ' || *p == '\n' || *p == '\r' || *p == '\t')) ++p;
    }

    bool eat(char c) {
        ws();
        if (p >= end || *p != c) { ok = false; return false; }
        ++p;
        return true;
    }

    std::string str() {
        std::string out;
        if (!eat('"')) return out;
        while (p < end && *p != '"') {
            unsigned char c = (unsigned char)*p++;
            if (c != '\\') {
                out.push_back((char)c);
                continue;
            }
            if (p >= end) { ok = false; break; }
            char e = *p++;
            if (e == '"' || e == '\\' || e == '/') out.push_back(e);
            else if (e == 'n') out.push_back('\n');
            else if (e == 'r') out.push_back('\r');
            else if (e == 't') out.push_back('\t');
            else if (e == 'u' && p + 4 <= end) {
                unsigned v = 0;
                for (int i = 0; i < 4; ++i) {
                    char h = *p++;
                    v <<= 4;
                    if (h >= '0' && h <= '9') v |= (unsigned)(h - '0');
                    else if (h >= 'a' && h <= 'f') v |= (unsigned)(h - 'a' + 10);
                    else if (h >= 'A' && h <= 'F') v |= (unsigned)(h - 'A' + 10);
                    else ok = false;
                }
                if (v < 0x80) out.push_back((char)v);
                else if (v < 0x800) {
                    out.push_back((char)(0xC0 | (v >> 6)));
                    out.push_back((char)(0x80 | (v & 0x3F)));
                } else {
                    out.push_back((char)(0xE0 | (v >> 12)));
                    out.push_back((char)(0x80 | ((v >> 6) & 0x3F)));
                    out.push_back((char)(0x80 | (v & 0x3F)));
                }
            } else ok = false;
        }
        if (p >= end || *p != '"') ok = false;
        else ++p;
        return out;
    }

    Val parse() {
        Val v;
        if (depth > 12) { ok = false; return v; }
        ++depth;
        ws();
        if (p >= end) { ok = false; --depth; return v; }
        if (*p == '"') { v.kind = Val::str; v.s = str(); --depth; return v; }
        if (*p == '{') {
            v.kind = Val::obj;
            ++p;
            ws();
            if (p < end && *p == '}') { ++p; --depth; return v; }
            while (ok) {
                std::string key = str();
                if (!eat(':')) break;
                Val child = parse();
                v.o.push_back({ std::move(key), std::move(child) });
                ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == '}') { ++p; break; }
                ok = false;
                break;
            }
            --depth;
            return v;
        }
        if (*p == '[') {
            v.kind = Val::arr;
            ++p;
            ws();
            if (p < end && *p == ']') { ++p; --depth; return v; }
            while (ok) {
                v.a.push_back(parse());
                ws();
                if (p < end && *p == ',') { ++p; continue; }
                if (p < end && *p == ']') { ++p; break; }
                ok = false;
                break;
            }
            --depth;
            return v;
        }
        if (end - p >= 4 && std::memcmp(p, "true", 4) == 0) { p += 4; v.kind = Val::boolean; v.b = true; --depth; return v; }
        if (end - p >= 5 && std::memcmp(p, "false", 5) == 0) { p += 5; v.kind = Val::boolean; v.b = false; --depth; return v; }
        if (end - p >= 4 && std::memcmp(p, "null", 4) == 0) { p += 4; --depth; return v; }
        char* stop = nullptr;
        v.n = std::strtod(p, &stop);
        if (stop == p) { ok = false; --depth; return v; }
        p = stop;
        v.kind = Val::num;
        --depth;
        return v;
    }
};

std::string quote(const std::string& s) {
    std::string o;
    o.push_back('"');
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { o.push_back('\\'); o.push_back((char)c); }
        else if (c == '\n') o += "\\n";
        else if (c == '\r') o += "\\r";
        else if (c == '\t') o += "\\t";
        else if (c < 0x20) {
            char b[8];
            std::snprintf(b, sizeof(b), "\\u%04x", c);
            o += b;
        } else o.push_back((char)c);
    }
    o.push_back('"');
    return o;
}

std::string id_json(const Val& root) {
    const Val* id = root.find("id");
    if (!id || id->kind == Val::nul) return "null";
    if (id->kind == Val::str) return quote(id->s);
    if (id->kind == Val::num) {
        const long long v = (long long)id->n;
        if ((double)v == id->n) return std::to_string(v);
        char b[64];
        std::snprintf(b, sizeof(b), "%.16g", id->n);
        return b;
    }
    return "null";
}

bool has_id(const Val& root) {
    const Val* id = root.find("id");
    return id && id->kind != Val::nul;
}

const char* k_tools =
    "{\"tools\":["
    "{\"name\":\"game_children\",\"description\":\"List children of a Roblox instance path. Empty path or game is the DataModel. Example: ReplicatedStorage or game.ReplicatedStorage.Shop.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}}}},"
    "{\"name\":\"game_find\",\"description\":\"Find instances under game by name substring and optional exact ClassName. Returns path, class, and address.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"name\":{\"type\":\"string\"},\"class\":{\"type\":\"string\"},\"limit\":{\"type\":\"integer\"}}}},"
    "{\"name\":\"decompile\",\"description\":\"Decompile a LocalScript, ModuleScript, or Script by path. Opens a window in the cheat and returns the source.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"path\":{\"type\":\"string\"}},\"required\":[\"path\"]}},"
    "{\"name\":\"executor_set\",\"description\":\"Replace the Lua editor text so the user can see it. Does not run it.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\"}},\"required\":[\"source\"]}},"
    "{\"name\":\"executor_get\",\"description\":\"Read the current Lua editor text.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"executor_run\",\"description\":\"Write source into the editor when given, then start that script. Returns the script id immediately. Poll output for prints and errors.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"source\":{\"type\":\"string\"}}}},"
    "{\"name\":\"executor_stop\",\"description\":\"Unhook one running script by id.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"id\":{\"type\":\"integer\"}},\"required\":[\"id\"]}},"
    "{\"name\":\"executor_stop_all\",\"description\":\"Unhook every running script.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}},"
    "{\"name\":\"output\",\"description\":\"Read lua output lines since index from. Levels are out, warn, and err.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{\"from\":{\"type\":\"integer\"}}}},"
    "{\"name\":\"scripts\",\"description\":\"List scripts that are still running.\",\"inputSchema\":{\"type\":\"object\",\"properties\":{}}}"
    "]}";

std::string arg_str(const Val* args, const char* key) {
    if (!args) return {};
    const Val* v = args->find(key);
    if (!v || v->kind != Val::str) return {};
    return v->s;
}

int arg_int(const Val* args, const char* key, int def) {
    if (!args) return def;
    const Val* v = args->find(key);
    if (!v || v->kind != Val::num) return def;
    return (int)v->n;
}

std::string inst_line(const explorer::Inst& c) {
    char addr[32];
    std::snprintf(addr, sizeof(addr), "0x%llX", (unsigned long long)c.address);
    return c.path + " [" + c.cls + "] " + addr;
}

struct Reply {
    std::string text;
    bool err = false;
};

Reply call_tool(const std::string& name, const Val* args) {
    if (name == "game_children") {
        std::vector<explorer::Inst> kids;
        std::string err;
        if (!explorer::list_children(arg_str(args, "path"), kids, err)) return { err, true };
        std::string text;
        for (const explorer::Inst& c : kids) {
            text += inst_line(c);
            text.push_back('\n');
        }
        if (kids.size() == 512) text += "(capped)\n";
        if (text.empty()) text = "(no children)\n";
        return { text, false };
    }
    if (name == "game_find") {
        std::vector<explorer::Inst> hits;
        std::string err;
        if (!explorer::find_inst(arg_str(args, "name"), arg_str(args, "class"), arg_int(args, "limit", 40), hits, err)) return { err, true };
        std::string text;
        for (const explorer::Inst& c : hits) {
            text += inst_line(c);
            text.push_back('\n');
        }
        if (text.empty()) text = "(none)\n";
        return { text, false };
    }
    if (name == "decompile") {
        const std::string path = arg_str(args, "path");
        if (path.empty()) return { "need path", true };
        explorer::Inst inst;
        std::string err;
        if (!explorer::resolve_path(path, inst, err)) return { err, true };
        if (!explorer::is_script_class(inst.cls)) return { inst.path + " is " + inst.cls, true };
        const std::string src = explorer::decompile_text(inst.address, inst.name, inst.cls);
        const bool bad = src.find("no bytecode") != std::string::npos || src.find("decompile failed") != std::string::npos || src.find("not Luau") != std::string::npos;
        return { src, bad };
    }
    if (name == "executor_set") {
        const std::string src = arg_str(args, "source");
        if (src.size() > 400000) return { "script too large", true };
        panel::set_source(src);
        return { "editor updated\n", false };
    }
    if (name == "executor_get") return { panel::source(), false };
    if (name == "executor_run") {
        std::string src = arg_str(args, "source");
        if (!src.empty()) {
            if (src.size() > 400000) return { "script too large", true };
            panel::set_source(src);
        } else {
            src = panel::source();
            panel::reveal();
        }
        if (src.empty()) return { "editor empty", true };
        const int id = run(src);
        return { "id " + std::to_string(id) + "\n", false };
    }
    if (name == "executor_stop") {
        const int id = arg_int(args, "id", 0);
        if (id <= 0) return { "need id", true };
        kill(id);
        return { "stopping " + std::to_string(id) + "\n", false };
    }
    if (name == "executor_stop_all") {
        kill_all();
        return { "stopping all\n", false };
    }
    if (name == "output") {
        const auto all = lines();
        int from = arg_int(args, "from", 0);
        if (from < 0) from = 0;
        if (from > (int)all.size()) from = (int)all.size();
        std::string text;
        for (int i = from; i < (int)all.size(); ++i) {
            const char* lv = all[i].level == Level::err ? "err" : all[i].level == Level::warn ? "warn" : "out";
            text += lv;
            text += " ";
            text += all[i].text;
            text.push_back('\n');
        }
        text += "next " + std::to_string(all.size()) + "\n";
        return { text, false };
    }
    if (name == "scripts") {
        std::string text;
        for (const ScriptInfo& s : scripts()) {
            text += std::to_string(s.id) + " " + s.name + " " + std::to_string(s.seconds) + "s";
            if (s.stopping) text += " stopping";
            text.push_back('\n');
        }
        if (text.empty()) text = "(none)\n";
        return { text, false };
    }
    return { "unknown tool " + name, true };
}

std::string tool_result(const std::string& text, bool err) {
    return std::string("{\"content\":[{\"type\":\"text\",\"text\":") + quote(text) + "}],\"isError\":" + (err ? "true" : "false") + "}";
}

std::string handle_rpc(const std::string& body) {
    Parser ps{ body.data(), body.data() + body.size(), true, 0 };
    Val root = ps.parse();
    if (!ps.ok || root.kind != Val::obj) return "{\"jsonrpc\":\"2.0\",\"id\":null,\"error\":{\"code\":-32700,\"message\":\"parse error\"}}";
    const Val* method = root.find("method");
    if (!method || method->kind != Val::str) return "{\"jsonrpc\":\"2.0\",\"id\":" + id_json(root) + ",\"error\":{\"code\":-32600,\"message\":\"invalid request\"}}";
    const std::string& m = method->s;
    const bool notify = !has_id(root) || m.compare(0, 14, "notifications/") == 0;
    if (notify) return {};
    const std::string id = id_json(root);
    if (m == "initialize") {
        std::string ver = "2024-11-05";
        if (const Val* params = root.find("params")) {
            if (const Val* pv = params->find("protocolVersion")) {
                if (pv->kind == Val::str && (pv->s == "2024-11-05" || pv->s == "2025-03-26" || pv->s == "2025-06-18")) ver = pv->s;
            }
        }
        const std::string result =
            std::string("{\"protocolVersion\":") + quote(ver) +
            ",\"capabilities\":{\"tools\":{\"listChanged\":false}},\"serverInfo\":{\"name\":\"cleanesp\",\"version\":\"1\"},"
            "\"instructions\":\"Locate instances with game_children and game_find. decompile opens a window and returns source. executor_set writes the Lua editor so the user sees the script. executor_run starts it and returns an id immediately; then poll output. executor_stop and executor_stop_all unhook scripts. err lines are failures.\"}";
        return "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":" + result + "}";
    }
    if (m == "tools/list") return "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":" + k_tools + "}";
    if (m == "ping") return "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":{}}";
    if (m == "tools/call") {
        const Val* params = root.find("params");
        const Val* n = params ? params->find("name") : nullptr;
        if (!n || n->kind != Val::str) return "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"error\":{\"code\":-32602,\"message\":\"missing tool name\"}}";
        const Val* args = params ? params->find("arguments") : nullptr;
        if (args && args->kind != Val::obj) args = nullptr;
        Reply reply = call_tool(n->s, args);
        return "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"result\":" + tool_result(reply.text, reply.err) + "}";
    }
    return "{\"jsonrpc\":\"2.0\",\"id\":" + id + ",\"error\":{\"code\":-32601,\"message\":\"method not found\"}}";
}

void send_all(SOCKET c, const char* p, int n) {
    while (n > 0) {
        const int w = send(c, p, n, 0);
        if (w <= 0) return;
        p += w;
        n -= w;
    }
}

void http_send(SOCKET c, int code, const char* reason, const std::string& body) {
    std::string head = "HTTP/1.1 " + std::to_string(code) + " " + reason + "\r\n";
    head += "Content-Type: application/json\r\n";
    head += "Mcp-Session-Id: esp\r\n";
    head += "Connection: close\r\n";
    head += "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n";
    send_all(c, head.data(), (int)head.size());
    if (!body.empty()) send_all(c, body.data(), (int)body.size());
}

int header_len(const std::string& h, const char* key) {
    const std::size_t n = std::strlen(key);
    for (std::size_t i = 0; i + n < h.size(); ++i) {
        bool match = true;
        for (std::size_t k = 0; k < n; ++k) {
            if (std::tolower((unsigned char)h[i + k]) != std::tolower((unsigned char)key[k])) { match = false; break; }
        }
        if (!match || h[i + n] != ':') continue;
        std::size_t j = i + n + 1;
        while (j < h.size() && h[j] == ' ') ++j;
        return std::atoi(h.c_str() + j);
    }
    return -1;
}

void client(SOCKET c) {
    std::string buf;
    std::size_t head = std::string::npos;
    while (head == std::string::npos) {
        char tmp[4096];
        const int n = recv(c, tmp, sizeof(tmp), 0);
        if (n <= 0) return;
        buf.append(tmp, tmp + n);
        if (buf.size() > 1024 * 1024) return;
        head = buf.find("\r\n\r\n");
    }
    const std::string headers = buf.substr(0, head);
    const int len = header_len(headers, "content-length");
    if (len < 0 || len > 1024 * 1024) {
        http_send(c, 411, "Length Required", "");
        return;
    }
    std::string body = buf.substr(head + 4);
    while ((int)body.size() < len) {
        char tmp[4096];
        const int n = recv(c, tmp, sizeof(tmp), 0);
        if (n <= 0) return;
        body.append(tmp, tmp + n);
    }
    body.resize(len);
    const bool post = headers.compare(0, 5, "POST ") == 0;
    const bool is_mcp = headers.find(" /mcp ") != std::string::npos || headers.find(" /mcp?") != std::string::npos || headers.find(" /mcp/") != std::string::npos;
    if (!post || !is_mcp) {
        http_send(c, 404, "Not Found", "");
        return;
    }
    const std::string rpc = handle_rpc(body);
    if (rpc.empty()) http_send(c, 202, "Accepted", "");
    else http_send(c, 200, "OK", rpc);
}

void serve() {
    WSADATA data{};
    if (WSAStartup(MAKEWORD(2, 2), &data) != 0) {
        std::lock_guard<std::mutex> lock(g_mu);
        g_status = "bind failed";
        g_run.store(false);
        return;
    }
    SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (s == INVALID_SOCKET) {
        WSACleanup();
        std::lock_guard<std::mutex> lock(g_mu);
        g_status = "bind failed";
        g_run.store(false);
        return;
    }
    BOOL yes = 1;
    setsockopt(s, SOL_SOCKET, SO_REUSEADDR, (const char*)&yes, sizeof(yes));
    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(k_port);
    inet_pton(AF_INET, "127.0.0.1", &addr.sin_addr);
    if (bind(s, (sockaddr*)&addr, sizeof(addr)) != 0 || listen(s, 8) != 0) {
        closesocket(s);
        WSACleanup();
        std::lock_guard<std::mutex> lock(g_mu);
        g_status = "bind failed";
        g_run.store(false);
        return;
    }
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_listen = s;
        g_status = "http://127.0.0.1:8765/mcp";
    }
    while (g_run.load()) {
        fd_set rfds;
        FD_ZERO(&rfds);
        FD_SET(s, &rfds);
        timeval tv{ 0, 200000 };
        const int ready = select(0, &rfds, nullptr, nullptr, &tv);
        if (!g_run.load()) break;
        if (ready <= 0) continue;
        SOCKET c = accept(s, nullptr, nullptr);
        if (c == INVALID_SOCKET) continue;
        client(c);
        closesocket(c);
    }
    {
        std::lock_guard<std::mutex> lock(g_mu);
        if (g_listen == s) g_listen = INVALID_SOCKET;
    }
    closesocket(s);
    WSACleanup();
}

} // namespace

void set_enabled(bool on) {
    if (on) {
        if (g_run.load()) return;
        if (g_thread.joinable()) g_thread.join();
        g_run.store(true);
        g_thread = std::thread(serve);
        return;
    }
    if (!g_run.exchange(false)) return;
    SOCKET s = INVALID_SOCKET;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        s = g_listen;
        g_listen = INVALID_SOCKET;
        g_status = "off";
    }
    if (s != INVALID_SOCKET) closesocket(s);
}

bool enabled() { return g_run.load(); }

std::string status() {
    std::lock_guard<std::mutex> lock(g_mu);
    return g_status;
}

}
