#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cwctype>
#include <string>
#include <vector>

namespace maxxdsp::tools {

inline constexpr const wchar_t* kDriverDeviceName = L"MaxxDSP Audio Device";

namespace detail {
inline std::wstring lower(std::wstring s) {
    for (auto& c : s) c = static_cast<wchar_t>(std::towlower(c));
    return s;
}
} // namespace detail

inline bool isDriverName(const std::wstring& friendlyName) {
    return detail::lower(friendlyName).find(detail::lower(kDriverDeviceName)) != std::wstring::npos;
}

// The render device the router captures from: our driver wins wherever it sits in the list, then the
// "Steam Streaming Speakers" virtual device, else SIZE_MAX (the router then captures the Windows default).
inline size_t findIngestIndex(const std::vector<std::wstring>& friendlyNames) {
    size_t steam = SIZE_MAX;
    for (size_t i = 0; i < friendlyNames.size(); ++i) {
        if (isDriverName(friendlyNames[i])) return i;
        if (steam == SIZE_MAX && friendlyNames[i].find(L"Steam Streaming Speakers") != std::wstring::npos) steam = i;
    }
    return steam;
}

// Without a dedicated ingest device the router captures the Windows default device. If either output is that same
// device it plays back what it just captured: a feedback loop that builds into a low-frequency rumble.
inline bool wouldFeedBack(bool haveDedicatedIngest, const std::wstring& capturedDefaultId,
                          const std::wstring& aux1Id, const std::wstring& aux2Id) {
    if (haveDedicatedIngest || capturedDefaultId.empty()) return false;
    return aux1Id == capturedDefaultId || aux2Id == capturedDefaultId;
}

// A selectable output: not the ingest (virtual) device and not Steam's virtual microphone.
inline bool isPhysicalOutput(const std::wstring& id, const std::wstring& name, const std::wstring& ingestId) {
    return id != ingestId && name.find(L"Steam Streaming Microphone") == std::wstring::npos;
}

// The device list after a hot-plug: the fresh enumeration, plus any device in `inUseIds` that has since vanished
// (an output that is running must stay addressable). `D` has a wstring member `id`.
template <class D>
std::vector<D> mergeDevices(const std::vector<D>& fresh, const std::vector<D>& old, const std::vector<std::wstring>& inUseIds) {
    std::vector<D> out = fresh;
    for (const auto& id : inUseIds) {
        if (id.empty()) continue;
        const auto same = [&](const D& d) { return d.id == id; };
        if (std::any_of(out.begin(), out.end(), same)) continue;
        const auto it = std::find_if(old.begin(), old.end(), same);
        if (it != old.end()) out.push_back(*it);
    }
    return out;
}

} // namespace maxxdsp::tools
