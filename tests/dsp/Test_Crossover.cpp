#include "../framework/TestFramework.hpp"
#include "../../src/dsp/Crossover.hpp"
#include <vector>
#include <cmath>
#include <numbers>

using namespace maxxdsp::dsp;

static std::vector<float> generateSine(float freq, float sampleRate, size_t numSamples) {
    std::vector<float> sine(numSamples);
    const float omega = 2.0f * static_cast<float>(std::numbers::pi) * (freq / sampleRate);
    for (size_t i = 0; i < numSamples; ++i) {
        sine[i] = std::sin(omega * i);
    }
    return sine;
}

static float calculateRms(const float* data, size_t count) {
    double sum = 0.0;
    for (size_t i = 0; i < count; ++i) {
        sum += data[i] * data[i];
    }
    return static_cast<float>(std::sqrt(sum / count));
}

TEST(Crossover, LinkwitzRileyFlatMagnitudeSummation) {
    constexpr float sampleRate = 48000.0f;
    constexpr float crossoverFreq = 80.0f; // Subwoofer crossover
    constexpr size_t numSamples = 9600;    // 200ms

    LinkwitzRileyCrossover crossover;
    crossover.configure(sampleRate, crossoverFreq, CrossoverOrder::FourthOrder);

    // Test across spectrum: sub-bass (40 Hz), crossover point (80 Hz), midrange (500 Hz), high (2000 Hz)
    const std::vector<float> testFrequencies = {40.0f, 80.0f, 200.0f, 1000.0f, 5000.0f};

    for (float freq : testFrequencies) {
        crossover.reset();
        auto input = generateSine(freq, sampleRate, numSamples);
        std::vector<float> low(numSamples, 0.0f);
        std::vector<float> high(numSamples, 0.0f);

        crossover.processBlock(input.data(), low.data(), high.data(), numSamples);

        // Reconstruct signal by summing low and high crossover bands
        std::vector<float> reconstructed(numSamples, 0.0f);
        for (size_t i = 0; i < numSamples; ++i) {
            reconstructed[i] = low[i] + high[i];
        }

        // Measure steady-state RMS (last 100ms)
        float inRms = calculateRms(input.data() + 4800, 4800);
        float outRms = calculateRms(reconstructed.data() + 4800, 4800);

        // Magnitude summation should be flat (within 0.02 of input RMS, or < 0.25 dB)
        EXPECT_NEAR(outRms, inRms, 0.02f);
    }
}
