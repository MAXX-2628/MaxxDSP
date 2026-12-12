#pragma once

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace maxxdsp::tools {

// What to remember as "the user's own default device" when the router starts. If Windows already points at
// the virtual device and an earlier run left the real id behind, that earlier run died before restoring it.
inline std::wstring chooseOriginalDefault(const std::wstring& currentDefaultId, const std::wstring& ingestId,
                                          const std::wstring& savedId) {
    if (!savedId.empty() && !ingestId.empty() && currentDefaultId == ingestId) return savedId;
    return currentDefaultId;
}

// The id is stored as UTF-8 in a one-line file (endpoint ids are ASCII-safe, so the narrowing is lossless).
inline void saveOriginalDefault(const std::filesystem::path& file, const std::wstring& id) {
    std::error_code ec;
    std::filesystem::create_directories(file.parent_path(), ec);
    std::ofstream out(file, std::ios::binary | std::ios::trunc);
    std::string narrow;
    for (wchar_t c : id) narrow.push_back(static_cast<char>(c));
    out << narrow;
}

inline std::wstring loadOriginalDefault(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    if (!in) return {};
    std::string line;
    std::getline(in, line);
    while (!line.empty() && (line.back() == '\r' || line.back() == '\n' || line.back() == ' ')) line.pop_back();
    std::wstring wide;
    for (char c : line) wide.push_back(static_cast<wchar_t>(static_cast<unsigned char>(c)));
    return wide;
}

inline void clearOriginalDefault(const std::filesystem::path& file) {
    std::error_code ec;
    std::filesystem::remove(file, ec);
}

} // namespace maxxdsp::tools
