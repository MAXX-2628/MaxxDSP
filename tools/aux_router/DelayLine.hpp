#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <vector>

namespace maxxdsp::tools {

// ms -> frames at the given rate (never negative).
inline size_t delayMsToFrames(float ms, float sampleRate) {
    if (!(ms > 0.0f) || !(sampleRate > 0.0f)) return 0;
    return static_cast<size_t>(std::lround(static_cast<double>(ms) * static_cast<double>(sampleRate) / 1000.0));
}

// A stereo delay of 0..maxFrames frames, applied in place. A change of delay is faded in over kFade frames
// (two taps, old and new, cross-mixed) so moving the slider while music plays does not click.
// A settled delay of 0 returns the input unchanged. Not thread-safe: use from the audio thread only.
class DelayLine {
public:
    static constexpr size_t kFade = 256;

    void configure(size_t maxFrames) {
        max_ = maxFrames;
        cap_ = maxFrames + 1;
        buf_.assign(cap_ * 2, 0.0f);
        w_ = 0;
        from_ = to_ = 0;
        fadePos_ = kFade;
    }

    void setDelayFrames(size_t n) {
        n = std::min(n, max_);
        if (n == to_) return;
        from_ = to_;   // shortcut: a change that interrupts a fade starts from the previous target, not the blend
        to_ = n;
        fadePos_ = 0;
    }

    size_t delayFrames() const { return to_; }

    void process(float* io, size_t frames) {
        if (cap_ == 0) return;
        for (size_t f = 0; f < frames; ++f) {
            buf_[w_ * 2] = io[f * 2];
            buf_[w_ * 2 + 1] = io[f * 2 + 1];
            if (fadePos_ >= kFade) {
                if (to_ != 0) {
                    const size_t r = at(to_);
                    io[f * 2] = buf_[r * 2];
                    io[f * 2 + 1] = buf_[r * 2 + 1];
                }
            } else {
                const float t = static_cast<float>(fadePos_) / static_cast<float>(kFade);
                const size_t a = at(from_), b = at(to_);
                io[f * 2] = buf_[a * 2] * (1.0f - t) + buf_[b * 2] * t;
                io[f * 2 + 1] = buf_[a * 2 + 1] * (1.0f - t) + buf_[b * 2 + 1] * t;
                ++fadePos_;
            }
            w_ = (w_ + 1) % cap_;
        }
    }

private:
    size_t at(size_t delay) const { return (w_ + cap_ - delay) % cap_; }   // frame written `delay` frames ago

    std::vector<float> buf_;
    size_t max_ = 0, cap_ = 0, w_ = 0, from_ = 0, to_ = 0, fadePos_ = kFade;
};

} // namespace maxxdsp::tools
