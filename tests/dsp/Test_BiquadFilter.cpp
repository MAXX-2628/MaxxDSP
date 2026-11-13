#include "../framework/TestFramework.hpp"
#include "../../src/dsp/BiquadFilter.hpp"
#include <vector>
#include <cmath>
#include <numbers>

using namespace maxxdsp::dsp;

// Helper to calculate RMS of a signal block
static float calculateRms(const float* data, size_t count) {
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i) {
        sum += data[i] * data[i];
    }
    return static_cast<float>(std::sqrt(sum / count));
}

// Helper to generate a sine wave
static std::vector<float> generateSine(float freq, float sampleRate, size_t numSamples) {
    std::vector<float> sine(numSamples);
    const float omega = 2.0f * static_cast<float>(std::numbers::pi) * (freq / sampleRate);
    for (size_t i = 0; i < numSamples; ++i) {
        sine[i] = std::sin(omega * i);
    }
    return sine;
}

TEST(BiquadFilter, LowpassFilterResponse) {
    constexpr float sampleRate = 48000.0f;
    constexpr float cutoff = 1000.0f;
    constexpr size_t numSamples = 4800; // 100ms

    BiquadFilter filter;
    auto coeffs = BiquadCoefficients::makeFilter(FilterType::Lowpass, sampleRate, cutoff, 0.7071f);
    filter.setCoefficients(coeffs);

    // Test Passband: 100 Hz (should pass with near 0 dB gain)
    auto sigPass = generateSine(100.0f, sampleRate, numSamples);
    filter.reset();
    filter.processBlock(sigPass.data(), numSamples);
    float passRms = calculateRms(sigPass.data() + 2400, 2400); // steady-state
    float inRms = 1.0f / std::sqrt(2.0f); // ~0.7071
    EXPECT_NEAR(passRms, inRms, 0.05f);

    // Test Stopband: 10000 Hz (should be attenuated heavily > 30 dB)
    auto sigStop = generateSine(10000.0f, sampleRate, numSamples);
    filter.reset();
    filter.processBlock(sigStop.data(), numSamples);
    float stopRms = calculateRms(sigStop.data() + 2400, 2400);
    EXPECT_TRUE(stopRms < (passRms * 0.05f)); // > -26 dB attenuation
}

TEST(BiquadFilter, HighpassFilterResponse) {
    constexpr float sampleRate = 48000.0f;
    constexpr float cutoff = 1000.0f;
    constexpr size_t numSamples = 4800;

    BiquadFilter filter;
    auto coeffs = BiquadCoefficients::makeFilter(FilterType::Highpass, sampleRate, cutoff, 0.7071f);
    filter.setCoefficients(coeffs);

    // Test Stopband: 50 Hz (should be heavily attenuated)
    auto sigStop = generateSine(50.0f, sampleRate, numSamples);
    filter.reset();
    filter.processBlock(sigStop.data(), numSamples);
    float stopRms = calculateRms(sigStop.data() + 2400, 2400);
    EXPECT_TRUE(stopRms < 0.02f);

    // Test Passband: 10000 Hz (should pass with near unity gain)
    auto sigPass = generateSine(10000.0f, sampleRate, numSamples);
    filter.reset();
    filter.processBlock(sigPass.data(), numSamples);
    float passRms = calculateRms(sigPass.data() + 2400, 2400);
    float inRms = 1.0f / std::sqrt(2.0f);
    EXPECT_NEAR(passRms, inRms, 0.05f);
}
