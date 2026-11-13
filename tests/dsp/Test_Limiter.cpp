#include "../framework/TestFramework.hpp"
#include "../../src/dsp/Limiter.hpp"
#include <vector>
#include <cmath>

using namespace maxxdsp::dsp;

TEST(Limiter, PeakConstrainedToThreshold) {
    constexpr float sampleRate = 48000.0f;
    constexpr size_t numSamples = 4800;

    PeakLimiter limiter;
    // Set threshold to 0.0 dB (1.0 peak), 0ms attack (brickwall), 20ms release
    limiter.configure(sampleRate, 0.0f, 0.0f, 20.0f);

    // Generate hot signal at +6 dBFS (amplitude 2.0)
    std::vector<float> hotSignal(numSamples);
    for (size_t i = 0; i < numSamples; ++i) {
        hotSignal[i] = 2.0f * std::sin(2.0f * 3.14159265f * 440.0f * (static_cast<float>(i) / sampleRate));
    }

    limiter.processBlock(hotSignal.data(), numSamples);

    // Verify output peaks do not exceed 1.0
    float maxPeak = 0.0f;
    for (size_t i = 0; i < numSamples; ++i) {
        float absVal = std::abs(hotSignal[i]);
        if (absVal > maxPeak) maxPeak = absVal;
    }

    EXPECT_TRUE(maxPeak <= 1.0001f);
    EXPECT_TRUE(limiter.currentGainReductionDb() < -5.0f); // Should have ~ -6 dB gain reduction
}
