#include "reflect.h"
#include "../core/link.h"
#include "../../offsets/offsets.h"

#include <cstring>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace cheat::luavm::reflect {
namespace {
std::mutex g_mtx;
std::vector<std::uint8_t> g_data;
std::uintptr_t g_data_va = 0;
std::uintptr_t g_rdata_lo = 0;
std::uintptr_t g_rdata_hi = 0;
std::unordered_map<std::uintptr_t, std::unordered_map<std::string, Member>> g_index;
std::unordered_map<std::uintptr_t, std::string> g_types;

std::uint64_t at(const std::vector<std::uint8_t>& b, std::size_t off) {
    std::uint64_t v = 0;
    std::memcpy(&v, b.data() + off, 8);
    return v;
}

void read_all(std::uintptr_t from, std::vector<std::uint8_t>& out) {
    constexpr std::size_t step = 0x10000;
    for (std::size_t o = 0; o < out.size(); o += step) {
        const std::size_t n = out.size() - o < step ? out.size() - o : step;
        if (!io().read_bytes(from + o, out.data() + o, n)) std::memset(out.data() + o, 0, n);
    }
}

bool in_image(std::uintptr_t p) { return p >= module() && p < module() + module_size(); }

bool load() {
    if (!g_data.empty()) return true;
    std::size_t data_size = 0;
    std::size_t rdata_size = 0;
    if (!section(".data", g_data_va, data_size) || !section(".rdata", g_rdata_lo, rdata_size)) return false;
    g_rdata_hi = g_rdata_lo + rdata_size;
    g_data.resize(data_size);
    read_all(g_data_va, g_data);
    return true;
}

const std::string& type_of(std::uintptr_t vt) {
    auto it = g_types.find(vt);
    if (it != g_types.end()) return it->second;
    std::string& s = g_types[vt];
    std::uintptr_t col = 0;
    std::uint32_t td = 0;
    char text[320]{};
    if (io().read(vt - 8, col) && plausible(col) && io().read(col + 0xC, td) && io().read_bytes(module() + td + 0x10, text, sizeof(text) - 1)) s = text;
    return s;
}

const std::unordered_map<std::string, Member>& index(std::uintptr_t cd) {
    auto it = g_index.find(cd);
    if (it != g_index.end()) return it->second;
    auto& map = g_index[cd];
    for (std::size_t i = 0; i + 0x38 <= g_data.size(); i += 8) {
        if ((std::uintptr_t)at(g_data, i + Offsets::Reflection::DescOwner) != cd) continue;
        const std::uintptr_t vt = (std::uintptr_t)at(g_data, i);
        if (vt < g_rdata_lo || vt >= g_rdata_hi) continue;
        const std::uintptr_t label = (std::uintptr_t)at(g_data, i + Offsets::Reflection::DescName);
        std::string name;
        if (!plausible(label) || in_image(label) || !read_string(label, name) || name.empty()) continue;
        Member m;
        m.desc = g_data_va + i;
        m.type = type_of(vt);
        map.emplace(name, std::move(m));
    }
    return map;
}
} // namespace

std::uintptr_t creator(const std::string& class_name) {
    const std::uintptr_t table = module() + Offsets::Reflection::CreatorTable;
    std::uintptr_t start = 0;
    std::uintptr_t end = 0;
    if (!io().read(table + Offsets::Reflection::TableStart, start) || !io().read(table + Offsets::Reflection::TableEnd, end)) return 0;
    if (!plausible(start) || end <= start || end - start > 0x400000) return 0;
    std::vector<std::uint8_t> entries((std::size_t)(end - start));
    if (!io().read_bytes(start, entries.data(), entries.size())) return 0;
    for (std::size_t i = 0; i + Offsets::Reflection::TableStride <= entries.size(); i += Offsets::Reflection::TableStride) {
        const std::uintptr_t key = (std::uintptr_t)at(entries, i);
        std::string name;
        if (!plausible(key) || !read_string(key, name) || name != class_name) continue;
        return (std::uintptr_t)at(entries, i + Offsets::Reflection::EntryValue);
    }
    return 0;
}

void bound_slots(const char* const* names, int count, std::uintptr_t* slots) {
    for (int n = 0; n < count; ++n) slots[n] = 0;
    std::lock_guard<std::mutex> lock(g_mtx);
    if (!load()) return;
    std::uintptr_t text_va = 0;
    std::size_t text_size = 0;
    if (!section(".text", text_va, text_size)) return;
    std::unordered_map<std::uintptr_t, int> same;
    for (std::size_t i = 0; i + Offsets::Reflection::BoundFn + 8 <= g_data.size(); i += 8) {
        const std::uintptr_t vt = (std::uintptr_t)at(g_data, i);
        if (vt < g_rdata_lo || vt >= g_rdata_hi) continue;
        const std::uintptr_t fn = (std::uintptr_t)at(g_data, i + Offsets::Reflection::BoundFn);
        const std::uintptr_t label = (std::uintptr_t)at(g_data, i + 8);
        if (!plausible(label) || in_image(label)) continue;
        auto it = same.find(label);
        if (it == same.end()) {
            std::string text;
            int hit = -1;
            if (read_string(label, text))
                for (int n = 0; n < count; ++n)
                    if (text == names[n]) { hit = n; break; }
            it = same.emplace(label, hit).first;
        }
        if (it->second < 0 || slots[it->second]) continue;
        const bool code = fn >= text_va && fn < text_va + text_size;
        if (!code) {
            std::uint8_t sig[2]{};
            if (!plausible(fn) || !io().read_bytes(fn, sig, 2) || sig[0] != 0x49 || sig[1] != 0xBA) continue;
        }
        slots[it->second] = g_data_va + i + Offsets::Reflection::BoundFn;
    }
}

