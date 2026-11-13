#pragma once

#include "Profile.hpp"
#include <string>
#include <vector>
#include <filesystem>
#include <optional>

namespace maxxdsp::config {

class ProfileManager {
public:
    ProfileManager() = default;

    // Standard Factory Presets
    [[nodiscard]] static ProfileConfig makePresetStereo() noexcept;
    [[nodiscard]] static ProfileConfig makePresetBassManaged2Point1(float crossoverHz = 80.0f) noexcept;
    [[nodiscard]] static ProfileConfig makePresetSurround5Point1(float crossoverHz = 80.0f) noexcept;
    [[nodiscard]] static ProfileConfig makePresetMonoDownmix() noexcept;

    // File Persistence
    static bool saveToFile(const std::filesystem::path& filePath, const ProfileConfig& profile);
    static bool loadFromFile(const std::filesystem::path& filePath, ProfileConfig& outProfile);

    // Profile validation and sanitization
    static bool validateAndSanitize(ProfileConfig& profile) noexcept;

    // Resolve standard profiles directory (%APPDATA%\MaxxDSP\profiles or local ./profiles)
    [[nodiscard]] static std::filesystem::path getProfilesDirectory();

    // List all .json profile files in the profiles directory
    [[nodiscard]] static std::vector<std::string> listAvailableProfiles();
};

} // namespace maxxdsp::config
