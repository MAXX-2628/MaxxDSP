#include "../framework/TestFramework.hpp"
#include "../../tools/aux_router/DelayLine.hpp"

#include <cmath>
#include <numbers>
#include <random>
#include <vector>

using namespace maxxdsp::tools;

namespace {
// Runs `in` (interleaved stereo) through the line in blocks of `block` frames.
std::vector<float> run(DelayLine& d, const std::vector<float>& in, size_t block) {
    std::vector<float> out = in;
    const size_t frames = in.size() / 2;
    for (size_t f = 0; f < frames; f += block) {
        d.process(out.data() + f * 2, std::min(block, frames - f));
    }
    return out;
}
} // namespace

TEST(DelayLine, ZeroDelayIsBitExact) {
    DelayLine d;
    d.configure(4800);
    std::mt19937 rng(7);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    std::vector<float> in(2 * 3000);
    for (auto& s : in) s = u(rng);
    const auto out = run(d, in, 480);
    EXPECT_TRUE(out == in);
}

TEST(DelayLine, DelaysByExactFrames) {
    DelayLine d;
    d.configure(4800);
    d.setDelayFrames(100);
    std::vector<float> settle(2 * 1024, 0.0f);
    run(d, settle, 256);   // let the crossfade to the new delay finish
    std::vector<float> in(2 * 1000, 0.0f);
    in[0] = 1.0f; in[1] = 1.0f;
    const auto out = run(d, in, 1000);
    for (size_t f = 0; f < 1000; ++f) {
        const float want = f == 100 ? 1.0f : 0.0f;
        EXPECT_NEAR(out[f * 2], want, 1e-6f);
        EXPECT_NEAR(out[f * 2 + 1], want, 1e-6f);
    }
}

TEST(DelayLine, BlockSizeDoesNotMatter) {
    std::mt19937 rng(11);
    std::uniform_real_distribution<float> u(-1.0f, 1.0f);
    std::vector<float> in(2 * 5000);
    for (auto& s : in) s = u(rng);
    DelayLine a, b;
    a.configure(4800); b.configure(4800);
    a.setDelayFrames(333); b.setDelayFrames(333);
    EXPECT_TRUE(run(a, in, 64) == run(b, in, 1000));
}

TEST(DelayLine, ChangeCrossfades) {
    DelayLine d;
    d.configure(4800);
    std::vector<float> in(2 * 4000);
    for (size_t f = 0; f < 4000; ++f) {
        const float v = 0.5f * std::sin(2.0f * std::numbers::pi_v<float> * 1000.0f * static_cast<float>(f) / 48000.0f);
        in[f * 2] = v; in[f * 2 + 1] = v;
    }
    std::vector<float> out = in;
    d.process(out.data(), 2000);
    d.setDelayFrames(200);   // mid-stream
    d.process(out.data() + 2000 * 2, 2000);
    float worst = 0.0f;
    for (size_t f = 1; f < 4000; ++f) worst = std::max(worst, std::fabs(out[f * 2] - out[(f - 1) * 2]));
    EXPECT_TRUE(worst < 0.2f);   // a hard switch would jump by up to 1.0
}

TEST(DelayLine, ClampsToMax) {
    DelayLine d;
    d.configure(4800);
    d.setDelayFrames(1000000);
    EXPECT_EQ(d.delayFrames(), static_cast<size_t>(4800));
}

TEST(DelayLine, Fits100MsAt192k) {
    const size_t maxFrames = delayMsToFrames(100.0f, 192000.0f);
    EXPECT_EQ(maxFrames, static_cast<size_t>(19200));
    DelayLine d;
    d.configure(maxFrames);
    d.setDelayFrames(19200);
    std::vector<float> settle(2 * 1024, 0.0f);
    run(d, settle, 512);
    std::vector<float> in(2 * 20000, 0.0f);
    in[0] = 1.0f;
    const auto out = run(d, in, 2000);
    EXPECT_NEAR(out[19200 * 2], 1.0f, 1e-6f);
    EXPECT_NEAR(out[19199 * 2], 0.0f, 1e-6f);
}

TEST(DelayLine, MsToFrames) {
    EXPECT_EQ(delayMsToFrames(18.0f, 48000.0f), static_cast<size_t>(864));
    EXPECT_EQ(delayMsToFrames(-3.0f, 48000.0f), static_cast<size_t>(0));
}
