#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/RouterSettings.hpp"
#include <filesystem>
#include <fstream>

using maxxdsp::tools::RouterSettings;
namespace fs = std::filesystem;

namespace {
bool same(const RouterSettings& a, const RouterSettings& b) {
    return a.toJson() == b.toJson();
}

RouterSettings nonDefault() {
    RouterSettings s;
    s.aux1GainDb = -3.5f; s.aux1BassDb = 2.25f; s.aux1TrebleDb = -1.5f; s.aux2GainDb = 4.0f;
    s.masterGainDb = -2.0f; s.bassBoostDb = 3.0f; s.bassBoostFreq = 72.5f; s.phaseInvert = true;
    s.routingMode = 2; s.satHpBypass = false; s.wooferSlopeOrder = 2; s.wooferKneeQ = 0.9f;
    s.wooferCurveProfile = 3; s.wooferEqGainDb = 4.5f; s.wooferEqFreq = 88.0f; s.wooferEqQ = 1.1f;
    s.antiRumbleActive = false; s.antiRumbleFreq = 25.0f; s.crossoverFreq = 123.5f;
    s.eqEnabled = false;
    for (size_t i = 0; i < 10; ++i) s.eqBands[i] = static_cast<float>(i) - 4.5f;
    s.dynamicBassEnabled = false; s.dynamicBassFreq = 90.0f; s.dynamicBassIntensity = 0.7f;
    s.compEnabled = false; s.compThreshold = -22.5f; s.compRatio = 4.5f; s.compAttack = 7.5f;
    s.compRelease = 210.0f; s.compMakeup = 5.5f;
    s.convolverEnabled = true; s.convolverProfile = 2; s.convolverWetDry = 0.65f;
    s.aux1DeviceId = "{0.0.0.00000000}.{8b1c-77aa}";
    s.aux2DeviceId = "odd \"name\" with \ backslash";
    return s;
}
} // namespace

TEST(RouterSettings, DefaultsMatchUi) {
    RouterSettings s;
    EXPECT_EQ(s.aux1GainDb, 0.0f); EXPECT_EQ(s.aux1BassDb, 0.0f); EXPECT_EQ(s.aux1TrebleDb, 0.0f);
    EXPECT_EQ(s.aux2GainDb, 6.0f); EXPECT_EQ(s.masterGainDb, 0.0f);
    EXPECT_EQ(s.bassBoostDb, 0.0f); EXPECT_EQ(s.bassBoostFreq, 60.0f);
    EXPECT_FALSE(s.phaseInvert); EXPECT_EQ(s.routingMode, 0); EXPECT_TRUE(s.satHpBypass);
    EXPECT_EQ(s.wooferSlopeOrder, 4); EXPECT_NEAR(s.wooferKneeQ, 0.7071f, 1e-4f);
    EXPECT_EQ(s.wooferCurveProfile, 1); EXPECT_EQ(s.wooferEqGainDb, 6.0f);
    EXPECT_EQ(s.wooferEqFreq, 75.0f); EXPECT_NEAR(s.wooferEqQ, 0.7071f, 1e-4f);
    EXPECT_TRUE(s.antiRumbleActive); EXPECT_EQ(s.antiRumbleFreq, 30.0f); EXPECT_EQ(s.crossoverFreq, 100.0f);
    EXPECT_TRUE(s.eqEnabled);
    for (float g : s.eqBands) EXPECT_EQ(g, 0.0f);
    EXPECT_TRUE(s.dynamicBassEnabled); EXPECT_EQ(s.dynamicBassFreq, 75.0f); EXPECT_NEAR(s.dynamicBassIntensity, 0.45f, 1e-6f);
    EXPECT_TRUE(s.compEnabled); EXPECT_EQ(s.compThreshold, -16.0f); EXPECT_EQ(s.compRatio, 3.0f);
    EXPECT_EQ(s.compAttack, 12.0f); EXPECT_EQ(s.compRelease, 140.0f); EXPECT_EQ(s.compMakeup, 2.5f);
    EXPECT_FALSE(s.convolverEnabled); EXPECT_EQ(s.convolverProfile, 0); EXPECT_NEAR(s.convolverWetDry, 0.20f, 1e-6f);
}

TEST(RouterSettings, RoundTrip) {
    const RouterSettings a = nonDefault();
    RouterSettings b;
    EXPECT_TRUE(RouterSettings::fromJson(a.toJson(), b));
    EXPECT_TRUE(same(a, b));
    EXPECT_EQ(b.eqBands[9], 4.5f);
    EXPECT_EQ(b.routingMode, 2);
    EXPECT_TRUE(b.convolverEnabled);
}

