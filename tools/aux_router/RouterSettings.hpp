#pragma once

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <system_error>

namespace maxxdsp::tools {

// Every user-adjustable value of the AUX router, persisted as flat JSON. Mutes, the test
// tone and device choice are deliberately not stored. Values are not clamped here: the
// router's setters clamp. Defaults equal the web UI's initial values / the design spec.
struct RouterSettings {
    float aux1GainDb = 0.0f, aux1BassDb = 0.0f, aux1TrebleDb = 0.0f;
    float aux2GainDb = 6.0f, masterGainDb = 0.0f;
    float bassBoostDb = 0.0f, bassBoostFreq = 60.0f;
    bool phaseInvert = false;
    int routingMode = 0;
    bool satHpBypass = true;
    int wooferSlopeOrder = 4;
    float wooferKneeQ = 0.7071f;
    int wooferCurveProfile = 1;
    float wooferEqGainDb = 6.0f, wooferEqFreq = 75.0f, wooferEqQ = 0.7071f;
    bool antiRumbleActive = true;
    float antiRumbleFreq = 30.0f, crossoverFreq = 100.0f;
    // Delay of each output in ms; -1 = never set (the router then picks a starting value once).
    float aux1DelayMs = -1.0f, aux2DelayMs = -1.0f;

    bool eqEnabled = true;
    std::array<float, 10> eqBands{};
    bool dynamicBassEnabled = true;
    float dynamicBassFreq = 75.0f, dynamicBassIntensity = 0.45f;
    bool compEnabled = true;
    float compThreshold = -16.0f, compRatio = 3.0f, compAttack = 12.0f, compRelease = 140.0f, compMakeup = 2.5f;
    bool convolverEnabled = false;
    int convolverProfile = 0;
    float convolverWetDry = 0.20f;

    // Windows endpoint IDs of the chosen outputs ("" = none saved: use the automatic choice).
    std::string aux1DeviceId, aux2DeviceId;

    [[nodiscard]] std::string toJson() const {
        std::string j = "{\n";
        for (const auto& f : floats()) j += "  \"" + std::string(f.key) + "\": " + num(this->*f.ptr) + ",\n";
        for (const auto& f : ints()) j += "  \"" + std::string(f.key) + "\": " + std::to_string(this->*f.ptr) + ",\n";
        for (const auto& f : bools()) j += "  \"" + std::string(f.key) + "\": " + (this->*f.ptr ? "true" : "false") + ",\n";
        j += "  \"aux1DeviceId\": " + quote(aux1DeviceId) + ",\n";
        j += "  \"aux2DeviceId\": " + quote(aux2DeviceId) + ",\n";
        j += "  \"eqBands\": [";
        for (size_t i = 0; i < eqBands.size(); ++i) j += (i ? ", " : "") + num(eqBands[i]);
        j += "]\n}\n";
        return j;
    }

    // False only when the text has no '{'. Otherwise applies every field it can read and
    // leaves the rest as they were (callers pass a default-constructed object).
    static bool fromJson(const std::string& json, RouterSettings& out) {
        if (json.find('{') == std::string::npos) return false;
        double v = 0.0;
        for (const auto& f : floats()) if (findNumber(json, f.key, v)) out.*f.ptr = static_cast<float>(v);
        for (const auto& f : ints()) if (findNumber(json, f.key, v)) out.*f.ptr = static_cast<int>(v);
        for (const auto& f : bools()) findBool(json, f.key, out.*f.ptr);
        findString(json, "aux1DeviceId", out.aux1DeviceId);
        findString(json, "aux2DeviceId", out.aux2DeviceId);
        parseBands(json, out.eqBands);
        return true;
    }

    [[nodiscard]] static std::filesystem::path defaultPath() {
        std::string base;
#ifdef _WIN32
        char* env = nullptr;
        size_t len = 0;
        if (_dupenv_s(&env, &len, "APPDATA") == 0 && env) { base = env; std::free(env); }
#else
        if (const char* env = std::getenv("APPDATA")) base = env;
#endif
        if (base.empty()) return std::filesystem::path("aux_router.json");
        return std::filesystem::path(base) / "MaxxDSP" / "aux_router.json";
    }

    [[nodiscard]] bool save(const std::filesystem::path& path) const {
        std::error_code ec;
        if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
        const std::filesystem::path tmp = path.string() + ".tmp";
        {
            std::ofstream f(tmp, std::ios::binary | std::ios::trunc);
            if (!f) return false;
            f << toJson();
            f.flush();
            if (!f) return false;
        }
        std::filesystem::rename(tmp, path, ec); // replaces an existing file on Windows and POSIX
        if (ec) { std::filesystem::remove(tmp, ec); return false; }
        return true;
    }

    [[nodiscard]] static bool load(const std::filesystem::path& path, RouterSettings& out) {
        std::ifstream f(path, std::ios::binary);
        if (!f) return false;
        std::string text((std::istreambuf_iterator<char>(f)), std::istreambuf_iterator<char>());
        if (text.size() > (1u << 20)) return false; // a settings file is a few hundred bytes
        return fromJson(text, out);
    }

private:
    template <class T> struct Field { const char* key; T RouterSettings::* ptr; };

