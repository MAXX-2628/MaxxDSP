#include "../framework/TestFramework.hpp"
#include "../../src/dsp/ParametricEq.hpp"
#include "../../src/dsp/DynamicBass.hpp"
#include "../../src/dsp/Compressor.hpp"
#include "../../src/dsp/Convolver.hpp"
#include <vector>
#include <cmath>

using namespace maxxdsp::dsp;

TEST(MasteringExtensions, ParametricEqFlatAndBoost) {
    constexpr float sampleRate = 48000.0f;
    ParametricEq eq(sampleRate);

    // Test Flat
    float sample = 0.5f;
    float out = eq.processSample(sample);
    EXPECT_NEAR(out, sample, 0.001f);

    // Test Low Shelf Boost
    eq.setBandGain(0, 6.0f); // +6 dB at 31 Hz
    float maxOut = 0.0f;
    for (int i = 0; i < 500; ++i) {
        float t = static_cast<float>(i) / sampleRate;
        float s = sample * std::sin(2.0f * 3.14159265f * 31.0f * t);
        float o = eq.processSample(s);
        if (std::abs(o) > maxOut) maxOut = std::abs(o);
    }
    EXPECT_TRUE(maxOut > sample * 1.5f);
}

TEST(MasteringExtensions, DynamicBassHarmonics) {
    constexpr float sampleRate = 48000.0f;
    DynamicBass bass(sampleRate);
    bass.setParameters(80.0f, 0.8f);

    std::vector<float> buffer(480, 0.3f);
    bass.processBlock(buffer.data(), buffer.size());
    EXPECT_TRUE(bass.isEnabled());
    EXPECT_NEAR(bass.getFrequency(), 80.0f, 0.1f);
}

TEST(MasteringExtensions, CompressorGainReduction) {
    constexpr float sampleRate = 48000.0f;
    Compressor comp(sampleRate);
    comp.configure(-12.0f, 4.0f, 1.0f, 50.0f, 2.0f, 0.0f);

    float highSig = 0.95f;
    float minGr = 0.0f;
    for (int i = 0; i < 500; ++i) {
        float outSig = comp.processSample(highSig);
        (void)outSig;
        float gr = comp.getGainReductionDb();
        if (gr < minGr) minGr = gr;
    }
    EXPECT_TRUE(minGr < -2.0f);
}

TEST(MasteringExtensions, ConvolverProfileSwitching) {
    constexpr float sampleRate = 48000.0f;
    Convolver conv(sampleRate);
    conv.setEnabled(true);
    conv.setProfile(1); // Warm Room
    conv.setWetDry(0.5f);

    float out = conv.processSample(1.0f);
    EXPECT_TRUE(std::isfinite(out));
    EXPECT_EQ(conv.getProfile(), 1);
}

TEST(Compressor, LinkedStereoKeepsChannelRatio) {
    Compressor comp(48000.0f);
    comp.configure(-20.0f, 4.0f, 1.0f, 50.0f, 6.0f, 0.0f);

    float peakL = 0.0f, peakR = 0.0f;
    for (int i = 0; i < 4000; ++i) {
        const float s = std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(i) / 48000.0f);
        float l = 0.8f * s;
        float r = 0.2f * s;
        comp.processStereo(l, r);
        if (i >= 2000) {
            peakL = std::max(peakL, std::abs(l));
            peakR = std::max(peakR, std::abs(r));
        }
    }
    EXPECT_NEAR(peakR / peakL, 0.25f, 0.01f);
    EXPECT_TRUE(comp.getGainReductionDb() < -1.0f);
}

TEST(Compressor, LinkedStereoSilenceAndDcAreFinite) {
    Compressor comp(48000.0f);
    comp.configure(-20.0f, 4.0f, 1.0f, 50.0f, 6.0f, 0.0f);

    bool allFinite = true;
    for (int i = 0; i < 9600; ++i) {
        const float in = (i < 4800) ? 0.0f : 0.5f;
        float l = in, r = in;
        comp.processStereo(l, r);
        allFinite = allFinite && std::isfinite(l) && std::isfinite(r);
    }
    EXPECT_TRUE(allFinite);
    EXPECT_TRUE(comp.getGainReductionDb() <= 0.0f);
}

TEST(Compressor, LinkedStereoDisabledIsPassthrough) {
    Compressor comp(48000.0f);
    comp.setEnabled(false);
    float l = 0.7f, r = -0.3f;
    comp.processStereo(l, r);
    EXPECT_NEAR(l, 0.7f, 1.0e-9f);
    EXPECT_NEAR(r, -0.3f, 1.0e-9f);
    EXPECT_NEAR(comp.getGainReductionDb(), 0.0f, 1.0e-9f);
}
