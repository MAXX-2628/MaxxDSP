#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/DelayMeasure.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <string>
#include <vector>

using namespace maxxdsp::tools;

namespace {
void put(std::vector<float>& rec, const std::vector<float>& click, size_t start) {
    for (size_t i = 0; i < click.size() && start + i < rec.size(); ++i) rec[start + i] += click[i];
}

// Six clicks the way Measure plays them: AUX 1 at 0.5 s, AUX 2 0.4 s later (+ lateMs), repeated every 0.8 s.
std::vector<size_t> sixStarts(float rate, float lateMs) {
    std::vector<size_t> s;
    for (int k = 0; k < 3; ++k) {
        s.push_back(static_cast<size_t>((0.5 + 0.8 * k) * rate));
        s.push_back(static_cast<size_t>(std::llround((0.9 + 0.8 * k) * rate + lateMs * rate / 1000.0)));
    }
    return s;
}

std::vector<float> recording(float rate, const std::vector<size_t>& starts, float noisePeak, unsigned seed = 5) {
    const auto click = makeClick(rate);
    std::vector<float> rec(static_cast<size_t>(4.0f * rate), 0.0f);
    std::mt19937 rng(seed);
    std::normal_distribution<float> n(0.0f, noisePeak);
    for (auto& x : rec) x = n(rng);
    for (size_t s : starts) put(rec, click, s);
    return rec;
}

// What `fill` should have produced for a click at each of `starts` (absolute frame), length n.
std::vector<float> expectedTrain(const std::vector<float>& click, float gain, const std::vector<size_t>& starts, size_t n) {
    std::vector<float> e(n, 0.0f);
    for (size_t s : starts)
        for (size_t i = 0; i < click.size() && s + i < n; ++i) e[s + i] = click[i] * gain;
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
} // namespace

TEST(DelayMeasure, ClickShape) {
    const auto c = makeClick(48000.0f);
    EXPECT_EQ(c.size(), static_cast<size_t>(240));
    float peak = 0.0f;
    for (float v : c) peak = std::max(peak, std::fabs(v));
    EXPECT_TRUE(peak > 0.45f && peak <= 0.5f);
    EXPECT_TRUE(std::fabs(c.front()) < 0.01f && std::fabs(c.back()) < 0.01f);
    EXPECT_EQ(makeClick(96000.0f).size(), static_cast<size_t>(480));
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
    const auto click = makeClick(48000.0f);
    EXPECT_TRUE(r.a1 == expectedTrain(click, ClickSequencer::kClickGain, {lead, lead + 2 * beat, lead + 4 * beat}, total));
    EXPECT_TRUE(r.a2 == expectedTrain(click, ClickSequencer::kClickGain, {lead + beat, lead + 3 * beat, lead + 5 * beat}, total));
}

TEST(DelayMeasure, LocatesClicksInNoise) {
    const float rate = 44100.0f;
    const auto starts = sixStarts(rate, 18.0f);
    const auto rec = recording(rate, starts, 0.015f);   // noise about 30 dB under the click peak
    const auto found = locateClicks(rec, makeClick(rate), 6, static_cast<size_t>(0.2f * rate));
    EXPECT_TRUE(found.has_value());
    EXPECT_EQ(found->size(), static_cast<size_t>(6));
    for (size_t i = 0; i < 6; ++i) {
        EXPECT_TRUE(std::llabs(static_cast<long long>((*found)[i]) - static_cast<long long>(starts[i])) <= 1);
    }
}

TEST(DelayMeasure, RejectsNoiseAndShortTrains) {
    const float rate = 44100.0f;
    const auto click = makeClick(rate);
    EXPECT_FALSE(locateClicks(recording(rate, {}, 0.1f), click, 6, static_cast<size_t>(0.2f * rate)).has_value());
    auto five = sixStarts(rate, 18.0f);
    five.pop_back();
    EXPECT_FALSE(locateClicks(recording(rate, five, 0.015f), click, 6, static_cast<size_t>(0.2f * rate)).has_value());
}

TEST(DelayMeasure, DifferenceMs) {
    const float rate = 44100.0f;
    const auto click = makeClick(rate);
    const size_t gap = static_cast<size_t>(0.2f * rate);
    auto late = locateClicks(recording(rate, sixStarts(rate, 18.0f), 0.015f), click, 6, gap);
    EXPECT_TRUE(late.has_value());
    auto d = latencyDifferenceMs(*late, rate, 400.0f);
    EXPECT_TRUE(d.has_value());
    EXPECT_NEAR(*d, 18.0f, 0.1f);
    auto early = locateClicks(recording(rate, sixStarts(rate, -12.0f), 0.015f), click, 6, gap);
    EXPECT_TRUE(early.has_value());
    d = latencyDifferenceMs(*early, rate, 400.0f);
    EXPECT_TRUE(d.has_value());
    EXPECT_NEAR(*d, -12.0f, 0.1f);
    auto starts = sixStarts(rate, 18.0f);
    starts[5] += static_cast<size_t>(0.010f * rate);   // one pair disagrees by 10 ms
    auto odd = locateClicks(recording(rate, starts, 0.015f), click, 6, gap);
    EXPECT_TRUE(odd.has_value());
    EXPECT_FALSE(latencyDifferenceMs(*odd, rate, 400.0f).has_value());
    EXPECT_FALSE(latencyDifferenceMs({10, 20, 30}, rate, 400.0f).has_value());   // odd count
}

TEST(DelayMeasure, Message) {
    const std::string m = alignmentMessage({18.0f, 0.0f}, true);
    EXPECT_TRUE(m.find("AUX 1") != std::string::npos);
    EXPECT_TRUE(m.find("18") != std::string::npos);
    EXPECT_TRUE(alignmentMessage({0.0f, 0.0f}, true).find("line up") != std::string::npos);
}
