#pragma once

#include "BiquadFilter.hpp"
#include <array>
#include <string_view>
#include <algorithm>

namespace maxxdsp::dsp {

constexpr size_t NUM_EQ_BANDS = 10;
constexpr std::array<float, NUM_EQ_BANDS> DEFAULT_EQ_FREQUENCIES = {
    31.0f, 63.0f, 125.0f, 250.0f, 500.0f, 1000.0f, 2000.0f, 4000.0f, 8000.0f, 16000.0f
};

struct ParametricBand {
    float frequency = 1000.0f;
    float gainDb = 0.0f;
    float q = 1.414f;
    FilterType filterType = FilterType::Peaking;
    bool enabled = true;
    BiquadFilter filter;

    void update(float sampleRate) noexcept {
        if (!enabled || std::abs(gainDb) < 0.01f) {
            filter.setCoefficients(BiquadCoefficients{});
        } else {
            filter.setCoefficients(BiquadCoefficients::makeFilter(
                filterType, sampleRate, frequency, q, gainDb
            ));
        }
    }

    [[nodiscard]] inline float processSample(float input) noexcept {
        if (enabled && std::abs(gainDb) >= 0.01f) {
            return filter.processSample(input);
        }
        return input;
    }

    void reset() noexcept {
        filter.reset();
    }
};

class ParametricEq {
public:
    explicit ParametricEq(float sampleRate = 48000.0f) noexcept
        : m_sampleRate(sampleRate), m_enabled(true) {
        initBands();
        recompute();
    }

    void setSampleRate(float sampleRate) noexcept {
        m_sampleRate = sampleRate;
        recompute();
    }

    void setBandGain(size_t bandIdx, float gainDb) noexcept {
        if (bandIdx < NUM_EQ_BANDS) {
            m_bands[bandIdx].gainDb = std::clamp(gainDb, -15.0f, 15.0f);
            m_bands[bandIdx].update(m_sampleRate);
        }
    }

    void setBandFrequency(size_t bandIdx, float freq) noexcept {
        if (bandIdx < NUM_EQ_BANDS) {
            m_bands[bandIdx].frequency = std::clamp(freq, 20.0f, m_sampleRate * 0.49f);
            m_bands[bandIdx].update(m_sampleRate);
        }
    }

    void setBandQ(size_t bandIdx, float q) noexcept {
        if (bandIdx < NUM_EQ_BANDS) {
            m_bands[bandIdx].q = std::clamp(q, 0.1f, 10.0f);
            m_bands[bandIdx].update(m_sampleRate);
        }
    }

    void setBandEnabled(size_t bandIdx, bool enabled) noexcept {
        if (bandIdx < NUM_EQ_BANDS) {
            m_bands[bandIdx].enabled = enabled;
            m_bands[bandIdx].update(m_sampleRate);
        }
    }

    void setEnabled(bool enabled) noexcept {
        m_enabled = enabled;
    }

    [[nodiscard]] bool isEnabled() const noexcept {
        return m_enabled;
    }

    [[nodiscard]] const ParametricBand& getBand(size_t bandIdx) const noexcept {
        return m_bands[bandIdx];
    }

    void recompute() noexcept {
        for (auto& band : m_bands) {
            band.update(m_sampleRate);
        }
    }

    void reset() noexcept {
        for (auto& band : m_bands) {
            band.reset();
        }
    }

    [[nodiscard]] inline float processSample(float sample) noexcept {
        if (!m_enabled) return sample;
        for (auto& band : m_bands) {
            sample = band.processSample(sample);
        }
        return sample;
    }

    void processBlock(float* buffer, size_t numSamples) noexcept {
        if (!m_enabled || !buffer) return;
        for (size_t i = 0; i < numSamples; ++i) {
            buffer[i] = processSample(buffer[i]);
        }
    }

    void loadPreset(std::string_view preset) noexcept {
        std::array<float, NUM_EQ_BANDS> gains{};
        if (preset == "Bass Punch") {
            gains = {5.0f, 4.0f, 2.5f, 0.5f, -1.0f, 0.0f, 1.0f, 2.0f, 2.5f, 3.0f};
        } else if (preset == "Studio Master") {
            gains = {1.5f, 1.0f, 0.5f, 0.0f, 0.0f, 0.5f, 1.0f, 1.5f, 2.0f, 2.5f};
        } else if (preset == "Vocal Clarity") {
            gains = {-2.0f, -1.0f, 0.0f, 0.5f, 1.5f, 3.0f, 3.5f, 2.0f, 1.0f, 0.5f};
        } else if (preset == "Electronic Club") {
            gains = {6.0f, 5.0f, 3.0f, 0.0f, -1.5f, 0.0f, 1.5f, 3.0f, 4.0f, 4.5f};
        } else {
            gains.fill(0.0f);
        }
        for (size_t i = 0; i < NUM_EQ_BANDS; ++i) {
            setBandGain(i, gains[i]);
        }
    }

private:
    void initBands() noexcept {
        m_bands[0] = {DEFAULT_EQ_FREQUENCIES[0], 0.0f, 1.414f, FilterType::LowShelf, true, {}};
        for (size_t i = 1; i < NUM_EQ_BANDS - 1; ++i) {
            m_bands[i] = {DEFAULT_EQ_FREQUENCIES[i], 0.0f, 1.414f, FilterType::Peaking, true, {}};
        }
        m_bands[NUM_EQ_BANDS - 1] = {DEFAULT_EQ_FREQUENCIES[NUM_EQ_BANDS - 1], 0.0f, 1.414f, FilterType::HighShelf, true, {}};
    }

    float m_sampleRate;
    bool m_enabled;
    std::array<ParametricBand, NUM_EQ_BANDS> m_bands{};
};

} // namespace maxxdsp::dsp
