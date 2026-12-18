#include "link.h"
#include "../../offsets/offsets.h"

#include <windows.h>
#include <cstring>

namespace cheat::luavm {
namespace {
memory::ProcessReader g_io;
std::uintptr_t g_base = 0;
std::size_t g_size = 0;
}

memory::ProcessReader& io() { return g_io; }

bool open() {
    if (g_base) return true;
    if (!g_io.attached() && !g_io.attach(L"RobloxPlayerBeta.exe")) return false;
    g_base = g_io.module_base(L"RobloxPlayerBeta.exe");
    if (!g_base) return false;
    unsigned char hdr[0x1000]{};
    if (!g_io.read_bytes(g_base, hdr, sizeof(hdr))) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(hdr);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(hdr + dos->e_lfanew);
    g_size = nt->OptionalHeader.SizeOfImage;
    return true;
}

std::uintptr_t module() { return g_base; }

std::size_t module_size() { return g_size; }

bool plausible(std::uintptr_t address) { return address >= 0x10000 && address < 0x00007FFFFFFFFFFF; }

std::uintptr_t datamodel() {
    std::uintptr_t front = 0;
    std::uintptr_t dm = 0;
    if (!g_base || !g_io.read(g_base + Offsets::FakeDataModel::Pointer, front) || !plausible(front)) return 0;
    if (!g_io.read(front + Offsets::FakeDataModel::RealDataModel, dm) || !plausible(dm)) return 0;
    return dm;
}

bool read_string(std::uintptr_t object, std::string& out) {
    out.clear();
    if (!plausible(object)) return false;
    std::uint64_t length = 0;
    std::uint64_t capacity = 0;
    if (!g_io.read(object + 0x10, length) || !g_io.read(object + 0x18, capacity)) return false;
    if (length > 2048) return false;
    if (length == 0) return true;
    std::uintptr_t text = object;
    if (capacity >= 16 || length >= 16) {
        if (!g_io.read(object, text) || !plausible(text)) return false;
    }
    out.resize((std::size_t)length);
    if (!g_io.read_bytes(text, out.data(), (std::size_t)length)) {
        out.clear();
        return false;
    }
    return true;
}

bool section(const char* name, std::uintptr_t& va, std::size_t& size) {
    unsigned char hdr[0x1000]{};
    if (!g_base || !g_io.read_bytes(g_base, hdr, sizeof(hdr))) return false;
    const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(hdr);
    const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(hdr + dos->e_lfanew);
    const IMAGE_SECTION_HEADER* sec = IMAGE_FIRST_SECTION(nt);
    for (unsigned i = 0; i < nt->FileHeader.NumberOfSections; ++i) {
        if (std::strncmp(reinterpret_cast<const char*>(sec[i].Name), name, 8) != 0) continue;
        va = g_base + sec[i].VirtualAddress;
        size = sec[i].Misc.VirtualSize;
        return true;
    }
    return false;
}
} // namespace cheat::luavm
