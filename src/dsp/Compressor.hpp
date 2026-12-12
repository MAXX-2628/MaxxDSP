#pragma once

#include <cmath>
#include <algorithm>

namespace maxxdsp::dsp {

class Compressor {
public:
    explicit Compressor(float sampleRate = 48000.0f) noexcept
        : m_sampleRate(sampleRate),
          m_enabled(true),
          m_thresholdDb(-18.0f),
          m_ratio(3.0f),
          m_attackMs(10.0f),
          m_releaseMs(120.0f),
          m_kneeDb(6.0f),
          m_makeupGainDb(2.0f),
          m_envelopeDb(-90.0f),
          m_attackCoeff(0.0f),
          m_releaseCoeff(0.0f),
          m_lastGrDb(0.0f) {
        recompute();
    }

    void configure(float thresholdDb, float ratio, float attackMs, float releaseMs, float kneeDb = 6.0f, float makeupGainDb = 0.0f) noexcept {
        m_thresholdDb = std::clamp(thresholdDb, -50.0f, 0.0f);
        m_ratio = std::clamp(ratio, 1.0f, 20.0f);
        m_attackMs = std::clamp(attackMs, 0.1f, 200.0f);
        m_releaseMs = std::clamp(releaseMs, 5.0f, 1500.0f);
        m_kneeDb = std::clamp(kneeDb, 0.0f, 18.0f);
        m_makeupGainDb = std::clamp(makeupGainDb, 0.0f, 24.0f);
        recompute();
    }

    void setEnabled(bool enabled) noexcept {
        m_enabled = enabled;
    }

    [[nodiscard]] bool isEnabled() const noexcept {
        return m_enabled;
    }

    [[nodiscard]] float getGainReductionDb() const noexcept {
        return m_lastGrDb;
    }

    void recompute() noexcept {
        const float attSamples = std::max(m_attackMs * 0.001f * m_sampleRate, 1.0f);
        const float relSamples = std::max(m_releaseMs * 0.001f * m_sampleRate, 1.0f);
        m_attackCoeff = std::exp(-1.0f / attSamples);
        m_releaseCoeff = std::exp(-1.0f / relSamples);
    }

    void reset() noexcept {
        m_envelopeDb = -90.0f;
        m_lastGrDb = 0.0f;
    }

    [[nodiscard]] inline float processSample(float input) noexcept {
        if (!m_enabled) {
            m_lastGrDb = 0.0f;
            return input;
        }

        return input * computeGain(std::abs(input));
    }

    // Stereo-linked: one detector on the louder channel, the same gain on both, so the image doesn't shift.
    inline void processStereo(float& l, float& r) noexcept {
        if (!m_enabled) {
            m_lastGrDb = 0.0f;
            return;
        }
        const float gain = computeGain(std::max(std::abs(l), std::abs(r)));
        l *= gain;
        r *= gain;
    }

    void processBlock(float* buffer, size_t numSamples) noexcept {
        if (!m_enabled || !buffer) return;
        for (size_t i = 0; i < numSamples; ++i) {
            buffer[i] = processSample(buffer[i]);
        }
    }

private:
    // Envelope follower + soft-knee gain computer; returns linear gain (reduction + makeup).
    inline float computeGain(float detector) noexcept {
        const float absVal = std::max(detector, 1.0e-5f);
        const float inputDb = 20.0f * std::log10(absVal);

        if (inputDb > m_envelopeDb) {
            m_envelopeDb = m_attackCoeff * m_envelopeDb + (1.0f - m_attackCoeff) * inputDb;
        } else {
            m_envelopeDb = m_releaseCoeff * m_envelopeDb + (1.0f - m_releaseCoeff) * inputDb;
        }

        const float halfKnee = m_kneeDb * 0.5f;
        const float diff = m_envelopeDb - m_thresholdDb;

        float targetDb = m_envelopeDb;
        if (diff < -halfKnee) {
            targetDb = m_envelopeDb;
        } else if (diff > halfKnee) {
            targetDb = m_thresholdDb + diff / m_ratio;
        } else {
            const float norm = diff + halfKnee;
            targetDb = m_envelopeDb + (1.0f / m_ratio - 1.0f) * (norm * norm) / (2.0f * m_kneeDb);
        }

        const float grDb = std::min(targetDb - m_envelopeDb, 0.0f);
        m_lastGrDb = grDb;
        return std::pow(10.0f, (grDb + m_makeupGainDb) / 20.0f);
    }

    float m_sampleRate;
    bool m_enabled;
    float m_thresholdDb;
    float m_ratio;
    float m_attackMs;
    float m_releaseMs;
    float m_kneeDb;
    float m_makeupGainDb;

    float m_envelopeDb;
    float m_attackCoeff;
    float m_releaseCoeff;
    float m_lastGrDb;
};

} // namespace maxxdsp::dsp
