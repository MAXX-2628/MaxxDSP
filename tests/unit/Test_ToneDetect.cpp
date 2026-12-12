#include "../framework/TestFramework.hpp"
#include "../../tools/driver_selftest/Tone.hpp"

#include <cmath>
#include <vector>

using namespace maxxdsp::tools;

namespace {
std::vector<float> sine(float freq, float amp, float rate = 48000.0f, int seconds = 1) {
    std::vector<float> v(static_cast<size_t>(rate) * static_cast<size_t>(seconds));
    for (size_t i = 0; i < v.size(); ++i)
        v[i] = amp * std::sin(2.0f * 3.14159265f * freq * static_cast<float>(i) / rate);
    return v;
}
} // namespace

TEST(ToneDetect, FindsOneKhzSine) {
    EXPECT_NEAR(toneLevelDb(sine(1000.0f, 0.5f), 48000.0f, 1000.0f), -6.02f, 0.5f);
}

TEST(ToneDetect, SilenceIsFloor) {
    EXPECT_TRUE(toneLevelDb(std::vector<float>(48000, 0.0f), 48000.0f, 1000.0f) <= -100.0f);
}

TEST(ToneDetect, OtherToneIsRejected) {
    const float wanted = toneLevelDb(sine(1000.0f, 0.5f), 48000.0f, 1000.0f);
    const float other = toneLevelDb(sine(2300.0f, 0.5f), 48000.0f, 1000.0f);
    EXPECT_TRUE(other <= wanted - 30.0f);
}
