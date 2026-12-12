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

TEST(Resampler, BlockwiseMatchesOneShotAcrossSeams) {
    // 48k -> 44.1k fed block by block (consume what was reported) must match a single one-shot pass.
    constexpr size_t totalIn = 4000, blocks = 40, blockOut = 64;
    std::vector<float> sig(totalIn);
    for (size_t f = 0; f < totalIn; ++f) sig[f] = std::sin(2.0f * 3.14159265f * 440.0f * static_cast<float>(f) / 48000.0f);

    FractionalResampler whole;
    whole.configure(48000, 44100, 1);
    std::vector<float> expect(blocks * blockOut);
    whole.process(sig.data(), totalIn, expect.data(), blocks * blockOut);

    FractionalResampler r;
    r.configure(48000, 44100, 1);
    size_t pos = 0;
    for (size_t b = 0; b < blocks; ++b) {
        const size_t avail = std::min<size_t>(80, totalIn - pos);
        std::vector<float> out(blockOut);
        pos += r.process(sig.data() + pos, avail, out.data(), blockOut);
        for (size_t i = 0; i < blockOut; ++i) {
            EXPECT_NEAR(out[i], expect[b * blockOut + i], 1e-4f);
        }
    }
}
