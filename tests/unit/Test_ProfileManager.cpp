#include "../framework/TestFramework.hpp"
#include "../../src/config/ProfileManager.hpp"
#include <filesystem>

using namespace maxxdsp::config;

TEST(ProfileManager, BuiltInPresets) {
    auto stereo = ProfileManager::makePresetStereo();
    EXPECT_EQ(stereo.inputChannels, 2u);
    EXPECT_EQ(stereo.outputChannels, 2u);
    EXPECT_FALSE(stereo.bassManagementEnabled);
    EXPECT_TRUE(stereo.limiterEnabled);

    auto bass21 = ProfileManager::makePresetBassManaged2Point1(90.0f);
    EXPECT_EQ(bass21.inputChannels, 2u);
    EXPECT_EQ(bass21.outputChannels, 3u);
    EXPECT_TRUE(bass21.bassManagementEnabled);
    EXPECT_NEAR(bass21.crossoverFrequency, 90.0f, 1e-4f);

    auto surr51 = ProfileManager::makePresetSurround5Point1(80.0f);
    EXPECT_EQ(surr51.inputChannels, 2u);
    EXPECT_EQ(surr51.outputChannels, 6u);
    EXPECT_TRUE(surr51.bassManagementEnabled);

    auto mono = ProfileManager::makePresetMonoDownmix();
    EXPECT_EQ(mono.inputChannels, 2u);
    EXPECT_EQ(mono.outputChannels, 1u);
}

TEST(ProfileManager, SaveAndLoadRoundTrip) {
    auto tempFile = std::filesystem::temp_directory_path() / "maxxdsp_test_profile.json";

    auto original = ProfileManager::makePresetBassManaged2Point1(100.0f);
    original.name = "My Custom 2.1";
    original.masterGainDb = -3.5f;
    original.limiterThresholdDb = -0.5f;

    bool saved = ProfileManager::saveToFile(tempFile, original);
    EXPECT_TRUE(saved);
    EXPECT_TRUE(std::filesystem::exists(tempFile));

    ProfileConfig loaded;
    bool loadOk = ProfileManager::loadFromFile(tempFile, loaded);
    EXPECT_TRUE(loadOk);

    EXPECT_EQ(loaded.name, "My Custom 2.1");
    EXPECT_EQ(loaded.inputChannels, 2u);
    EXPECT_EQ(loaded.outputChannels, 3u);
    EXPECT_TRUE(loaded.bassManagementEnabled);
    EXPECT_NEAR(loaded.crossoverFrequency, 100.0f, 1e-3f);
    EXPECT_NEAR(loaded.masterGainDb, -3.5f, 1e-3f);
    EXPECT_NEAR(loaded.limiterThresholdDb, -0.5f, 1e-3f);

    std::filesystem::remove(tempFile);
}

TEST(ProfileManager, ValidationClampsOutOfRangeValues) {
    ProfileConfig cfg;
    cfg.name = "";
    cfg.masterGainDb = 50.0f;           // Exceeds max +12 dB
    cfg.crossoverFrequency = 1000.0f;   // Exceeds max 500 Hz
    cfg.limiterThresholdDb = 10.0f;     // Exceeds max 0 dBFS

    bool sanitized = ProfileManager::validateAndSanitize(cfg);
    EXPECT_TRUE(sanitized);

    EXPECT_EQ(cfg.name, "Custom Profile");
    EXPECT_NEAR(cfg.masterGainDb, 12.0f, 1e-4f);
    EXPECT_NEAR(cfg.crossoverFrequency, 500.0f, 1e-4f);
    EXPECT_NEAR(cfg.limiterThresholdDb, 0.0f, 1e-4f);
}
