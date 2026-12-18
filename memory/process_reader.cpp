#include "process_reader.h"

#include <tlhelp32.h>
#include <algorithm>
#include <vector>

namespace cheat::memory {
bool ProcessReader::attach(const wchar_t* process_name) {
    detach();
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    PROCESSENTRY32W entry{sizeof(entry)};
    bool found = false;
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szExeFile, process_name) == 0) {
                process_ = OpenProcess(PROCESS_QUERY_INFORMATION | PROCESS_SET_INFORMATION | PROCESS_VM_READ | PROCESS_VM_WRITE | PROCESS_VM_OPERATION, FALSE, entry.th32ProcessID);
                process_id_ = process_ ? entry.th32ProcessID : 0;
                found = process_ != nullptr;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
}
void ProcessReader::detach() {
    if (process_) CloseHandle(process_);
    process_ = nullptr;
    process_id_ = 0;
}

std::uintptr_t ProcessReader::module_base(const wchar_t* module_name) const {
    if (!process_id_) return 0;
    const auto snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPMODULE | TH32CS_SNAPMODULE32, process_id_);
    if (snapshot == INVALID_HANDLE_VALUE) return 0;
    MODULEENTRY32W entry{sizeof(entry)};
    std::uintptr_t result = 0;
    if (Module32FirstW(snapshot, &entry)) {
        do {
            if (_wcsicmp(entry.szModule, module_name) == 0) {
                result = reinterpret_cast<std::uintptr_t>(entry.modBaseAddr);
                break;
            }
        } while (Module32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return result;
}

bool ProcessReader::read_bytes(std::uintptr_t address, void* output, std::size_t size) const {
    if (!process_ || !address || !output || !size) return false;
    SIZE_T bytes = 0;
    return ReadProcessMemory(process_, reinterpret_cast<const void*>(address), output, size, &bytes) != 0 && bytes == size;
}

bool ProcessReader::write_bytes(std::uintptr_t address, const void* data, std::size_t size) const {
    if (!process_ || !address || !data || !size) return false;
    SIZE_T bytes = 0;
    return WriteProcessMemory(process_, reinterpret_cast<void*>(address), data, size, &bytes) != 0 && bytes == size;
}

bool ProcessReader::read_string(std::uintptr_t address, std::string& output, std::size_t max_length) const {
    output.clear();
    if (!max_length) return false;
    std::vector<char> buffer(max_length, '\0');
    if (!read_bytes(address, buffer.data(), buffer.size())) return false;
    output.assign(buffer.data(), strnlen_s(buffer.data(), buffer.size()));
    return true;
}
} // namespace cheat::memory