std::uintptr_t bound_slot(const char* name) {
    std::uintptr_t slot = 0;
    bound_slots(&name, 1, &slot);
    return slot;
}

void bound_slots_all(const char* name, std::vector<std::uintptr_t>& out) {
    out.clear();
    std::lock_guard<std::mutex> lock(g_mtx);
    if (!load() || !name) return;
    std::uintptr_t text_va = 0;
    std::size_t text_size = 0;
    if (!section(".text", text_va, text_size)) return;
    for (std::size_t i = 0; i + Offsets::Reflection::BoundFn + 8 <= g_data.size(); i += 8) {
        const std::uintptr_t vt = (std::uintptr_t)at(g_data, i);
        if (vt < g_rdata_lo || vt >= g_rdata_hi) continue;
        const std::uintptr_t fn = (std::uintptr_t)at(g_data, i + Offsets::Reflection::BoundFn);
        const std::uintptr_t label = (std::uintptr_t)at(g_data, i + 8);
        if (!plausible(label) || in_image(label)) continue;
        std::string text;
        if (!read_string(label, text) || text != name) continue;
        const bool code = fn >= text_va && fn < text_va + text_size;
        if (!code) {
            std::uint8_t sig[2]{};
            if (!plausible(fn) || !io().read_bytes(fn, sig, 2) || sig[0] != 0x49 || sig[1] != 0xBA) continue;
        }
        out.push_back(g_data_va + i + Offsets::Reflection::BoundFn);
    }
}

bool member(std::uint64_t inst, const std::string& name, Member& out) {
    std::lock_guard<std::mutex> lock(g_mtx);
    if (!load()) return false;
    std::uintptr_t cd = 0;
    io().read(inst + Offsets::Instance::ClassDescriptor, cd);
    for (int i = 0; i < 24 && cd >= g_data_va && cd < g_data_va + g_data.size(); ++i) {
        const auto& map = index(cd);
        const auto it = map.find(name);
        if (it != map.end()) {
            out = it->second;
            return true;
        }
        std::uintptr_t base = 0;
        if (!io().read(cd + Offsets::Reflection::ClassBase, base)) break;
        cd = base;
    }
    return false;
}

std::uintptr_t accessor(const Member& m) {
    // Styled GUI properties keep a StyleGetSetImpl next to the real GetSetImpl. Its vtable has a different slot order, calling it as a plain accessor crashes the client.
    for (const std::uintptr_t off : { Offsets::Reflection::PropAccessorAlt, Offsets::Reflection::PropAccessor }) {
        std::uintptr_t p = 0;
        std::uintptr_t vt = 0;
        if (!io().read(m.desc + off, p) || !plausible(p) || in_image(p) || !io().read(p, vt)) continue;
        std::lock_guard<std::mutex> lock(g_mtx);
        if (type_of(vt).find("Style") == std::string::npos) return p;
    }
    return 0;
}

bool writable(std::uintptr_t acc) {
    std::uintptr_t vt = 0;
    if (!io().read(acc, vt) || !plausible(vt)) return false;
    std::lock_guard<std::mutex> lock(g_mtx);
    return type_of(vt).find("GetSetImpl") != std::string::npos;
}

bool unwrap(std::uintptr_t& fn) {
    if (in_image(fn)) return true;
    std::uint8_t code[0x80]{};
    if (!io().read_bytes(fn, code, sizeof(code))) return false;
    for (std::size_t i = 0; i + 12 <= sizeof(code); ++i) {
        if (code[i] != 0x48 || code[i + 1] != 0xB8 || code[i + 10] != 0xFF || code[i + 11] != 0xD0) continue;
        std::uintptr_t orig = 0;
        std::memcpy(&orig, code + i + 2, 8);
        if (!in_image(orig)) continue;
        fn = orig;
        return true;
    }
    return false;
}

bool method(std::uint64_t inst, const std::string& name, std::uintptr_t& fn, std::uintptr_t& self, std::string& type) {
    Member m;
    if (!member(inst, name, m) || m.type.find("BoundFuncDesc") == std::string::npos) return false;
    std::int32_t adjust[2]{};
    if (!io().read(m.desc + Offsets::Reflection::BoundFn, fn) || !unwrap(fn)) return false;
    io().read_bytes(m.desc + Offsets::Reflection::FuncAdjust, adjust, sizeof(adjust));
    self = (std::uintptr_t)((std::int64_t)inst + (adjust[1] == 0 ? adjust[0] : 0));
    type = m.type;
    return true;
}
} // namespace cheat::luavm::reflect
