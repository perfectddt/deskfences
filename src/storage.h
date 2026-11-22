#pragma once

#include <windows.h>

#include <filesystem>
#include <fstream>

namespace storage {
template<class Writer>
bool WriteAtomically(const std::filesystem::path& file, Writer write) {
    if (file.empty()) return false;
    std::error_code error;
    const auto directory = file.parent_path();
    if (!directory.empty()) std::filesystem::create_directories(directory, error);
    if (error) return false;

    auto temporary = file;
    temporary += L"." + std::to_wstring(GetCurrentProcessId()) + L".tmp";
    std::ofstream output(temporary, std::ios::binary | std::ios::trunc);
    if (output) write(output);
    output.close();
    if (output && MoveFileExW(temporary.c_str(), file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        return true;
    }
    std::filesystem::remove(temporary, error);
    return false;
}
}