TEST(RouterSettings, SaveLoadFile) {
    const fs::path dir = fs::temp_directory_path() / "maxxdsp_settings_test";
    fs::remove_all(dir);
    const fs::path file = dir / "sub" / "aux_router.json";
    const RouterSettings a = nonDefault();
    EXPECT_TRUE(a.save(file));
    EXPECT_FALSE(fs::exists(fs::path(file.string() + ".tmp")));
    RouterSettings b;
    EXPECT_TRUE(RouterSettings::load(file, b));
    EXPECT_TRUE(same(a, b));
    fs::remove_all(dir);
}

TEST(RouterSettings, MissingFileFallsBack) {
    RouterSettings out = nonDefault();
    const RouterSettings before = out;
    EXPECT_FALSE(RouterSettings::load(fs::temp_directory_path() / "maxxdsp_no_such_file.json", out));
    EXPECT_TRUE(same(out, before));
}

TEST(RouterSettings, GarbageAndTruncatedFallBack) {
    RouterSettings out;
    EXPECT_FALSE(RouterSettings::fromJson("", out));
    EXPECT_FALSE(RouterSettings::fromJson("not json", out));
    EXPECT_TRUE(RouterSettings::fromJson("{\"crossoverFreq\": 120, \"eqBands\": [1,2", out));
    EXPECT_EQ(out.crossoverFreq, 120.0f);
    RouterSettings expected;
    expected.crossoverFreq = 120.0f;
    EXPECT_TRUE(same(out, expected));
}

TEST(RouterSettings, UnknownAndMissingKeys) {
    RouterSettings out;
    EXPECT_TRUE(RouterSettings::fromJson("{\"somethingNew\": 5, \"compRatio\": 6.5, \"nan\": nan}", out));
    RouterSettings expected;
    expected.compRatio = 6.5f;
    EXPECT_TRUE(same(out, expected));
}

TEST(RouterSettings, NonFiniteNumbersAreIgnored) {
    RouterSettings out;
    EXPECT_TRUE(RouterSettings::fromJson("{\"compRatio\": nan, \"crossoverFreq\": inf, \"compAttack\": 8}", out));
    EXPECT_EQ(out.compRatio, 3.0f);
    EXPECT_EQ(out.crossoverFreq, 100.0f);
    EXPECT_EQ(out.compAttack, 8.0f);
}

TEST(RouterSettings, DeviceIdsDefaultEmptyAndRoundTrip) {
    RouterSettings d;
    EXPECT_EQ(d.aux1DeviceId, std::string(""));
    EXPECT_EQ(d.aux2DeviceId, std::string(""));
    const RouterSettings a = nonDefault();
    RouterSettings b;
    EXPECT_TRUE(RouterSettings::fromJson(a.toJson(), b));
    EXPECT_EQ(b.aux1DeviceId, a.aux1DeviceId);
    EXPECT_EQ(b.aux2DeviceId, a.aux2DeviceId); // quotes and backslashes survive the escaping
}

TEST(RouterSettings, UnterminatedDeviceIdIsIgnored) {
    RouterSettings out;
    EXPECT_TRUE(RouterSettings::fromJson("{\"compRatio\": 5, \"aux1DeviceId\": \"{0.0.0.0", out));
    EXPECT_EQ(out.aux1DeviceId, std::string(""));
    EXPECT_EQ(out.compRatio, 5.0f);
}

TEST(RouterSettings, DelayRoundTripAndUnsetDefault) {
    RouterSettings fresh;
    EXPECT_EQ(fresh.aux1DelayMs, -1.0f);   // -1 = never set: the router picks a starting delay once
    EXPECT_EQ(fresh.aux2DelayMs, -1.0f);
    RouterSettings a;
    a.aux1DelayMs = 12.5f; a.aux2DelayMs = 0.0f;
    RouterSettings b;
    EXPECT_TRUE(RouterSettings::fromJson(a.toJson(), b));
    EXPECT_EQ(b.aux1DelayMs, 12.5f);
    EXPECT_EQ(b.aux2DelayMs, 0.0f);        // a saved 0 stays 0
    RouterSettings old;
    EXPECT_TRUE(RouterSettings::fromJson("{ \"aux1GainDb\": 1.0 }", old));
    EXPECT_EQ(old.aux1DelayMs, -1.0f);     // an old file without the keys stays "never set"
}
