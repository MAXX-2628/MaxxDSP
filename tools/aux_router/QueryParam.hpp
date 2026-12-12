#pragma once

#include <string>

namespace maxxdsp::tools {

// Value of `key` in an "a=1&b=2" string, or "" if absent/empty. The key must start the string or
// follow '&': a plain substring search made "eqPreset=" count as "reset=" and trigger a full reset.
inline std::string queryParam(const std::string& full, const std::string& key) {
    const std::string needle = key + "=";
    for (size_t p = full.find(needle); p != std::string::npos; p = full.find(needle, p + 1)) {
        if (p != 0 && full[p - 1] != '&') continue;
        const size_t start = p + needle.size();
        const size_t end = full.find('&', start);
        return full.substr(start, (end == std::string::npos ? full.size() : end) - start);
    }
    return "";
}

} // namespace maxxdsp::tools
