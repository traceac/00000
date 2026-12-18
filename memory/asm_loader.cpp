#include "asm_loader.h"

#include <cstdlib>
#include <cstring>
#include <sstream>

namespace cheat::memory {
namespace {
struct Mark {
    std::size_t at;
    std::string name;
    std::size_t n = 8;
};

bool hex_byte(const std::string& s, unsigned& out) {
    char* end = nullptr;
    const unsigned long v = std::strtoul(s.c_str(), &end, 16);
    if (end == s.c_str() || *end || v > 0xFFul) return false;
    out = (unsigned)v;
    return true;
}
} // namespace

std::vector<std::uint8_t> load_asm(const char* text, const std::vector<std::pair<std::string, std::uint64_t>>& holes) {
    if (!text || !text[0]) return {};
    std::istringstream in(text);

    struct Jump { const char* op; unsigned char b[2]; std::size_t n; };
    static const Jump jumps[] = {
        { "je", { 0x0F, 0x84 }, 2 }, { "jbe", { 0x0F, 0x86 }, 2 }, { "jne", { 0x0F, 0x85 }, 2 },
        { "jb", { 0x0F, 0x82 }, 2 }, { "jmp", { 0xE9, 0 }, 1 },
    };

    std::vector<std::uint8_t> c;
    std::vector<Mark> hole_at;
    std::vector<Mark> rel_at;
    std::vector<Mark> labels;
    std::string line;
    while (std::getline(in, line)) {
        std::istringstream words(line);
        std::vector<std::string> tok;
        for (std::string w; words >> w;) tok.push_back(w);
        if (tok.empty() || tok[0][0] == ';') continue;
        if (tok[0].back() == ':') {
            tok[0].pop_back();
            labels.push_back({ c.size(), tok[0] });
            continue;
        }
        if (tok[0] == "db") {
            for (std::size_t i = 1; i < tok.size(); ++i) {
                unsigned b = 0;
                if (!hex_byte(tok[i], b)) return {};
                c.push_back((std::uint8_t)b);
            }
            continue;
        }
        if ((tok[0] == "imm64" || tok[0] == "imm32") && tok.size() == 2) {
            const std::size_t n = tok[0] == "imm64" ? 8 : 4;
            hole_at.push_back({ c.size(), tok[1], n });
            c.insert(c.end(), n, 0);
            continue;
        }
        const Jump* j = nullptr;
        for (const Jump& e : jumps)
            if (tok.size() == 2 && tok[0] == e.op) j = &e;
        if (!j) return {};
        c.insert(c.end(), j->b, j->b + j->n);
        rel_at.push_back({ c.size(), tok[1] });
        c.insert(c.end(), 4, 0);
    }

    for (const Mark& r : rel_at) {
        std::size_t to = (std::size_t)-1;
        for (const Mark& l : labels)
            if (l.name == r.name) to = l.at;
        if (to == (std::size_t)-1) return {};
        const std::int32_t v = (std::int32_t)((std::ptrdiff_t)to - (std::ptrdiff_t)(r.at + 4));
        std::memcpy(c.data() + r.at, &v, 4);
    }
    for (const Mark& h : hole_at) {
        bool found = false;
        for (const auto& v : holes) {
            if (v.first != h.name) continue;
            std::memcpy(c.data() + h.at, &v.second, h.n);
            found = true;
        }
        if (!found) return {};
    }
    return c;
}
} // namespace cheat::memory
