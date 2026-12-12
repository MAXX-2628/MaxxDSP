#pragma once

#include <vector>
#include <cmath>
#include <algorithm>
#include <cstdint>

namespace maxxdsp::audio {

/**
 * High-performance real-time fractional audio resampler with 4-point Catmull-Rom
 * cubic interpolation and dynamic drift compensation.
 * Supports arbitrary sample rates (e.g. 48000 Hz -> 192000 Hz, 44100 Hz -> 48000 Hz, etc.)
 */
class FractionalResampler {
public:
    FractionalResampler() = default;

    void configure(uint32_t inSampleRate, uint32_t outSampleRate, uint32_t channels = 2) {
        m_inRate = inSampleRate > 0 ? inSampleRate : 48000;
        m_outRate = outSampleRate > 0 ? outSampleRate : 48000;
        m_channels = channels > 0 ? channels : 2;
        m_ratio = static_cast<double>(m_inRate) / static_cast<double>(m_outRate);
        m_phase = 0.0;

        // 4 frames of history per channel for cubic interpolation
        m_history.assign(4 * m_channels, 0.0f);
    }

    [[nodiscard]] double getRatio() const noexcept {
        return m_ratio;
    }

    [[nodiscard]] uint32_t getInputRate() const noexcept {
        return m_inRate;
    }

    [[nodiscard]] uint32_t getOutputRate() const noexcept {
        return m_outRate;
    }

    void reset() {
        m_phase = 0.0;
        std::fill(m_history.begin(), m_history.end(), 0.0f);
    }

    /**
     * Resample an interleaved input block to an interleaved output block.
     * @param in Interleaved input audio
     * @param inFrames Number of input frames
     * @param out Interleaved output audio buffer
     * @param outFrames Number of output frames to generate
     * @param driftAdjustment Fine ratio trim (-0.05 to +0.05) to sync clock drift
     * @return Number of input frames consumed by the resampler.
     */
    size_t process(const float* in, size_t inFrames, float* out, size_t outFrames, double driftAdjustment = 0.0) {
        if (!in || !out || inFrames == 0 || outFrames == 0) return 0;

        // If sample rates match exactly and no drift adjustment, direct copy
        const bool passthrough = (m_inRate == m_outRate && std::abs(driftAdjustment) < 1.0e-7);
        if (passthrough) {
            const size_t copyFrames = std::min(inFrames, outFrames);
            std::copy_n(in, copyFrames * m_channels, out);
            if (outFrames > copyFrames) {
                std::fill_n(out + copyFrames * m_channels, (outFrames - copyFrames) * m_channels, 0.0f);
            }
            // Skip interpolation but still fall through so history stays continuous for when drift trim kicks in.
            m_phase = static_cast<double>(copyFrames);
        }

        const double step = m_ratio * (1.0 + driftAdjustment);

        // Helper lambda to fetch sample at frame index (handling history)
        auto getSample = [&](int frameIdx, uint32_t ch) -> float {
            if (frameIdx < 0) {
                int histIdx = 4 + frameIdx;
                if (histIdx >= 0 && histIdx < 4) {
                    return m_history[histIdx * m_channels + ch];
                }
                return 0.0f;
            }
            if (frameIdx >= static_cast<int>(inFrames)) {
                return in[(inFrames - 1) * m_channels + ch];
            }
            return in[frameIdx * m_channels + ch];
        };

        const size_t renderFrames = passthrough ? 0 : outFrames;
        for (size_t outF = 0; outF < renderFrames; ++outF) {
            const int inBase = static_cast<int>(std::floor(m_phase));
            const float frac = static_cast<float>(m_phase - inBase);

            for (uint32_t ch = 0; ch < m_channels; ++ch) {
                const float y0 = getSample(inBase - 1, ch);
                const float y1 = getSample(inBase + 0, ch);
                const float y2 = getSample(inBase + 1, ch);
                const float y3 = getSample(inBase + 2, ch);

                // 4-point Catmull-Rom cubic spline interpolation
                const float a0 = -0.5f * y0 + 1.5f * y1 - 1.5f * y2 + 0.5f * y3;
                const float a1 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
                const float a2 = -0.5f * y0 + 0.5f * y2;
                const float a3 = y1;

                out[outF * m_channels + ch] = ((a0 * frac + a1) * frac + a2) * frac + a3;
            }

            m_phase += step;
        }

        // Exact number of integer input frames consumed
        const size_t inFramesConsumed = static_cast<size_t>(std::max(0.0, std::floor(m_phase)));
        m_phase -= static_cast<double>(inFramesConsumed);

        // Save last 4 frames ending at inFramesConsumed - 1 into history for next block
        for (int h = 0; h < 4; ++h) {
            int srcFrame = static_cast<int>(inFramesConsumed) - 4 + h;
            for (uint32_t ch = 0; ch < m_channels; ++ch) {
                m_history[h * m_channels + ch] = getSample(srcFrame, ch);
            }
        }

        return inFramesConsumed;
    }

private:
    uint32_t m_inRate = 48000;
    uint32_t m_outRate = 48000;
    uint32_t m_channels = 2;
    double m_ratio = 1.0;
    double m_phase = 0.0;
    std::vector<float> m_history;
};

} // namespace maxxdsp::audio
