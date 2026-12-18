#pragma once

#include <windows.h>
#include <cstddef>
#include <cstdint>
#include <string>

namespace cheat::memory {
class ProcessReader final {
public:
    ~ProcessReader() { detach(); }
    bool attach(const wchar_t* process_name);
    void detach();
    [[nodiscard]] bool attached() const { return process_ != nullptr; }
    [[nodiscard]] std::uintptr_t module_base(const wchar_t* module_name) const;
    [[nodiscard]] unsigned long process_id() const { return process_id_; }
    bool read_bytes(std::uintptr_t address, void* output, std::size_t size) const;
    bool write_bytes(std::uintptr_t address, const void* data, std::size_t size) const;
    bool read_string(std::uintptr_t address, std::string& output, std::size_t max_length = 256) const;
    [[nodiscard]] HANDLE handle() const { return process_; }

    template <typename T>
    bool read(std::uintptr_t address, T& output) const {
        if (!process_ || !address) return false;
        SIZE_T bytes = 0;
        return ReadProcessMemory(process_, reinterpret_cast<const void*>(address), &output, sizeof(T), &bytes) != 0 && bytes == sizeof(T);
    }

private:
    HANDLE process_ = nullptr;
    unsigned long process_id_ = 0;
};
} // namespace cheat::memory
