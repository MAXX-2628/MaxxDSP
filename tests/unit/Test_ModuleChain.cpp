#include "../framework/TestFramework.hpp"
#include "../../src/routing/ModuleChain.hpp"
#include <chrono>
#include <cmath>
#include <cstdio>
#include <limits>

using maxxdsp::routing::ModuleChain;

namespace {
constexpr float kRate = 48000.0f;
constexpr float kPi = 3.14159265358979f;

void disableAll(ModuleChain& c) {
    c.setEqEnabled(false);
    c.setDynamicBassEnabled(false);
    c.setConvolverEnabled(false);
    c.setCompressorEnabled(false);
}
} // namespace

TEST(ModuleChain, DefaultsMatchSpec) {
    ModuleChain c(kRate);
    EXPECT_TRUE(c.eqEnabled());
    for (size_t b = 0; b < 10; ++b) EXPECT_EQ(c.eqBandGain(b), 0.0f);
    EXPECT_TRUE(c.dynamicBassEnabled());
    EXPECT_NEAR(c.dynamicBassFreq(), 75.0f, 1e-4f);
    EXPECT_NEAR(c.dynamicBassIntensity(), 0.45f, 1e-4f);
    EXPECT_TRUE(c.compressorEnabled());
    EXPECT_NEAR(c.compThreshold(), -16.0f, 1e-4f);
    EXPECT_NEAR(c.compRatio(), 3.0f, 1e-4f);
    EXPECT_NEAR(c.compAttack(), 12.0f, 1e-4f);
    EXPECT_NEAR(c.compRelease(), 140.0f, 1e-4f);
    EXPECT_NEAR(c.compMakeup(), 2.5f, 1e-4f);
    EXPECT_FALSE(c.convolverEnabled());
    EXPECT_EQ(c.convolverProfile(), 0);
    EXPECT_NEAR(c.convolverWetDry(), 0.20f, 1e-4f);
}

TEST(ModuleChain, ModulesBypassedIsNearPassthrough) {
    ModuleChain c(kRate);
    disableAll(c);
    for (int i = 0; i < 4800; ++i) {
        const float x = 0.5f * std::sin(2.0f * kPi * 1000.0f * i / kRate);
        float l = x, r = x;
        c.processInput(l, r);
        c.processAux1(l, r);
        EXPECT_NEAR(l, x, 1e-4f);
        EXPECT_NEAR(r, x, 1e-4f);
    }
}

TEST(ModuleChain, EqBoostRaisesTargetBand) {
    ModuleChain c(kRate);
    c.setDynamicBassEnabled(false);
    c.setConvolverEnabled(false);
    c.setEqBandGain(5, 12.0f);
    double inSq = 0.0, outSq = 0.0;
    for (int i = 0; i < 4800 + 4800; ++i) {
        const float x = 0.1f * std::sin(2.0f * kPi * 1000.0f * i / kRate);
        float l = x, r = x;
        c.processInput(l, r);
        if (i >= 4800) { inSq += x * x; outSq += l * l; }
    }
    EXPECT_TRUE(std::sqrt(outSq) >= 3.0 * std::sqrt(inSq));
}

TEST(ModuleChain, PresetMapsAndUnknownIsFlat) {
    ModuleChain c(kRate);
    c.loadEqPreset("bass");
    EXPECT_EQ(c.eqBandGain(0), 5.0f);
    c.loadEqPreset("nonsense");
    for (size_t b = 0; b < 10; ++b) EXPECT_EQ(c.eqBandGain(b), 0.0f);
}

TEST(ModuleChain, ClampsOutOfRangeValues) {
    ModuleChain c(kRate);
    c.setEqBandGain(3, 99.0f);
    EXPECT_EQ(c.eqBandGain(3), 15.0f);
    c.setEqBandGain(10, 5.0f); // out-of-range band is ignored, not a crash
    c.setCompressor(-100.0f, 99.0f, 0.0f, 0.0f, 99.0f);
    EXPECT_EQ(c.compThreshold(), -40.0f);
    EXPECT_EQ(c.compRatio(), 10.0f);
    EXPECT_EQ(c.compAttack(), 0.5f);
    EXPECT_EQ(c.compRelease(), 20.0f);
    EXPECT_EQ(c.compMakeup(), 18.0f);
    c.setConvolverWetDry(5.0f);
    EXPECT_EQ(c.convolverWetDry(), 1.0f);
    c.setDynamicBass(500.0f, 9.0f);
    EXPECT_EQ(c.dynamicBassFreq(), 160.0f);
    EXPECT_EQ(c.dynamicBassIntensity(), 1.0f);
    c.setConvolverProfile(99);
    EXPECT_TRUE(c.convolverProfile() >= 0 && c.convolverProfile() <= 3);
}

