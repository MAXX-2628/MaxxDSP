#pragma once

#include <cmath>
#include <algorithm>
#include <cstdint>

namespace maxxdsp::dsp {

class PeakRmsDetector {
public:
    PeakRmsDetector() = default;

    void configure(float sampleRate, float releaseMs = 300.0f) noexcept {
        m_sampleRate = sampleRate;
        m_releaseCoeff = std::exp(-1.0f / (releaseMs * 0.001f * sampleRate));
        m_rmsTimeConst = std::exp(-1.0f / (0.05f * sampleRate)); // 50ms window
        reset();
    }

    void reset() noexcept {
        m_peak = 0.0f;
        m_rmsSquared = 0.0f;
    }

    inline void processSample(float in) noexcept {
        const float absVal = std::abs(in);
        if (absVal > m_peak) {
            m_peak = absVal;
        } else {
            m_peak = absVal + m_releaseCoeff * (m_peak - absVal);
        }

        const float sq = in * in;
        m_rmsSquared = sq + m_rmsTimeConst * (m_rmsSquared - sq);
    }

    void processBlock(const float* data, size_t count) noexcept {
        for (size_t i = 0; i < count; ++i) {
            processSample(data[i]);
        }
    }

    [[nodiscard]] float peak() const noexcept { return m_peak; }
    [[nodiscard]] float rms() const noexcept { return std::sqrt(std::max(0.0f, m_rmsSquared)); }

    [[nodiscard]] float peakDb() const noexcept {
        return (m_peak > 1.0e-5f) ? (20.0f * std::log10(m_peak)) : -100.0f;
    }

    [[nodiscard]] float rmsDb() const noexcept {
        const float r = rms();
        return (r > 1.0e-5f) ? (20.0f * std::log10(r)) : -100.0f;
    }

private:
    float m_sampleRate = 48000.0f;
    float m_releaseCoeff = 0.0f;
    float m_rmsTimeConst = 0.0f;
    float m_peak = 0.0f;
    float m_rmsSquared = 0.0f;
};

} // namespace maxxdsp::dsp
