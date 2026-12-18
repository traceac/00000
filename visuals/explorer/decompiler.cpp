#include "decompiler.h"
#include "lift/lift.h"

#include "../../luavm/core/link.h"

#include "../../../gui/imgui/imgui.h"

#include <zstd.h>

#include <windows.h>
#include <winhttp.h>

#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

namespace cheat::explorer {
namespace {

constexpr std::uintptr_t k_min_ptr = 0x10000ull;
constexpr std::uintptr_t k_max_ptr = 0x00007FF000000000ull;
constexpr std::size_t k_min_blob = 8;
constexpr std::size_t k_max_blob = 8ull << 20;


constexpr std::uint8_t k_sig[4] = { 'R', 'S', 'B', '1' };
constexpr std::uint8_t k_mul = 41;
constexpr std::uint32_t k_seed = 42;

constexpr std::uint32_t k_p1 = 2654435761u;
constexpr std::uint32_t k_p2 = 2246822519u;
constexpr std::uint32_t k_p3 = 3266489917u;
constexpr std::uint32_t k_p4 = 668265263u;
constexpr std::uint32_t k_p5 = 374761393u;

struct Win {
    std::string title;
    std::string code;
    bool open = true;
};

std::mutex g_mu;
std::vector<std::shared_ptr<Win>> g_wins;
int g_seq = 0;

bool ok_ptr(std::uintptr_t p) {
    return p > k_min_ptr && p < k_max_ptr;
}

std::uint32_t rotl(std::uint32_t x, int r) {
    return (x << r) | (x >> (32 - r));
}

std::uint32_t read32(const std::uint8_t* p) {
    std::uint32_t v = 0;
    std::memcpy(&v, p, 4);
    return v;
}

std::uint32_t xxh32(const void* input, std::size_t len, std::uint32_t seed) {
    const auto* p = static_cast<const std::uint8_t*>(input);
    const auto* end = p + len;
    std::uint32_t h = 0;
    if (len >= 16) {
        std::uint32_t v1 = seed + k_p1 + k_p2;
        std::uint32_t v2 = seed + k_p2;
        std::uint32_t v3 = seed;
        std::uint32_t v4 = seed - k_p1;
        const auto* limit = end - 16;
        do {
            v1 = rotl(v1 + read32(p) * k_p2, 13) * k_p1; p += 4;
            v2 = rotl(v2 + read32(p) * k_p2, 13) * k_p1; p += 4;
            v3 = rotl(v3 + read32(p) * k_p2, 13) * k_p1; p += 4;
            v4 = rotl(v4 + read32(p) * k_p2, 13) * k_p1; p += 4;
        } while (p <= limit);
        h = rotl(v1, 1) + rotl(v2, 7) + rotl(v3, 12) + rotl(v4, 18);
    } else {
        h = seed + k_p5;
    }
    h += static_cast<std::uint32_t>(len);
    while (p + 4 <= end) {
        h += read32(p) * k_p3;
        h = rotl(h, 17) * k_p4;
        p += 4;
    }
    while (p < end) {
        h += (*p++) * k_p5;
        h = rotl(h, 11) * k_p1;
    }
    h ^= h >> 15;
    h *= k_p2;
    h ^= h >> 13;
    h *= k_p3;
    h ^= h >> 16;
    return h;
}

std::vector<char> read_exact(std::uintptr_t address, std::size_t size) {
    if (!ok_ptr(address) || size < k_min_blob || size > k_max_blob) return {};
    std::vector<char> buf(size);
    if (!luavm::io().read_bytes(address, buf.data(), size)) return {};
    return buf;
}

std::optional<std::string> decode_blob(const std::vector<char>& bytes) {
    if (bytes.size() < k_min_blob) return std::nullopt;
    std::vector<char> data(bytes.begin(), bytes.end());
    std::uint8_t head[4]{};
    for (int i = 0; i < 4; ++i) {
        head[i] = static_cast<std::uint8_t>(data[i]) ^ k_sig[i];
        head[i] = static_cast<std::uint8_t>(head[i] - i * k_mul);
    }
    for (std::size_t i = 0; i < data.size(); ++i) {
        const auto x = static_cast<std::uint8_t>(head[i % 4] + i * k_mul);
        data[i] = static_cast<char>(static_cast<std::uint8_t>(data[i]) ^ x);
    }
    const std::uint32_t hash = read32(head);
    if (xxh32(data.data(), data.size(), k_seed) == hash) {
        const std::uint32_t size = read32(reinterpret_cast<const std::uint8_t*>(data.data() + 4));
        if (size >= k_min_blob && size < (1u << 27)) {
            std::string out(size, '\0');
            const std::size_t got = ZSTD_decompress(out.data(), size, data.data() + 8, data.size() - 8);
            if (!ZSTD_isError(got) && got == size) {
                if (out.size() >= 8 && out[0] == 'R' && out[1] == 'S' && out[2] == 'B' && out[3] == '1') {
                    const std::uint32_t inner = read32(reinterpret_cast<const std::uint8_t*>(out.data() + 4));
                    if (inner >= k_min_blob && inner < (1u << 27)) {
                        std::string next(inner, '\0');
                        const std::size_t got2 = ZSTD_decompress(next.data(), inner, out.data() + 8, out.size() - 8);
                        if (!ZSTD_isError(got2) && got2 == inner) out = std::move(next);
                    }
                }
                const auto ver = static_cast<unsigned char>(out.empty() ? 0 : out[0]);
                if ((ver >= 3 && ver <= 16) || ver == 0) return out;
            }
        }
    }
    if (bytes[0] == 'R' && bytes[1] == 'S' && bytes[2] == 'B' && bytes[3] == '1') {
        const std::uint32_t size = read32(reinterpret_cast<const std::uint8_t*>(bytes.data() + 4));
        if (size >= k_min_blob && size < (1u << 27) && bytes.size() > k_min_blob) {
            std::string out(size, '\0');
            const std::size_t got = ZSTD_decompress(out.data(), size, bytes.data() + 8, bytes.size() - 8);
            if (!ZSTD_isError(got) && got == size) {
                if (out.size() >= 8 && out[0] == 'R' && out[1] == 'S' && out[2] == 'B' && out[3] == '1') {
                    const std::uint32_t inner = read32(reinterpret_cast<const std::uint8_t*>(out.data() + 4));
                    if (inner >= k_min_blob && inner < (1u << 27)) {
                        std::string next(inner, '\0');
                        const std::size_t got2 = ZSTD_decompress(next.data(), inner, out.data() + 8, out.size() - 8);
                        if (!ZSTD_isError(got2) && got2 == inner) out = std::move(next);
                    }
                }
                const auto ver = static_cast<unsigned char>(out.empty() ? 0 : out[0]);
                if ((ver >= 3 && ver <= 16) || ver == 0) return out;
            }
        }
    }
    return std::nullopt;
}

struct Scan {
    std::string found;
};

void try_blob(Scan& s, std::uintptr_t pointer, std::size_t size) {
    if (!s.found.empty() || !ok_ptr(pointer) || size < k_min_blob || size > k_max_blob) return;
    auto decoded = decode_blob(read_exact(pointer, size));
    if (decoded) s.found = std::move(*decoded);
}

void try_pair(Scan& s, std::uintptr_t address) {
    if (!s.found.empty() || !ok_ptr(address)) return;
    std::uintptr_t pointer = 0;
    if (!luavm::io().read(address, pointer) || !ok_ptr(pointer)) return;
    std::uint64_t raw = 0;
    if (!luavm::io().read(address + 0x10, raw)) return;
    const std::size_t size = raw > 0xFFFFFFFFull ? static_cast<std::size_t>(static_cast<std::uint32_t>(raw)) : static_cast<std::size_t>(raw);
    if (size < k_min_blob || size > k_max_blob) return;
    try_blob(s, pointer, size);
}

void scan_pointer(Scan& s, std::uintptr_t value) {
    if (!s.found.empty() || !ok_ptr(value)) return;
    try_pair(s, value + 0x18);
    try_pair(s, value + 0x10);
}

void from_container(Scan& s, std::uintptr_t container) {
    if (!ok_ptr(container) || !s.found.empty()) return;
    try_pair(s, container + 0x10);
    try_pair(s, container);
    std::uintptr_t pointer = 0;
    luavm::io().read(container + 0x10, pointer);
    for (std::uintptr_t size_off : { std::uintptr_t(0x28), std::uintptr_t(0x20) }) {
        if (!s.found.empty()) return;
        std::uint64_t raw = 0;
        if (!luavm::io().read(container + size_off, raw)) continue;
        const std::size_t size = raw > 0xFFFFFFFFull ? static_cast<std::size_t>(static_cast<std::uint32_t>(raw)) : static_cast<std::size_t>(raw);
        try_blob(s, pointer, size);
    }
    constexpr std::size_t words = 0x400 / 8;
    const auto window = read_exact(container, words * 8);
    if (window.size() >= 8) {
        const auto* w = reinterpret_cast<const std::uint64_t*>(window.data());
        const std::size_t n = window.size() / 8;
        for (std::size_t i = 0; i < n && s.found.empty(); ++i) {
            if (ok_ptr(w[i])) try_pair(s, container + i * 8);
        }
        for (std::size_t i = 0; i < n && s.found.empty(); ++i) {
            if (ok_ptr(w[i])) scan_pointer(s, w[i]);
        }
    }
}

std::optional<std::string> decompress_script(std::uintptr_t script, const std::string& cls) {
    Scan s;
    if (!ok_ptr(script)) return std::nullopt;
    const std::uintptr_t primary = cls == "ModuleScript" ? 0x150 : 0x1A8;
    const std::uintptr_t secondary = cls == "ModuleScript" ? 0x138 : 0x190;
    std::uintptr_t box = 0;
    if (luavm::io().read(script + primary, box)) from_container(s, box);
    if (s.found.empty() && luavm::io().read(script + secondary, box)) from_container(s, box);
    for (std::uintptr_t off = 0x100; off < 0x280 && s.found.empty(); off += 8) {
        if (off == primary || off == secondary) continue;
        std::uintptr_t pointer = 0;
        if (!luavm::io().read(script + off, pointer) || !ok_ptr(pointer)) continue;
        try_pair(s, script + off);
        scan_pointer(s, pointer);
        if (s.found.empty()) from_container(s, pointer);
    }
    if (s.found.empty()) return std::nullopt;
    return s.found;
}


struct Http {
    HINTERNET h = nullptr;
    explicit Http(HINTERNET v) : h(v) {}
    ~Http() { if (h) WinHttpCloseHandle(h); }
    Http(const Http&) = delete;
    Http& operator=(const Http&) = delete;
};

std::string b64(const void* data, std::size_t size) {
    static constexpr char table[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    const auto* bytes = static_cast<const unsigned char*>(data);
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    std::size_t i = 0;
    while (i + 2 < size) {
        const unsigned n = (bytes[i] << 16) | (bytes[i + 1] << 8) | bytes[i + 2];
        out.push_back(table[(n >> 18) & 63]);
        out.push_back(table[(n >> 12) & 63]);
        out.push_back(table[(n >> 6) & 63]);
        out.push_back(table[n & 63]);
        i += 3;
    }
    if (i < size) {
        unsigned n = bytes[i] << 16;
        out.push_back(table[(n >> 18) & 63]);
        if (i + 1 < size) {
            n |= bytes[i + 1] << 8;
            out.push_back(table[(n >> 12) & 63]);
            out.push_back(table[(n >> 6) & 63]);
            out.push_back('=');
        } else {
            out.push_back(table[(n >> 12) & 63]);
            out.push_back('=');
            out.push_back('=');
        }
    }
    return out;
}

std::string drop_lines(const std::string& text, int count) {
    std::string out;
    int skipped = 0;
    std::size_t i = 0;
    while (i < text.size()) {
        const std::size_t eol = text.find('\n', i);
        const std::size_t end = eol == std::string::npos ? text.size() : eol + 1;
        if (skipped < count) ++skipped;
        else out.append(text, i, end - i);
        if (eol == std::string::npos) break;
        i = end;
    }
    return out;
}

bool bad_source(const std::string& source) {
    const auto i = source.find_first_not_of(" \t\r\n");
    return i == std::string::npos || source[i] == '{';
}

std::string http_post(const char* endpoint, const void* data, std::size_t size, const wchar_t* content_type) {
    URL_COMPONENTS url{};
    url.dwStructSize = sizeof(url);
    wchar_t host[256]{};
    wchar_t path[1024]{};
    wchar_t extra[1024]{};
    url.lpszHostName = host;
    url.dwHostNameLength = 256;
    url.lpszUrlPath = path;
    url.dwUrlPathLength = 1024;
    url.lpszExtraInfo = extra;
    url.dwExtraInfoLength = 1024;
    const std::wstring wide(endpoint, endpoint + std::strlen(endpoint));
    if (!WinHttpCrackUrl(wide.c_str(), 0, 0, &url)) return {};
    Http session(WinHttpOpen(L"feelings-decompiler/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.h) return {};
    DWORD protocols = WINHTTP_FLAG_SECURE_PROTOCOL_TLS1 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_1 | WINHTTP_FLAG_SECURE_PROTOCOL_TLS1_2;
    WinHttpSetOption(session.h, WINHTTP_OPTION_SECURE_PROTOCOLS, &protocols, sizeof(protocols));
    WinHttpSetTimeouts(session.h, 20000, 20000, 20000, 20000);
    const std::wstring host_name(url.lpszHostName, url.dwHostNameLength);
    Http connection(WinHttpConnect(session.h, host_name.c_str(), url.nPort, 0));
    if (!connection.h) return {};
    std::wstring url_path(url.lpszUrlPath, url.dwUrlPathLength);
    if (url.dwExtraInfoLength) url_path.append(url.lpszExtraInfo, url.dwExtraInfoLength);
    const DWORD flags = url.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    Http request(WinHttpOpenRequest(connection.h, L"POST", url_path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request.h) return {};
    if (!WinHttpSendRequest(request.h, content_type, (DWORD)-1, const_cast<void*>(data), (DWORD)size, (DWORD)size, 0)) return {};
    if (!WinHttpReceiveResponse(request.h, nullptr)) return {};
    DWORD status = 0;
    DWORD status_bytes = sizeof(status);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_bytes, WINHTTP_NO_HEADER_INDEX);
    std::string body;
    DWORD available = 0;
    do {
        if (!WinHttpQueryDataAvailable(request.h, &available) || !available) break;
        std::string chunk(available, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request.h, chunk.data(), available, &read)) break;
        body.append(chunk.data(), read);
    } while (available);
    if (status != 0 && status != 200) return {};
    return body;
}

std::string fetch_source(const std::string& bytecode) {
    const std::string encoded = b64(bytecode.data(), bytecode.size());
    const std::string lunaux = "{\"bytecode\":\"" + encoded + "\"}";
    std::string source = http_post("https://lunaux-decompiler.dev/api/decompile", lunaux.data(), lunaux.size(), L"Content-Type: application/json\r\n");
    if (bad_source(source)) {
        const std::string fall = "{\"script\":\"" + encoded + "\"}";
        source = http_post("https://decompiler.bytefall.dev/decompile", fall.data(), fall.size(), L"Content-Type: application/json\r\n");
        if (!bad_source(source)) source = drop_lines(source, 2);
    }
    return source;
}

void strip_hat(std::string& s) {
    for (;;) {
        std::size_t i = 0;
        while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i;
        if (i + 2 > s.size() || s.compare(i, 2, "--") != 0) {
            if (i) s.erase(0, i);
            break;
        }
        const std::size_t eol = s.find('\n', i);
        const std::string line = s.substr(i, eol == std::string::npos ? std::string::npos : eol - i);
        const bool hat = line.find("decompiled with") != std::string::npos || line.find("chunk:") != std::string::npos || line.find("luau version") != std::string::npos || line.find("Luau version") != std::string::npos || line.find("types version") != std::string::npos || line.find("encoding key") != std::string::npos || line.find("protos:") != std::string::npos || line.find("lunaux") != std::string::npos || line.find("discord.gg") != std::string::npos;
        if (!hat) {
            if (i) s.erase(0, i);
            break;
        }
        s.erase(0, eol == std::string::npos ? s.size() : eol + 1);
    }
}

std::string run(std::uintptr_t script, const std::string& cls) {
    const auto bytecode = decompress_script(script, cls);
    if (!bytecode) {
        if (cls == "Script") return "-- no bytecode on client (Script runs on server)\n";
        return "-- no bytecode\n";
    }
    const std::vector<std::uint8_t> bytes(bytecode->begin(), bytecode->end());
    std::string source = fetch_source(*bytecode);
    if (bad_source(source)) source = LuauLift::Decompile(bytes, cls.c_str());
    if (source.empty()) source = "-- decompile failed\n";
    else strip_hat(source);
    if (source.empty() || source.back() != '\n') source.push_back('\n');
    return source;
}

} // namespace

bool is_script_class(const std::string& cls) {
    return cls == "LocalScript" || cls == "ModuleScript" || cls == "Script";
}

std::string decompile_text(std::uintptr_t addr, const std::string& name, const std::string& cls) {
    std::string src = run(addr, cls);
    auto w = std::make_shared<Win>();
    const std::string label = name.empty() ? cls : name;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        w->title = label + "##dec" + std::to_string(++g_seq);
        w->code = src;
        g_wins.push_back(w);
    }
    return src;
}

void decompile_script(std::uintptr_t addr, const std::string& name, const std::string& cls) {
    auto w = std::make_shared<Win>();
    const std::string label = name.empty() ? cls : name;
    w->title = label + "##dec" + std::to_string(++g_seq);
    w->code = "decompiling...\n";
    {
        std::lock_guard<std::mutex> lock(g_mu);
        g_wins.push_back(w);
    }
    std::thread([w, addr, cls] {
        std::string src = run(addr, cls);
        std::lock_guard<std::mutex> lock(g_mu);
        w->code = std::move(src);
    }).detach();
}

void draw_decomp_windows() {
    std::vector<std::shared_ptr<Win>> list;
    {
        std::lock_guard<std::mutex> lock(g_mu);
        std::vector<std::shared_ptr<Win>> live;
        for (auto& w : g_wins) if (w->open) live.push_back(w);
        g_wins.swap(live);
        list = g_wins;
    }
    for (int i = 0; i < (int)list.size(); ++i) {
        auto& w = list[i];
        const float shift = (float)((i % 8) * 24);
        ImGui::SetNextWindowPos(ImVec2(80.f + shift, 80.f + shift), ImGuiCond_FirstUseEver);
        ImGui::SetNextWindowSize(ImVec2(640.f, 260.f), ImGuiCond_FirstUseEver);
        if (!ImGui::Begin(w->title.c_str(), &w->open)) {
            ImGui::End();
            continue;
        }
        std::string text;
        {
            std::lock_guard<std::mutex> lock(g_mu);
            text = w->code;
        }
        if (ImGui::Button("copy")) ImGui::SetClipboardText(text.c_str());
        const ImVec2 avail = ImGui::GetContentRegionAvail();
        ImGui::BeginChild("##src", avail, true, ImGuiWindowFlags_HorizontalScrollbar);
        ImGui::TextUnformatted(text.c_str());
        ImGui::EndChild();
        ImGui::End();
    }
}

}