TEST(ModuleChain, ToggleMidStreamStaysFinite) {
    ModuleChain c(kRate);
    c.setConvolverProfile(1);
    c.setEqBandGain(0, 15.0f);
    bool on = false;
    float peak = 0.0f;
    bool finite = true;
    for (int i = 0; i < 96000; ++i) {
        if (i % 4800 == 0) {
            on = !on;
            c.setEqEnabled(on);
            c.setDynamicBassEnabled(on);
            c.setConvolverEnabled(on);
            c.setCompressorEnabled(on);
        }
        const float x = 0.5f * std::sin(2.0f * kPi * 80.0f * i / kRate) +
                        0.5f * std::sin(2.0f * kPi * 3000.0f * i / kRate);
        float l = x, r = x;
        c.processInput(l, r);
        c.processAux1(l, r);
        const float w = c.processWoofer(0.5f * (l + r));
        for (float v : {l, r, w}) {
            if (!std::isfinite(v)) finite = false;
            peak = std::max(peak, std::abs(v));
        }
    }
    EXPECT_TRUE(finite);
    EXPECT_TRUE(peak < 20.0f);
}

TEST(ModuleChain, CompressorReportsGainReduction) {
    ModuleChain c(kRate);
    for (int i = 0; i < 48000; ++i) {
        const float x = 0.9f * std::sin(2.0f * kPi * 100.0f * i / kRate);
        float l = x, r = x;
        c.processAux1(l, r);
    }
    EXPECT_TRUE(c.gainReductionDb() < -2.0f);
}

TEST(ModuleChain, RunsFasterThanRealTime) {
    ModuleChain c(kRate);
    c.setConvolverProfile(1);
    c.setConvolverEnabled(true);
    c.setEqBandGain(2, 6.0f);
    const auto t0 = std::chrono::steady_clock::now();
    float sink = 0.0f;
    for (int i = 0; i < 48000; ++i) {
        const float x = 0.5f * std::sin(2.0f * kPi * 440.0f * i / kRate);
        float l = x, r = x;
        c.processInput(l, r);
        c.processAux1(l, r);
        sink += c.processWoofer(0.5f * (l + r));
    }
    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    std::printf("    ModuleChain: 1 s of stereo audio took %.1f ms (sink %.3f)\n", ms, sink);
    EXPECT_TRUE(ms < 1000.0);
}

TEST(ModuleChain, NonFiniteValuesAreIgnored) {
    ModuleChain c(kRate);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    c.setEqBandGain(3, 4.0f);
    c.setEqBandGain(3, nan);
    c.setEqBandGain(3, inf);
    EXPECT_EQ(c.eqBandGain(3), 4.0f);
    c.setDynamicBass(nan, inf);
    EXPECT_NEAR(c.dynamicBassFreq(), 75.0f, 1e-4f);
    EXPECT_NEAR(c.dynamicBassIntensity(), 0.45f, 1e-4f);
    c.setCompressor(nan, inf, nan, -inf, nan);
    EXPECT_NEAR(c.compThreshold(), -16.0f, 1e-4f);
    EXPECT_NEAR(c.compRatio(), 3.0f, 1e-4f);
    EXPECT_NEAR(c.compAttack(), 12.0f, 1e-4f);
    EXPECT_NEAR(c.compRelease(), 140.0f, 1e-4f);
    EXPECT_NEAR(c.compMakeup(), 2.5f, 1e-4f);
    c.setConvolverWetDry(nan);
    EXPECT_NEAR(c.convolverWetDry(), 0.20f, 1e-4f);
    // and the audio must still be finite afterwards
    bool finite = true;
    for (int i = 0; i < 4800; ++i) {
        float l = 0.5f * std::sin(2.0f * kPi * 200.0f * i / kRate), r = l;
        c.processInput(l, r);
        c.processAux1(l, r);
        if (!std::isfinite(l) || !std::isfinite(r)) finite = false;
    }
    EXPECT_TRUE(finite);
}

TEST(ModuleChain, RestoreDefaultsUndoesEveryChange) {
    ModuleChain c(kRate);
    c.setEqEnabled(false);
    c.loadEqPreset("club");
    c.setDynamicBassEnabled(false);
    c.setDynamicBass(120.0f, 0.9f);
    c.setCompressorEnabled(false);
    c.setCompressor(-30.0f, 8.0f, 30.0f, 400.0f, 10.0f);
    c.setConvolverEnabled(true);
    c.setConvolverProfile(3);
    c.setConvolverWetDry(0.8f);
    c.restoreDefaults();
    ModuleChain d(kRate);
    EXPECT_EQ(c.eqEnabled(), d.eqEnabled());
    for (size_t b = 0; b < 10; ++b) EXPECT_EQ(c.eqBandGain(b), 0.0f);
    EXPECT_EQ(c.dynamicBassEnabled(), d.dynamicBassEnabled());
    EXPECT_EQ(c.dynamicBassFreq(), d.dynamicBassFreq());
    EXPECT_EQ(c.dynamicBassIntensity(), d.dynamicBassIntensity());
    EXPECT_EQ(c.compressorEnabled(), d.compressorEnabled());
    EXPECT_EQ(c.compThreshold(), d.compThreshold());
    EXPECT_EQ(c.compRatio(), d.compRatio());
    EXPECT_EQ(c.compAttack(), d.compAttack());
    EXPECT_EQ(c.compRelease(), d.compRelease());
    EXPECT_EQ(c.compMakeup(), d.compMakeup());
    EXPECT_EQ(c.convolverEnabled(), d.convolverEnabled());
    EXPECT_EQ(c.convolverProfile(), d.convolverProfile());
    EXPECT_EQ(c.convolverWetDry(), d.convolverWetDry());
}
