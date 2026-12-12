#pragma once

#include <cmath>
#include <cstdlib>
#include <string>
#include <string_view>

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

// Controls whose value the handler reads as a number. Everything else (toggles, eqPreset, reset)
// is only tested for presence.
inline bool isNumericControl(std::string_view key) {
    static constexpr std::string_view keys[] = {
        "antiRumbleFreq", "aux1BassDb", "aux1GainDb", "aux1TrebleDb", "bassBoostDb", "compAttack",
        "compMakeup", "compRatio", "compRelease", "compThreshold", "convolverProfile", "convolverWetDry",
        "crossoverFreq", "dynamicBassFreq", "dynamicBassIntensity", "masterGainDb", "routingMode",
        "wooferEqFreq", "wooferEqGain", "wooferEqQ", "wooferGainDb", "wooferKneeQ", "wooferProfile",
        "wooferSlope"};
    for (auto k : keys) if (k == key) return true;
    return key.size() == 7 && key.substr(0, 6) == "eqBand" && key[6] >= '0' && key[6] <= '9';
}

// True when every numeric control in the request is empty ("not sent") or a complete, finite number.
// Checked before anything is applied, so a bad value rejects the whole request: no half-applied
// changes, and no nan/inf (std::stof accepts them, and one NaN permanently poisons a filter).
inline bool controlRequestIsValid(const std::string& query) {
    size_t pos = 0;
    while (pos <= query.size()) {
        size_t amp = query.find('&', pos);
        if (amp == std::string::npos) amp = query.size();
        const std::string pair = query.substr(pos, amp - pos);
        const size_t eq = pair.find('=');
        if (eq != std::string::npos && isNumericControl(std::string_view(pair).substr(0, eq))) {
            const std::string value = pair.substr(eq + 1);
            if (!value.empty()) {
                char* end = nullptr;
                const double v = std::strtod(value.c_str(), &end);
                if (end != value.c_str() + value.size() || !std::isfinite(v)) return false;
            }
        }
        pos = amp + 1;
    }
    return true;
}

} // namespace maxxdsp::tools