    static const auto& floats() {
        static const Field<float> t[] = {
            {"aux1GainDb", &RouterSettings::aux1GainDb}, {"aux1BassDb", &RouterSettings::aux1BassDb},
            {"aux1TrebleDb", &RouterSettings::aux1TrebleDb}, {"aux2GainDb", &RouterSettings::aux2GainDb},
            {"masterGainDb", &RouterSettings::masterGainDb}, {"bassBoostDb", &RouterSettings::bassBoostDb},
            {"bassBoostFreq", &RouterSettings::bassBoostFreq}, {"wooferKneeQ", &RouterSettings::wooferKneeQ},
            {"wooferEqGainDb", &RouterSettings::wooferEqGainDb}, {"wooferEqFreq", &RouterSettings::wooferEqFreq},
            {"wooferEqQ", &RouterSettings::wooferEqQ}, {"antiRumbleFreq", &RouterSettings::antiRumbleFreq},
            {"crossoverFreq", &RouterSettings::crossoverFreq},
            {"aux1DelayMs", &RouterSettings::aux1DelayMs}, {"aux2DelayMs", &RouterSettings::aux2DelayMs},
            {"dynamicBassFreq", &RouterSettings::dynamicBassFreq}, {"dynamicBassIntensity", &RouterSettings::dynamicBassIntensity},
            {"compThreshold", &RouterSettings::compThreshold}, {"compRatio", &RouterSettings::compRatio},
            {"compAttack", &RouterSettings::compAttack}, {"compRelease", &RouterSettings::compRelease},
            {"compMakeup", &RouterSettings::compMakeup}, {"convolverWetDry", &RouterSettings::convolverWetDry},
        };
        return t;
    }
    static const auto& ints() {
        static const Field<int> t[] = {
            {"routingMode", &RouterSettings::routingMode}, {"wooferSlopeOrder", &RouterSettings::wooferSlopeOrder},
            {"wooferCurveProfile", &RouterSettings::wooferCurveProfile}, {"convolverProfile", &RouterSettings::convolverProfile},
        };
        return t;
    }
    static const auto& bools() {
        static const Field<bool> t[] = {
            {"phaseInvert", &RouterSettings::phaseInvert}, {"satHpBypass", &RouterSettings::satHpBypass},
            {"antiRumbleActive", &RouterSettings::antiRumbleActive}, {"eqEnabled", &RouterSettings::eqEnabled},
            {"dynamicBassEnabled", &RouterSettings::dynamicBassEnabled}, {"compEnabled", &RouterSettings::compEnabled},
            {"convolverEnabled", &RouterSettings::convolverEnabled},
        };
        return t;
    }

    static std::string num(float v) {
        char buf[32];
        std::snprintf(buf, sizeof buf, "%.9g", static_cast<double>(v)); // 9 digits round-trips a float
        return buf;
    }

    // Position just after `"key":` (whitespace skipped), or npos.
    static size_t valueStart(const std::string& j, const char* key, size_t from = 0) {
        const std::string pat = std::string("\"") + key + "\"";
        size_t p = j.find(pat, from);
        if (p == std::string::npos) return p;
        p += pat.size();
        while (p < j.size() && (j[p] == ' ' || j[p] == '\t' || j[p] == '\r' || j[p] == '\n')) ++p;
        if (p >= j.size() || j[p] != ':') return std::string::npos;
        ++p;
        while (p < j.size() && (j[p] == ' ' || j[p] == '\t' || j[p] == '\r' || j[p] == '\n')) ++p;
        return p;
    }

    static bool findNumber(const std::string& j, const char* key, double& out) {
        const size_t p = valueStart(j, key);
        if (p == std::string::npos) return false;
        char* end = nullptr;
        const double v = std::strtod(j.c_str() + p, &end);
        if (end == j.c_str() + p || !std::isfinite(v)) return false;
        out = v;
        return true;
    }

    static void findBool(const std::string& j, const char* key, bool& out) {
        const size_t p = valueStart(j, key);
        if (p == std::string::npos) return;
        if (j.compare(p, 4, "true") == 0) out = true;
        else if (j.compare(p, 5, "false") == 0) out = false;
    }

    static std::string quote(const std::string& s) {
        std::string o = "\"";
        for (char c : s) {
            if (c == '"' || c == '\\') { o += '\\'; o += c; }
            else if (static_cast<unsigned char>(c) < 0x20) o += ' ';
            else o += c;
        }
        return o + "\"";
    }

    // Reads a JSON string value; an unterminated string is ignored.
    static void findString(const std::string& j, const char* key, std::string& out) {
        size_t p = valueStart(j, key);
        if (p == std::string::npos || p >= j.size() || j[p] != '"') return;
        std::string v;
        for (++p; p < j.size(); ++p) {
            if (j[p] == '\\' && p + 1 < j.size()) { v += j[++p]; continue; }
            if (j[p] == '"') { out = v; return; }
            v += j[p];
        }
    }

    // Reads `"eqBands": [n, n, ...]`. An unterminated array is ignored as a whole.
    static void parseBands(const std::string& j, std::array<float, 10>& out) {
        size_t p = valueStart(j, "eqBands");
        if (p == std::string::npos || p >= j.size() || j[p] != '[') return;
        const size_t close = j.find(']', p);
        if (close == std::string::npos) return;
        ++p;
        for (size_t i = 0; i < out.size() && p < close; ++i) {
            char* end = nullptr;
            const double v = std::strtod(j.c_str() + p, &end);
            if (end == j.c_str() + p) break;
            if (std::isfinite(v)) out[i] = static_cast<float>(v);
            p = static_cast<size_t>(end - j.c_str());
            while (p < close && (j[p] == ',' || j[p] == ' ')) ++p;
        }
    }
};

} // namespace maxxdsp::tools
