#pragma once

#include <cmath>
#include <cstdint>
#include <algorithm>
#include <numbers>

namespace maxxdsp::dsp {

enum class FilterType : uint8_t {
    Lowpass = 0,
    Highpass,
    Bandpass,
    Notch,
    Peaking,
    LowShelf,
    HighShelf,
    Allpass
};

struct BiquadCoefficients {
    float b0 = 1.0f;
    float b1 = 0.0f;
    float b2 = 0.0f;
    float a1 = 0.0f;
    float a2 = 0.0f;

    static BiquadCoefficients makeFilter(FilterType type, float sampleRate, float frequency, float q, float gainDb = 0.0f) noexcept {
        BiquadCoefficients coeffs;
        frequency = std::clamp(frequency, 10.0f, sampleRate * 0.495f);
        q = std::max(q, 0.01f);

        const float omega = 2.0f * static_cast<float>(std::numbers::pi) * (frequency / sampleRate);
        const float sinOmega = std::sin(omega);
        const float cosOmega = std::cos(omega);
        const float alpha = sinOmega / (2.0f * q);
        const float A = std::pow(10.0f, gainDb / 40.0f); // For shelving and peaking

        float b0 = 0.0f, b1 = 0.0f, b2 = 0.0f, a0 = 1.0f, a1 = 0.0f, a2 = 0.0f;

        switch (type) {
            case FilterType::Lowpass:
                b0 = (1.0f - cosOmega) * 0.5f;
                b1 = 1.0f - cosOmega;
                b2 = (1.0f - cosOmega) * 0.5f;
                a0 = 1.0f + alpha;
                a1 = -2.0f * cosOmega;
                a2 = 1.0f - alpha;
                break;

            case FilterType::Highpass:
                b0 = (1.0f + cosOmega) * 0.5f;
                b1 = -(1.0f + cosOmega);
                b2 = (1.0f + cosOmega) * 0.5f;
                a0 = 1.0f + alpha;
                a1 = -2.0f * cosOmega;
                a2 = 1.0f - alpha;
                break;

            case FilterType::Bandpass:
                b0 = alpha;
                b1 = 0.0f;
                b2 = -alpha;
                a0 = 1.0f + alpha;
                a1 = -2.0f * cosOmega;
                a2 = 1.0f - alpha;
                break;

            case FilterType::Notch:
                b0 = 1.0f;
                b1 = -2.0f * cosOmega;
                b2 = 1.0f;
                a0 = 1.0f + alpha;
                a1 = -2.0f * cosOmega;
                a2 = 1.0f - alpha;
                break;

            case FilterType::Peaking:
                b0 = 1.0f + alpha * A;
                b1 = -2.0f * cosOmega;
                b2 = 1.0f - alpha * A;
                a0 = 1.0f + alpha / A;
                a1 = -2.0f * cosOmega;
                a2 = 1.0f - alpha / A;
                break;

            case FilterType::LowShelf: {
                const float sqrtA = std::sqrt(A);
                const float twoSqrtAAlpha = 2.0f * sqrtA * alpha;
                b0 = A * ((A + 1.0f) - (A - 1.0f) * cosOmega + twoSqrtAAlpha);
                b1 = 2.0f * A * ((A - 1.0f) - (A + 1.0f) * cosOmega);
                b2 = A * ((A + 1.0f) - (A - 1.0f) * cosOmega - twoSqrtAAlpha);
                a0 = (A + 1.0f) + (A - 1.0f) * cosOmega + twoSqrtAAlpha;
                a1 = -2.0f * ((A - 1.0f) + (A + 1.0f) * cosOmega);
                a2 = (A + 1.0f) + (A - 1.0f) * cosOmega - twoSqrtAAlpha;
                break;
            }

            case FilterType::HighShelf: {
                const float sqrtA = std::sqrt(A);
                const float twoSqrtAAlpha = 2.0f * sqrtA * alpha;
                b0 = A * ((A + 1.0f) + (A - 1.0f) * cosOmega + twoSqrtAAlpha);
                b1 = -2.0f * A * ((A - 1.0f) + (A + 1.0f) * cosOmega);
                b2 = A * ((A + 1.0f) + (A - 1.0f) * cosOmega - twoSqrtAAlpha);
                a0 = (A + 1.0f) - (A - 1.0f) * cosOmega + twoSqrtAAlpha;
                a1 = 2.0f * ((A - 1.0f) - (A + 1.0f) * cosOmega);
                a2 = (A + 1.0f) - (A - 1.0f) * cosOmega - twoSqrtAAlpha;
                break;
            }

            case FilterType::Allpass:
                b0 = 1.0f - alpha;
                b1 = -2.0f * cosOmega;
                b2 = 1.0f + alpha;
                a0 = 1.0f + alpha;
                a1 = -2.0f * cosOmega;
                a2 = 1.0f - alpha;
                break;
        }

        const float invA0 = 1.0f / a0;
        coeffs.b0 = b0 * invA0;
        coeffs.b1 = b1 * invA0;
        coeffs.b2 = b2 * invA0;
        coeffs.a1 = a1 * invA0;
        coeffs.a2 = a2 * invA0;

        return coeffs;
    }
};

class BiquadFilter {
public:
    constexpr BiquadFilter() noexcept = default;

    void setCoefficients(const BiquadCoefficients& coeffs) noexcept {
        m_coeffs = coeffs;
    }

    void reset() noexcept {
        m_s1 = 0.0f;
        m_s2 = 0.0f;
    }

    // Direct Form II Transposed processing
    [[nodiscard]] inline float processSample(float in) noexcept {
        const float out = m_coeffs.b0 * in + m_s1;
        m_s1 = m_coeffs.b1 * in - m_coeffs.a1 * out + m_s2;
        m_s2 = m_coeffs.b2 * in - m_coeffs.a2 * out;

        // Anti-denormal flush
        if (std::abs(m_s1) < 1.0e-20f) m_s1 = 0.0f;
        if (std::abs(m_s2) < 1.0e-20f) m_s2 = 0.0f;

        return out;
    }

    void processBlock(float* data, size_t count) noexcept {
        for (size_t i = 0; i < count; ++i) {
            data[i] = processSample(data[i]);
        }
    }

private:
    BiquadCoefficients m_coeffs;
    float m_s1 = 0.0f;
    float m_s2 = 0.0f;
};

} // namespace maxxdsp::dsp
