#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/Spectrum.hpp"

#include <array>
#include <cmath>
#include <numbers>
#include <vector>

using namespace maxxdsp::tools;

namespace {
std::vector<float> sine(float hz, float amp, float sr, size_t n = kFftSize) {
    std::vector<float> v(n);
    for (size_t i = 0; i < n; ++i) v[i] = amp * std::sin(2.0f * std::numbers::pi_v<float> * hz * static_cast<float>(i) / sr);
    return v;
}
size_t loudest(const std::array<float, kSpectrumBands>& l) {
    size_t b = 0;
    for (size_t i = 1; i < l.size(); ++i) if (l[i] > l[b]) b = i;
    return b;
}
// Runs the analyzer long enough for the smoothing to settle.
void settle(SpectrumAnalyzer& a, const std::vector<float>& x) { for (int i = 0; i < 40; ++i) a.process(x.data()); }
}

TEST(Spectrum, BandAxisIsLogarithmicFrom20HzTo20kHz) {
    EXPECT_NEAR(bandPosition(20.0f), 0.0f, 1e-5f);
    EXPECT_NEAR(bandPosition(20000.0f), 1.0f, 1e-5f);
    EXPECT_NEAR(bandPosition(std::sqrt(20.0f * 20000.0f)), 0.5f, 1e-4f);
    EXPECT_NEAR(bandPosition(5.0f), 0.0f, 1e-5f);   // clamped, never negative
    EXPECT_EQ(bandForFreq(20.0f), static_cast<size_t>(0));
    EXPECT_EQ(bandForFreq(20000.0f), kSpectrumBands - 1);
    for (size_t i = 1; i < kSpectrumBands; ++i) EXPECT_TRUE(bandForFreq(bandCenterHz(i)) >= bandForFreq(bandCenterHz(i - 1)));
    for (size_t i = 0; i < kSpectrumBands; ++i) EXPECT_EQ(bandForFreq(bandCenterHz(i)), i);
}

TEST(Spectrum, ASineLightsTheBandItSitsIn) {
    SpectrumAnalyzer a(48000.0f);
    settle(a, sine(1000.0f, 0.5f, 48000.0f));
    EXPECT_EQ(loudest(a.levels()), bandForFreq(1000.0f));
    EXPECT_TRUE(a.levels()[bandForFreq(1000.0f)] > 0.8f);
}

TEST(Spectrum, ALowSineWithNoBinOfItsOwnStillShows) {
    SpectrumAnalyzer a(48000.0f);
    // 60 Hz sits between FFT bins (23 Hz apart), so its bands are filled by interpolation: expect the right region.
    settle(a, sine(60.0f, 0.5f, 48000.0f));
    const size_t got = loudest(a.levels());
    EXPECT_TRUE(bandCenterHz(got) > 40.0f && bandCenterHz(got) < 80.0f);
    EXPECT_TRUE(a.levels()[bandForFreq(60.0f)] > 0.5f);
    EXPECT_TRUE(a.levels()[bandForFreq(1000.0f)] < 0.1f);   // and nothing lights up far away
}

TEST(Spectrum, SilenceShowsNothing) {
    SpectrumAnalyzer a(48000.0f);
    const std::vector<float> z(kFftSize, 0.0f);
    settle(a, z);
    for (float v : a.levels()) EXPECT_NEAR(v, 0.0f, 1e-6f);
    for (float v : a.peaks()) EXPECT_NEAR(v, 0.0f, 1e-6f);
}

TEST(Spectrum, LevelsFallSlowlyAndPeaksHoldThenDrop) {
    SpectrumAnalyzer a(48000.0f);
    settle(a, sine(1000.0f, 0.5f, 48000.0f));
    const size_t b = bandForFreq(1000.0f);
    const float top = a.levels()[b];
    const std::vector<float> z(kFftSize, 0.0f);
    a.process(z.data());
    EXPECT_TRUE(a.levels()[b] < top);                 // falls...
    EXPECT_TRUE(a.levels()[b] > top * 0.5f);          // ...but not instantly
    EXPECT_TRUE(a.peaks()[b] >= a.levels()[b]);       // the cap stays at or above the bar
    for (int i = 0; i < 300; ++i) a.process(z.data());
    EXPECT_NEAR(a.peaks()[b], 0.0f, 1e-3f);           // and eventually drops out
}

TEST(Spectrum, LevelsStayInsideZeroToOne) {
    SpectrumAnalyzer a(44100.0f);
    settle(a, sine(440.0f, 4.0f, 44100.0f));          // far over full scale
    for (float v : a.levels()) EXPECT_TRUE(v >= 0.0f && v <= 1.0f);
    for (float v : a.peaks()) EXPECT_TRUE(v >= 0.0f && v <= 1.0f);
}

TEST(SampleTap, ReturnsTheLatestSamplesAsMonoOldestFirst) {
    SampleTap t;
    std::vector<float> st;                            // stereo frames (L = n, R = n + 2) -> mono n + 1
    for (int n = 0; n < 6; ++n) { st.push_back(static_cast<float>(n)); st.push_back(static_cast<float>(n + 2)); }
    t.push(st.data(), 6);
    float out[4] = {};
    t.readLatest(out, 4);
    EXPECT_NEAR(out[0], 3.0f, 1e-6f);
    EXPECT_NEAR(out[3], 6.0f, 1e-6f);
}

TEST(SampleTap, PadsWithSilenceBeforeEnoughSamplesArrived) {
    SampleTap t;
    const float st[4] = {1.0f, 1.0f, 3.0f, 3.0f};
    t.push(st, 2);
    float out[4] = {9, 9, 9, 9};
    t.readLatest(out, 4);
    EXPECT_NEAR(out[0], 0.0f, 1e-6f);
    EXPECT_NEAR(out[1], 0.0f, 1e-6f);
    EXPECT_NEAR(out[2], 1.0f, 1e-6f);
    EXPECT_NEAR(out[3], 3.0f, 1e-6f);
}

TEST(SampleTap, SurvivesWrappingAndOversizedPushes) {
    SampleTap t;
    std::vector<float> big(2 * 3 * kTapSize);         // three times the ring
    for (size_t i = 0; i < big.size() / 2; ++i) { big[2 * i] = static_cast<float>(i); big[2 * i + 1] = static_cast<float>(i); }
    t.push(big.data(), big.size() / 2);
    float out[2] = {};
    t.readLatest(out, 2);
    EXPECT_NEAR(out[1], static_cast<float>(big.size() / 2 - 1), 1e-3f);
}
