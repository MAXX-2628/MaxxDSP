#pragma once

#include <filesystem>
#include <fstream>
#include <string>
#include <system_error>

namespace maxxdsp::tools {

// What to remember as "the user's own default device" when the router starts. If Windows already points at
// the virtual device and an earlier run left the real id behind, that earlier run died before restoring it. If
// nothing was left behind (Windows itself made a freshly installed virtual device the default), fall back to a
// physical device (fallbackId) rather than remembering the virtual one, so closing the router never strands the PC
// on a silent device.
inline std::wstring chooseOriginalDefault(const std::wstring& currentDefaultId, const std::wstring& ingestId,
                                          const std::wstring& savedId, const std::wstring& fallbackId = L"") {
    if (ingestId.empty() || currentDefaultId != ingestId) return currentDefaultId;
    if (!savedId.empty()) return savedId;
    return fallbackId.empty() ? currentDefaultId : fallbackId;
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

// Puts the remembered default back through setFn(id) -> bool. The saved file is cleared only when Windows
// accepted the change, so a refused restore (device unplugged, say) can be retried by the next run.
// Nothing to restore counts as success.
template <typename SetFn>
bool restoreOriginalDefault(const std::filesystem::path& file, const std::wstring& id, SetFn setFn) {
    if (id.empty()) return true;
    if (!setFn(id)) return false;
    clearOriginalDefault(file);
    return true;
}

} // namespace maxxdsp::tools
