#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/DelayMeasure.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <random>
#include <string>
#include <vector>

using namespace maxxdsp::tools;

namespace {
void put(std::vector<float>& rec, const std::vector<float>& tmpl, size_t start, float gain = 1.0f) {
    for (size_t i = 0; i < tmpl.size() && start + i < rec.size(); ++i) rec[start + i] += tmpl[i] * gain;
}

// Six sweeps the way Measure plays them: AUX 1 at 0.5 s, AUX 2 0.4 s later (+ lateMs), repeated every 0.8 s.
std::vector<size_t> sixStarts(float rate, float lateMs) {
    std::vector<size_t> s;
    for (int k = 0; k < 3; ++k) {
        s.push_back(static_cast<size_t>((0.5 + 0.8 * k) * rate));
        s.push_back(static_cast<size_t>(std::llround((0.9 + 0.8 * k) * rate + lateMs * rate / 1000.0)));
    }
    return s;
}

std::vector<float> recording(float rate, const std::vector<size_t>& starts, float noiseSigma, unsigned seed = 5) {
    const auto sweep = makeSweep(rate);
    std::vector<float> rec(static_cast<size_t>(4.0f * rate), 0.0f);
    std::mt19937 rng(seed);
    std::normal_distribution<float> n(0.0f, noiseSigma);
    for (auto& x : rec) x = n(rng);
    for (size_t i = 0; i < starts.size(); ++i) put(rec, i % 2 == 0 ? sweep : makeSweep(rate, true), starts[i]);   // AUX 1 rises, AUX 2 falls
    return rec;
}

// What `fill` should have produced for a template at each of `starts` (absolute frame), length n.
std::vector<float> expectedTrain(const std::vector<float>& tmpl, float gain, const std::vector<size_t>& starts, size_t n) {
    std::vector<float> e(n, 0.0f);
    for (size_t s : starts)
        for (size_t i = 0; i < tmpl.size() && s + i < n; ++i) e[s + i] = tmpl[i] * gain;
    return e;
}

struct Rendered { std::vector<float> a1, a2; };
Rendered render(ClickSequencer& seq, size_t frames, size_t block) {
    Rendered r;
    r.a1.reserve(frames); r.a2.reserve(frames);
    std::vector<float> b1(block * 2), b2(block * 2);
    for (size_t f = 0; f < frames; f += block) {
        seq.fill(b1.data(), b2.data(), block);
        for (size_t i = 0; i < block; ++i) {
            EXPECT_EQ(b1[i * 2], b1[i * 2 + 1]);   // both channels carry the same click
            r.a1.push_back(b1[i * 2]); r.a2.push_back(b2[i * 2]);
        }
    }
    return r;
}
std::optional<std::vector<size_t>> train(const std::vector<float>& rec, float rate) {
    return locateClickTrain(rec, makeSweep(rate), makeSweep(rate, true), rate, 400.0f);
}
} // namespace

TEST(DelayMeasure, ClickAndSweepShape) {
    const auto c = makeClick(48000.0f);
    EXPECT_EQ(c.size(), static_cast<size_t>(240));   // 5 ms
    float peak = 0.0f;
    for (float v : c) peak = std::max(peak, std::fabs(v));
    EXPECT_TRUE(peak > 0.45f && peak <= 0.5f);
    EXPECT_TRUE(std::fabs(c.front()) < 0.01f && std::fabs(c.back()) < 0.01f);
    EXPECT_EQ(makeClick(96000.0f).size(), static_cast<size_t>(480));
    const auto s = makeSweep(48000.0f);
    EXPECT_EQ(s.size(), static_cast<size_t>(960));   // 20 ms
    float sp = 0.0f;
    for (float v : s) sp = std::max(sp, std::fabs(v));
    EXPECT_TRUE(sp > 0.45f && sp <= 0.5f);
}

