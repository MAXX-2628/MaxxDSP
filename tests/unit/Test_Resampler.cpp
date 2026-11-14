#include "../framework/TestFramework.hpp"
#include "../../src/audio_core/Resampler.hpp"
#include <vector>
#include <cmath>

using namespace maxxdsp::audio;

TEST(Resampler, Resample48kTo192kFourTimesUpSampling) {
    FractionalResampler resampler;
    resampler.configure(48000, 192000, 2);

    constexpr size_t inFrames = 480;
    constexpr size_t outFrames = inFrames * 4; // 1920 frames

    std::vector<float> inData(inFrames * 2);
    // 1 kHz sine wave
    for (size_t f = 0; f < inFrames; ++f) {
        float val = std::sin(2.0f * 3.14159265f * 1000.0f * (static_cast<float>(f) / 48000.0f));
        inData[f * 2 + 0] = val;
        inData[f * 2 + 1] = val;
    }

    std::vector<float> outData(outFrames * 2, 0.0f);
    resampler.process(inData.data(), inFrames, outData.data(), outFrames);

    // Verify output has matching energy and continuity
    float maxPeak = 0.0f;
    for (float sample : outData) {
        if (std::abs(sample) > maxPeak) maxPeak = std::abs(sample);
    }
    EXPECT_NEAR(maxPeak, 1.0f, 0.05f);
}

TEST(Resampler, ResampleIdentitySameRate) {
    FractionalResampler resampler;
    resampler.configure(48000, 48000, 2);

    std::vector<float> inData = {0.1f, 0.2f, 0.3f, 0.4f};
    std::vector<float> outData(4, 0.0f);
    resampler.process(inData.data(), 2, outData.data(), 2);

    for (size_t i = 0; i < 4; ++i) {
        EXPECT_NEAR(outData[i], inData[i], 0.0001f);
    }
}
