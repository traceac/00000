#include "call_many.h"
#include "../call_gate.h"
#include "../../core/link.h"

#include <cstring>
#include <mutex>

namespace cheat::luavm::gate {
bool call_many(const std::vector<Cmd>& cmds) {
    constexpr std::size_t k_row = 40;
    constexpr std::size_t k_rows = 200;
    constexpr std::size_t k_head = 0x2000;
    constexpr std::size_t k_block = 0x10000;
    static std::mutex mu;
    static std::uintptr_t block = 0;
    std::lock_guard<std::mutex> lock(mu);
    if (!ready()) return false;
    if (!block) block = arena(k_block);
    std::uintptr_t thunk = 0;
    if (!block || !io().read(scratch() - k_batch_back, thunk) || !plausible(thunk)) return false;
    std::size_t at = 0;
    while (at < cmds.size()) {
        std::vector<std::uint8_t> head(k_head);
        std::vector<std::uint8_t> data;
        std::size_t n = 0;
        while (n < k_rows && at + n < cmds.size()) {
            const Cmd& c = cmds[at + n];
            if (n && data.size() + c.text.size() + 0x80 > k_block - k_head) break;
            const std::uint64_t buf = block + k_head + data.size();
            if (c.is_text) {
                std::uint8_t obj[0x20]{};
                const std::uint64_t len = c.text.size();
                std::uint64_t cap = 15;
                if (len < 16) {
                    std::memcpy(obj, c.text.data(), c.text.size());
                } else {
                    const std::uint64_t ptr = buf + sizeof(obj);
                    std::memcpy(obj, &ptr, 8);
                    cap = len;
                }
                std::memcpy(obj + 0x10, &len, 8);
                std::memcpy(obj + 0x18, &cap, 8);
                data.insert(data.end(), obj, obj + sizeof(obj));
                if (len >= 16) data.insert(data.end(), c.text.c_str(), c.text.c_str() + len + 1);
            } else {
                data.insert(data.end(), c.raw, c.raw + c.size);
            }
            data.resize((data.size() + 15) & ~std::size_t(15));
            const std::uint64_t row[5] = { c.fn, c.a0, c.a1, buf, 0 };
            std::memcpy(head.data() + n * k_row, row, k_row);
            ++n;
        }
        std::vector<std::uint8_t> pkg(head);
        pkg.insert(pkg.end(), data.begin(), data.end());
        std::uint64_t ret = 0;
        if (!io().write_bytes(block, pkg.data(), pkg.size())) return false;
        if (!call(thunk, block, n, 0, 0, &ret)) return false;
        at += n;
    }
    return true;
}
} // namespace cheat::luavm::gate
