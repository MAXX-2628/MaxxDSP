#pragma once

#include "BiquadFilter.hpp"
#include <cmath>

namespace maxxdsp::dsp {

enum class CrossoverOrder : uint8_t {
    SecondOrder = 2, // 12 dB/oct (LR2)
    FourthOrder = 4  // 24 dB/oct (LR4)
};

class LinkwitzRileyCrossover {
public:
    LinkwitzRileyCrossover() = default;

    void configure(float sampleRate, float crossoverFreq, CrossoverOrder order = CrossoverOrder::FourthOrder) {
        m_sampleRate = sampleRate;
        m_crossoverFreq = crossoverFreq;
        m_order = order;
        updateFilters();
    }

    void reset() noexcept {
        m_lp1.reset();
        m_lp2.reset();
        m_hp1.reset();
        m_hp2.reset();
    }

    // Process a single sample, splitting into low and high bands
    inline void processSample(float in, float& outLow, float& outHigh) noexcept {
        if (m_order == CrossoverOrder::FourthOrder) {
            // Cascade of two 2nd-order Butterworth filters
            outLow = m_lp2.processSample(m_lp1.processSample(in));
            outHigh = m_hp2.processSample(m_hp1.processSample(in));
        } else {
            outLow = m_lp1.processSample(in);
            outHigh = m_hp1.processSample(in);
        }
    }

    // Process block into separate low and high output buffers
    void processBlock(const float* in, float* outLow, float* outHigh, size_t count) noexcept {
        for (size_t i = 0; i < count; ++i) {
            processSample(in[i], outLow[i], outHigh[i]);
        }
    }

private:
    void updateFilters() {
        constexpr float butterworthQ = 0.70710678f; // 1 / sqrt(2)
        const auto lpCoeffs = BiquadCoefficients::makeFilter(FilterType::Lowpass, m_sampleRate, m_crossoverFreq, butterworthQ);
        const auto hpCoeffs = BiquadCoefficients::makeFilter(FilterType::Highpass, m_sampleRate, m_crossoverFreq, butterworthQ);

        m_lp1.setCoefficients(lpCoeffs);
        m_lp2.setCoefficients(lpCoeffs);
        m_hp1.setCoefficients(hpCoeffs);
        m_hp2.setCoefficients(hpCoeffs);
    }

    float m_sampleRate = 48000.0f;
    float m_crossoverFreq = 80.0f;
    CrossoverOrder m_order = CrossoverOrder::FourthOrder;

    BiquadFilter m_lp1;
    BiquadFilter m_lp2;
    BiquadFilter m_hp1;
    BiquadFilter m_hp2;
};

} // namespace maxxdsp::dsp
