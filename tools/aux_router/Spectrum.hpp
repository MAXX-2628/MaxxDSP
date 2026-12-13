#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstddef>
#include <numbers>
#include <vector>

namespace maxxdsp::tools {

constexpr size_t kSpectrumBands = 64;
constexpr size_t kFftSize = 4096;   // ~85 ms at 48 kHz: 11.7 Hz bins, fine enough to tell bass notes apart
constexpr size_t kTapSize = 16384;  // power of two, a few times kFftSize

// The display axis: 64 bands, log-spaced from 20 Hz to 20 kHz.
inline float bandPosition(float hz) {   // 0..1 along the axis
    return std::clamp(std::log(std::max(hz, 1.0f) / 20.0f) / std::log(1000.0f), 0.0f, 1.0f);
}
inline size_t bandForFreq(float hz) {
    return std::min(kSpectrumBands - 1, static_cast<size_t>(bandPosition(hz) * static_cast<float>(kSpectrumBands)));
}
inline float bandLowHz(size_t i) { return 20.0f * std::pow(1000.0f, static_cast<float>(i) / static_cast<float>(kSpectrumBands)); }
inline float bandCenterHz(size_t i) { return 20.0f * std::pow(1000.0f, (static_cast<float>(i) + 0.5f) / static_cast<float>(kSpectrumBands)); }

// The last few thousand input samples as mono, written by the audio thread and read by the window.
// One writer, one reader; the reader may see a block half old, half new, which a display does not mind.
class SampleTap {
public:
    void push(const float* stereo, size_t frames) {
        const size_t w = written_.load(std::memory_order_relaxed);
        const size_t skip = frames > kTapSize ? frames - kTapSize : 0;   // older than the ring anyway
        for (size_t f = skip; f < frames; ++f)
            buf_[(w + f) & (kTapSize - 1)].store(0.5f * (stereo[2 * f] + stereo[2 * f + 1]), std::memory_order_relaxed);
        written_.store(w + frames, std::memory_order_release);
    }
    // The newest n samples (n <= kTapSize), oldest first; missing history reads as silence.
    void readLatest(float* dst, size_t n) const {
        const size_t w = written_.load(std::memory_order_acquire);
        for (size_t i = 0; i < n; ++i) {
            dst[i] = (w + i < n) ? 0.0f : buf_[(w - n + i) & (kTapSize - 1)].load(std::memory_order_relaxed);
        }
    }

private:
    std::array<std::atomic<float>, kTapSize> buf_{};
    std::atomic<size_t> written_{0};
};

// Turns kFftSize mono samples into 64 smoothed bar levels (0..1) plus slowly falling peak caps.
class SpectrumAnalyzer {
public:
    explicit SpectrumAnalyzer(float sampleRate = 48000.0f) : sr_(sampleRate) {
        constexpr double pi = std::numbers::pi;
        for (size_t i = 0; i < kFftSize; ++i) window_[i] = static_cast<float>(0.5 - 0.5 * std::cos(2.0 * pi * static_cast<double>(i) / static_cast<double>(kFftSize)));
        for (size_t i = 0; i < kFftSize / 2; ++i) {
            cos_[i] = static_cast<float>(std::cos(2.0 * pi * static_cast<double>(i) / static_cast<double>(kFftSize)));
            sin_[i] = static_cast<float>(-std::sin(2.0 * pi * static_cast<double>(i) / static_cast<double>(kFftSize)));
        }
        for (size_t i = 0; i < kFftSize; ++i) {   // bit-reversed index for the in-place FFT
            size_t r = 0;
            for (size_t b = 1, v = i; b < kFftSize; b <<= 1, v >>= 1) r = (r << 1) | (v & 1);
            rev_[i] = r;
        }
    }
    void setSampleRate(float sr) { if (sr > 8000.0f) sr_ = sr; }

    void process(const float* x) {
        for (size_t i = 0; i < kFftSize; ++i) { re_[rev_[i]] = x[i] * window_[i]; im_[rev_[i]] = 0.0f; }
        for (size_t len = 2; len <= kFftSize; len <<= 1) {
            const size_t half = len / 2, step = kFftSize / len;
            for (size_t i = 0; i < kFftSize; i += len) {
                for (size_t k = 0; k < half; ++k) {
                    const float wr = cos_[k * step], wi = sin_[k * step];
                    const size_t a = i + k, b = a + half;
                    const float tr = re_[b] * wr - im_[b] * wi, ti = re_[b] * wi + im_[b] * wr;
                    re_[b] = re_[a] - tr; im_[b] = im_[a] - ti;
                    re_[a] += tr; im_[a] += ti;
                }
            }
        }
        const float binHz = sr_ / static_cast<float>(kFftSize);
        const auto amp = [&](size_t k) { return std::sqrt(re_[k] * re_[k] + im_[k] * im_[k]) * 4.0f / static_cast<float>(kFftSize); };   // a full-scale sine reads 1.0
        for (size_t i = 0; i < kSpectrumBands; ++i) {
            const float lo = bandLowHz(i), hi = bandLowHz(i + 1), c = bandCenterHz(i);
            const size_t k0 = std::max<size_t>(1, static_cast<size_t>(std::ceil(lo / binHz)));
            const size_t k1 = std::min(kFftSize / 2 - 1, static_cast<size_t>(std::floor(hi / binHz)));
            float a = 0.0f;
            if (k0 <= k1) {
                for (size_t k = k0; k <= k1; ++k) a = std::max(a, amp(k));
            } else {   // a narrow low band between two bins: read the spectrum between them
                const float pos = c / binHz;
                const size_t k = std::min(kFftSize / 2 - 2, static_cast<size_t>(pos));
                const float t = std::clamp(pos - static_cast<float>(k), 0.0f, 1.0f);
                a = amp(k) * (1.0f - t) + amp(k + 1) * t;
            }
            // +3 dB per octave so pink noise reads flat; capped at +6 dB so the noise floor at 16 kHz stays dark.
            const float tilt = std::min(6.0f, 3.0f * std::log2(c / 1000.0f));
            const float db = 20.0f * std::log10(std::max(a, 1e-9f)) + tilt;
            const float target = std::clamp((db + 80.0f) / 80.0f, 0.0f, 1.0f);
            float& l = levels_[i];
            l += (target - l) * (target > l ? 0.55f : 0.10f);
            if (l < 0.002f) l = 0.0f;
            peaks_[i] = std::max(l, peaks_[i] - 0.012f);
        }
    }
    const std::array<float, kSpectrumBands>& levels() const { return levels_; }
    const std::array<float, kSpectrumBands>& peaks() const { return peaks_; }

private:
    float sr_;
    std::array<float, kFftSize> window_{}, re_{}, im_{};
    std::array<float, kFftSize / 2> cos_{}, sin_{};
    std::array<size_t, kFftSize> rev_{};
    std::array<float, kSpectrumBands> levels_{}, peaks_{};
};

} // namespace maxxdsp::tools
