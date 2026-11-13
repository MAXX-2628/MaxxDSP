#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <sstream>

namespace maxxdsp::config {

struct EqBandConfig {
    uint32_t type = 4; // Peaking
    float frequency = 1000.0f;
    float q = 1.0f;
    float gainDb = 0.0f;
};

struct ProfileConfig {
    std::string schemaVersion = "1.0.0";
    std::string name = "Default";
    uint32_t sampleRate = 48000;
    uint32_t inputChannels = 2;
    uint32_t outputChannels = 2;
    float masterGainDb = 0.0f;
    bool bassManagementEnabled = false;
    float crossoverFrequency = 80.0f;
    bool limiterEnabled = true;
    float limiterThresholdDb = -0.1f;
    std::vector<EqBandConfig> eqBands;

    // Lightweight deterministic JSON serializer (zero external dependency)
    [[nodiscard]] std::string toJson() const {
        std::ostringstream ss;
        ss << "{\n";
        ss << "  \"schemaVersion\": \"" << schemaVersion << "\",\n";
        ss << "  \"name\": \"" << name << "\",\n";
        ss << "  \"sampleRate\": " << sampleRate << ",\n";
        ss << "  \"inputChannels\": " << inputChannels << ",\n";
        ss << "  \"outputChannels\": " << outputChannels << ",\n";
        ss << "  \"masterGainDb\": " << masterGainDb << ",\n";
        ss << "  \"bassManagementEnabled\": " << (bassManagementEnabled ? "true" : "false") << ",\n";
        ss << "  \"crossoverFrequency\": " << crossoverFrequency << ",\n";
        ss << "  \"limiterEnabled\": " << (limiterEnabled ? "true" : "false") << ",\n";
        ss << "  \"limiterThresholdDb\": " << limiterThresholdDb << "\n";
        ss << "}\n";
        return ss.str();
    }
};

} // namespace maxxdsp::config
