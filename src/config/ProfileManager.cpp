#include "ProfileManager.hpp"
#include <fstream>
#include <sstream>
#include <regex>
#include <cstdlib>
#include <algorithm>

namespace maxxdsp::config {

ProfileConfig ProfileManager::makePresetStereo() noexcept {
    ProfileConfig cfg;
    cfg.name = "Stereo (2.0)";
    cfg.inputChannels = 2;
    cfg.outputChannels = 2;
    cfg.masterGainDb = 0.0f;
    cfg.bassManagementEnabled = false;
    cfg.crossoverFrequency = 80.0f;
    cfg.limiterEnabled = true;
    cfg.limiterThresholdDb = -0.1f;
    return cfg;
}

ProfileConfig ProfileManager::makePresetBassManaged2Point1(float crossoverHz) noexcept {
    ProfileConfig cfg;
    cfg.name = "2.1 Bass Managed";
    cfg.inputChannels = 2;
    cfg.outputChannels = 3; // FL, FR, Subwoofer
    cfg.masterGainDb = 0.0f;
    cfg.bassManagementEnabled = true;
    cfg.crossoverFrequency = std::clamp(crossoverHz, 40.0f, 300.0f);
    cfg.limiterEnabled = true;
    cfg.limiterThresholdDb = -0.1f;
    return cfg;
}

ProfileConfig ProfileManager::makePresetSurround5Point1(float crossoverHz) noexcept {
    ProfileConfig cfg;
    cfg.name = "5.1 Surround Upmix";
    cfg.inputChannels = 2;
    cfg.outputChannels = 6; // FL, FR, FC, LFE, SL, SR
    cfg.masterGainDb = 0.0f;
    cfg.bassManagementEnabled = true;
    cfg.crossoverFrequency = std::clamp(crossoverHz, 40.0f, 300.0f);
    cfg.limiterEnabled = true;
    cfg.limiterThresholdDb = -0.1f;
    return cfg;
}

ProfileConfig ProfileManager::makePresetMonoDownmix() noexcept {
    ProfileConfig cfg;
    cfg.name = "Mono Downmix";
    cfg.inputChannels = 2;
    cfg.outputChannels = 1;
    cfg.masterGainDb = 0.0f;
    cfg.bassManagementEnabled = false;
    cfg.crossoverFrequency = 80.0f;
    cfg.limiterEnabled = true;
    cfg.limiterThresholdDb = -0.1f;
    return cfg;
}

bool ProfileManager::validateAndSanitize(ProfileConfig& profile) noexcept {
    if (profile.schemaVersion.empty()) {
        profile.schemaVersion = "1.0.0";
    }

    if (profile.name.empty()) {
        profile.name = "Custom Profile";
    }

    // Clamp rates and channels
    if (profile.sampleRate == 0) profile.sampleRate = 48000;
    profile.inputChannels = std::clamp(profile.inputChannels, 1u, 8u);
    profile.outputChannels = std::clamp(profile.outputChannels, 1u, 8u);

    // Clamp gains: -60 dB to +12 dB
    profile.masterGainDb = std::clamp(profile.masterGainDb, -60.0f, 12.0f);

    // Crossover frequency: 20 Hz to 500 Hz
    profile.crossoverFrequency = std::clamp(profile.crossoverFrequency, 20.0f, 500.0f);

    // Limiter threshold: -30 dBFS to 0 dBFS
    profile.limiterThresholdDb = std::clamp(profile.limiterThresholdDb, -30.0f, 0.0f);

    return true;
}

bool ProfileManager::saveToFile(const std::filesystem::path& filePath, const ProfileConfig& profile) {
    try {
        if (filePath.has_parent_path()) {
            std::filesystem::create_directories(filePath.parent_path());
        }

        std::ofstream ofs(filePath, std::ios::trunc);
        if (!ofs.is_open()) return false;

        ofs << profile.toJson();
        return ofs.good();
    } catch (...) {
        return false;
    }
}

static double parseJsonNum(const std::string& json, const std::string& key, double defVal) {
    std::regex reg("\"" + key + "\"\\s*:\\s*([+-]?[0-9]*\\.?[0-9]+)");
    std::smatch match;
    if (std::regex_search(json, match, reg) && match.size() > 1) {
        try {
            return std::stod(match[1].str());
        } catch (...) {}
    }
    return defVal;
}

static bool parseJsonBool(const std::string& json, const std::string& key, bool defVal) {
    std::regex reg("\"" + key + "\"\\s*:\\s*(true|false)", std::regex::icase);
    std::smatch match;
    if (std::regex_search(json, match, reg) && match.size() > 1) {
        std::string val = match[1].str();
        return (val == "true" || val == "TRUE");
    }
    return defVal;
}

static std::string parseJsonStr(const std::string& json, const std::string& key, const std::string& defVal) {
    std::regex reg("\"" + key + "\"\\s*:\\s*\"([^\"]*)\"");
    std::smatch match;
    if (std::regex_search(json, match, reg) && match.size() > 1) {
        return match[1].str();
    }
    return defVal;
}

bool ProfileManager::loadFromFile(const std::filesystem::path& filePath, ProfileConfig& outProfile) {
    try {
        if (!std::filesystem::exists(filePath)) return false;

        std::ifstream ifs(filePath);
        if (!ifs.is_open()) return false;

        std::ostringstream ss;
        ss << ifs.rdbuf();
        std::string json = ss.str();

        if (json.empty()) return false;

        outProfile.schemaVersion = parseJsonStr(json, "schemaVersion", "1.0.0");
        outProfile.name = parseJsonStr(json, "name", "Custom");
        outProfile.sampleRate = static_cast<uint32_t>(parseJsonNum(json, "sampleRate", 48000));
        outProfile.inputChannels = static_cast<uint32_t>(parseJsonNum(json, "inputChannels", 2));
        outProfile.outputChannels = static_cast<uint32_t>(parseJsonNum(json, "outputChannels", 2));
        outProfile.masterGainDb = static_cast<float>(parseJsonNum(json, "masterGainDb", 0.0));
        outProfile.bassManagementEnabled = parseJsonBool(json, "bassManagementEnabled", false);
        outProfile.crossoverFrequency = static_cast<float>(parseJsonNum(json, "crossoverFrequency", 80.0));
        outProfile.limiterEnabled = parseJsonBool(json, "limiterEnabled", true);
        outProfile.limiterThresholdDb = static_cast<float>(parseJsonNum(json, "limiterThresholdDb", -0.1));

        return validateAndSanitize(outProfile);
    } catch (...) {
        return false;
    }
}

std::filesystem::path ProfileManager::getProfilesDirectory() {
    const char* appData = std::getenv("APPDATA");
    std::filesystem::path dir;
    if (appData) {
        dir = std::filesystem::path(appData) / "MaxxDSP" / "profiles";
    } else {
        dir = std::filesystem::current_path() / "profiles";
    }

    try {
        std::filesystem::create_directories(dir);
    } catch (...) {}

    return dir;
}

std::vector<std::string> ProfileManager::listAvailableProfiles() {
    std::vector<std::string> profiles;
    auto dir = getProfilesDirectory();
    try {
        if (std::filesystem::exists(dir)) {
            for (const auto& entry : std::filesystem::directory_iterator(dir)) {
                if (entry.is_regular_file() && entry.path().extension() == ".json") {
                    profiles.push_back(entry.path().filename().string());
                }
            }
        }
    } catch (...) {}
    return profiles;
}

} // namespace maxxdsp::config