TEST(DelayMeasure, AlignRule) {
    auto a = alignDelays(0.0f, 18.0f);
    EXPECT_TRUE(a.has_value());
    EXPECT_NEAR(a->aux1Ms, 18.0f, 1e-4f);
    EXPECT_NEAR(a->aux2Ms, 0.0f, 1e-4f);
    a = alignDelays(25.0f, 5.0f);
    EXPECT_TRUE(a.has_value());
    EXPECT_NEAR(a->aux1Ms, 0.0f, 1e-4f);
    EXPECT_NEAR(a->aux2Ms, 20.0f, 1e-4f);
    a = alignDelays(10.0f, 10.0f);
    EXPECT_TRUE(a.has_value());
    EXPECT_NEAR(a->aux1Ms, 0.0f, 1e-4f);
    EXPECT_NEAR(a->aux2Ms, 0.0f, 1e-4f);
    EXPECT_FALSE(alignDelays(0.0f, 150.0f).has_value());
}

TEST(DelayMeasure, TestPatternBeats) {
    auto seq = ClickSequencer::testPattern(48000.0f);
    EXPECT_TRUE(seq.active());
    EXPECT_FALSE(seq.isMeasure());
    const size_t beat = 24000, n = 6 * beat;   // beats: AUX1, AUX2, both, then the same again
    const auto r = render(seq, n, 480);
    const auto click = makeClick(48000.0f);
    EXPECT_TRUE(r.a1 == expectedTrain(click, ClickSequencer::kClickGain, {0, 2 * beat, 3 * beat, 5 * beat}, n));
    EXPECT_TRUE(r.a2 == expectedTrain(click, ClickSequencer::kClickGain, {1 * beat, 2 * beat, 4 * beat, 5 * beat}, n));
    EXPECT_FALSE(seq.finished());
    EXPECT_TRUE(seq.active());
}

TEST(DelayMeasure, MeasurePatternBeats) {
    auto seq = ClickSequencer::measurePattern(48000.0f);
    EXPECT_TRUE(seq.isMeasure());
    const size_t lead = 14400, beat = 19200, total = 158400;   // 0.3 s lead-in, 0.4 s beats, 3.3 s in all
    auto r = render(seq, 3 * 48000, 480);                      // 3.0 s: still running
    EXPECT_FALSE(seq.finished());
    EXPECT_TRUE(seq.active());
    auto rest = render(seq, total - 3 * 48000, 480);           // the remaining 0.3 s
    EXPECT_TRUE(seq.finished());
    EXPECT_FALSE(seq.active());
    r.a1.insert(r.a1.end(), rest.a1.begin(), rest.a1.end());
    r.a2.insert(r.a2.end(), rest.a2.begin(), rest.a2.end());
    const auto sweep = makeSweep(48000.0f);   // Measure plays the longer sweep, louder than the ear-test tick
    EXPECT_TRUE(r.a1 == expectedTrain(sweep, ClickSequencer::kMeasureGain, {lead, lead + 2 * beat, lead + 4 * beat}, total));
    EXPECT_TRUE(r.a2 == expectedTrain(makeSweep(48000.0f, true), ClickSequencer::kMeasureGain, {lead + beat, lead + 3 * beat, lead + 5 * beat}, total));
}

TEST(DelayMeasure, LocatesTrainInNoise) {
    const float rate = 44100.0f;
    const auto starts = sixStarts(rate, 18.0f);
    const auto rec = recording(rate, starts, 0.015f);   // noise about 30 dB under the sweep peak
    const auto found = train(rec, rate);
    EXPECT_TRUE(found.has_value());
    EXPECT_EQ(found->size(), static_cast<size_t>(6));
    for (size_t i = 0; i < 6; ++i) {
        EXPECT_TRUE(std::llabs(static_cast<long long>((*found)[i]) - static_cast<long long>(starts[i])) <= 1);
    }
}

