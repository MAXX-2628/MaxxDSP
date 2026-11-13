#pragma once

#include <cmath>
#include <algorithm>
#include <cstdint>

namespace maxxdsp::dsp {

class PeakLimiter {
public:
    PeakLimiter() = default;

    void configure(float sampleRate, float thresholdDb = -0.1f, float attackMs = 0.0f, float releaseMs = 50.0f) {
        m_sampleRate = sampleRate;
        m_thresholdLinear = std::pow(10.0f, thresholdDb / 20.0f);
        m_instantAttack = (attackMs <= 0.001f);
        if (!m_instantAttack) {
            m_attackCoeff = std::exp(-1.0f / (attackMs * 0.001f * sampleRate));
        } else {
            m_attackCoeff = 0.0f;
        }
        m_releaseCoeff = std::exp(-1.0f / (releaseMs * 0.001f * sampleRate));
        m_envelope = 0.0f;
    }

    void reset() noexcept {
        m_envelope = 0.0f;
    }

    [[nodiscard]] inline float processSample(float in) noexcept {
        const float absIn = std::abs(in);

        // Instantaneous attack captures fast peaks immediately (brickwall behavior)
        if (m_instantAttack) {
            if (absIn > m_envelope) {
                m_envelope = absIn;
            } else {
                m_envelope = absIn + m_releaseCoeff * (m_envelope - absIn);
            }
        } else {
            if (absIn > m_envelope) {
                m_envelope = absIn + m_attackCoeff * (m_envelope - absIn);
            } else {
                m_envelope = absIn + m_releaseCoeff * (m_envelope - absIn);
            }
        }

        float gain = 1.0f;
        if (m_envelope > m_thresholdLinear && m_envelope > 1.0e-6f) {
            gain = m_thresholdLinear / m_envelope;
        }

        return in * gain;
    }

    void processBlock(float* data, size_t count) noexcept {
        for (size_t i = 0; i < count; ++i) {
            data[i] = processSample(data[i]);
        }
    }

    [[nodiscard]] float currentGainReductionDb() const noexcept {
        if (m_envelope > m_thresholdLinear && m_envelope > 1.0e-6f) {
            return 20.0f * std::log10(m_thresholdLinear / m_envelope);
        }
        return 0.0f;
    }

private:
    float m_sampleRate = 48000.0f;
    float m_thresholdLinear = 0.98855f;
    bool m_instantAttack = true;
    float m_attackCoeff = 0.0f;
    float m_releaseCoeff = 0.0f;
    float m_envelope = 0.0f;
};

} // namespace maxxdsp::dsp
