#pragma once

#include "BiquadFilter.hpp"
#include <cmath>
#include <algorithm>

namespace maxxdsp::dsp {

class DynamicBass {
public:
    explicit DynamicBass(float sampleRate = 48000.0f) noexcept
        : m_sampleRate(sampleRate),
          m_enabled(true),
          m_frequency(80.0f),
          m_intensity(0.5f),
          m_dynamicClamp(0.8f),
          m_envelope(0.0f),
          m_attackCoeff(0.0f),
          m_releaseCoeff(0.0f) {
        recompute();
    }

    void setSampleRate(float sampleRate) noexcept {
        m_sampleRate = sampleRate;
        recompute();
    }

    void setParameters(float frequency, float intensity) noexcept {
        m_frequency = std::clamp(frequency, 40.0f, 160.0f);
        m_intensity = std::clamp(intensity, 0.0f, 1.0f);
        recompute();
    }

    void setEnabled(bool enabled) noexcept {
        m_enabled = enabled;
    }

    [[nodiscard]] bool isEnabled() const noexcept {
        return m_enabled;
    }

    [[nodiscard]] float getIntensity() const noexcept {
        return m_intensity;
    }

    [[nodiscard]] float getFrequency() const noexcept {
        return m_frequency;
    }

    void recompute() noexcept {
        // Bandpass at target sub-harmonic base
        m_bpFilter.setCoefficients(BiquadCoefficients::makeFilter(
            FilterType::Bandpass, m_sampleRate, m_frequency, 1.0f, 0.0f
        ));

        // Highpass at 25 Hz to eliminate sub-rumble and DC offset
        m_hpFilter.setCoefficients(BiquadCoefficients::makeFilter(
            FilterType::Highpass, m_sampleRate, 25.0f, 0.7071f, 0.0f
        ));

        // 10ms attack, 80ms release ballistics
        const float attSamples = std::max(10.0f * 0.001f * m_sampleRate, 1.0f);
        const float relSamples = std::max(80.0f * 0.001f * m_sampleRate, 1.0f);
        m_attackCoeff = std::exp(-1.0f / attSamples);
        m_releaseCoeff = std::exp(-1.0f / relSamples);
    }

    void reset() noexcept {
        m_bpFilter.reset();
        m_hpFilter.reset();
        m_envelope = 0.0f;
    }

    [[nodiscard]] inline float processSample(float input) noexcept {
        if (!m_enabled || m_intensity <= 0.001f) {
            return input;
        }

        // 1. Extract bass fundamental band
        const float bass = m_bpFilter.processSample(input);

        // 2. Track envelope for dynamic clamp
        const float absVal = std::abs(bass);
        if (absVal > m_envelope) {
            m_envelope = m_attackCoeff * m_envelope + (1.0f - m_attackCoeff) * absVal;
        } else {
            m_envelope = m_releaseCoeff * m_envelope + (1.0f - m_releaseCoeff) * absVal;
        }

        const float dynGain = (m_envelope > m_dynamicClamp)
            ? std::max(m_dynamicClamp / m_envelope, 0.2f)
            : 1.0f;

        // 3. Chebyshev harmonic synthesis (2nd + 3rd harmonics + tanh saturation)
        const float drive = std::clamp(bass * 2.0f, -2.0f, 2.0f);
        const float h2 = 2.0f * drive * drive - 1.0f;
        const float h3 = 4.0f * drive * drive * drive - 3.0f * drive;
        const float harmonics = std::tanh(0.6f * h2 + 0.4f * h3);

        // 4. DC cleaning
        const float cleanHarmonics = m_hpFilter.processSample(harmonics);

        // 5. Output mix
        return input + cleanHarmonics * (m_intensity * dynGain * 0.5f);
    }

    void processBlock(float* buffer, size_t numSamples) noexcept {
        if (!m_enabled || !buffer) return;
        for (size_t i = 0; i < numSamples; ++i) {
            buffer[i] = processSample(buffer[i]);
        }
    }

private:
    float m_sampleRate;
    bool m_enabled;
    float m_frequency;
    float m_intensity;
    float m_dynamicClamp;
    float m_envelope;
    float m_attackCoeff;
    float m_releaseCoeff;

    BiquadFilter m_bpFilter;
    BiquadFilter m_hpFilter;
};

} // namespace maxxdsp::dsp