TEST(DelayMeasure, FindsTheTrainAmongSpuriousMatches) {
    const float rate = 48000.0f;
    const auto sweep = makeSweep(rate);
    const auto starts = sixStarts(rate, 18.0f);
    auto rec = recording(rate, starts, 0.01f);
    // Strangers that look just like the sweep: a door slam, a notification chime, somebody clapping.
    // 0.12 s sits exactly one beat before the first rising sweep, where a mix-up of the two outputs would want one.
    const auto falling = makeSweep(rate, true);
    put(rec, sweep, static_cast<size_t>(0.12f * rate), 1.2f);
    put(rec, falling, static_cast<size_t>(1.37f * rate), 1.2f);
    put(rec, sweep, static_cast<size_t>(1.62f * rate), 1.2f);
    put(rec, falling, static_cast<size_t>(3.3f * rate), 1.2f);
    const auto found = train(rec, rate);
    EXPECT_TRUE(found.has_value());
    for (size_t i = 0; i < 6; ++i) EXPECT_TRUE(std::llabs(static_cast<long long>((*found)[i]) - static_cast<long long>(starts[i])) <= 1);
}

TEST(DelayMeasure, HighPassRemovesHum) {
    const float rate = 48000.0f;
    const auto starts = sixStarts(rate, 18.0f);
    auto rec = recording(rate, starts, 0.01f);
    for (size_t i = 0; i < rec.size(); ++i)   // loud 50 Hz mains hum and its 3rd harmonic, 10 times the sweep
        rec[i] += 5.0f * std::sin(2.0f * std::numbers::pi_v<float> * 50.0f * static_cast<float>(i) / rate) +
                  2.0f * std::sin(2.0f * std::numbers::pi_v<float> * 150.0f * static_cast<float>(i) / rate);
    const auto found = train(highPassed(rec, rate, 500.0f), rate);
    EXPECT_TRUE(found.has_value());
    for (size_t i = 0; i < 6; ++i) EXPECT_TRUE(std::llabs(static_cast<long long>((*found)[i]) - static_cast<long long>(starts[i])) <= 2);
}

TEST(DelayMeasure, RejectsNoiseAndBrokenTrains) {
    const float rate = 44100.0f;
    EXPECT_FALSE(train(recording(rate, {}, 0.1f), rate).has_value());   // nothing but noise
    auto five = sixStarts(rate, 18.0f);
    five.pop_back();
    EXPECT_FALSE(train(recording(rate, five, 0.015f), rate).has_value());   // one missing
    auto odd = sixStarts(rate, 18.0f);
    odd[5] += static_cast<size_t>(0.010f * rate);   // the last AUX 2 sweep is 10 ms off its rhythm
    EXPECT_FALSE(train(recording(rate, odd, 0.015f), rate).has_value());
}

TEST(DelayMeasure, DifferenceMs) {
    const float rate = 44100.0f;
    auto late = train(recording(rate, sixStarts(rate, 18.0f), 0.015f), rate);
    EXPECT_TRUE(late.has_value());
    auto d = latencyDifferenceMs(*late, rate, 400.0f);
    EXPECT_TRUE(d.has_value());
    EXPECT_NEAR(*d, 18.0f, 0.1f);
    auto early = train(recording(rate, sixStarts(rate, -12.0f), 0.015f), rate);
    EXPECT_TRUE(early.has_value());
    d = latencyDifferenceMs(*early, rate, 400.0f);
    EXPECT_TRUE(d.has_value());
    EXPECT_NEAR(*d, -12.0f, 0.1f);
    // Hand-made arrivals: one pair strays by 10 ms from the others, or the count is odd.
    EXPECT_FALSE(latencyDifferenceMs({0, 17640 + 441, 35280, 52920 + 441, 70560, 88200 + 882}, rate, 400.0f).has_value());
    EXPECT_FALSE(latencyDifferenceMs({10, 20, 30}, rate, 400.0f).has_value());
}

TEST(DelayMeasure, Message) {
    const std::string m = alignmentMessage({18.0f, 0.0f}, true);
    EXPECT_TRUE(m.find("AUX 1") != std::string::npos);
    EXPECT_TRUE(m.find("18") != std::string::npos);
    EXPECT_TRUE(alignmentMessage({0.0f, 0.0f}, true).find("line up") != std::string::npos);
}
