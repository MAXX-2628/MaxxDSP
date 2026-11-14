#pragma once

#include <array>
#include <cmath>
#include <algorithm>

namespace maxxdsp::dsp {

constexpr size_t IR_MAX_TAPS = 256;

class Convolver {
public:
    explicit Convolver(float sampleRate = 48000.0f) noexcept
        : m_sampleRate(sampleRate),
          m_enabled(false),
          m_wetDry(0.25f),
          m_irProfile(0),
          m_tapCount(1),
          m_historyIdx(0) {
        m_taps.fill(0.0f);
        m_history.fill(0.0f);
        setProfile(0);
    }

    void setEnabled(bool enabled) noexcept {
        m_enabled = enabled;
    }

    [[nodiscard]] bool isEnabled() const noexcept {
        return m_enabled;
    }

    void setWetDry(float wetDry) noexcept {
        m_wetDry = std::clamp(wetDry, 0.0f, 1.0f);
    }

    [[nodiscard]] float getWetDry() const noexcept {
        return m_wetDry;
    }

    [[nodiscard]] int getProfile() const noexcept {
        return m_irProfile;
    }

    void setProfile(int profileId) noexcept {
        m_irProfile = profileId;
        m_taps.fill(0.0f);

        switch (profileId) {
            case 1: { // Warm Studio Room
                m_tapCount = 128;
                float decay = 0.94f;
                float amp = 0.5f;
                m_taps[0] = 0.7f;
                for (size_t i = 1; i < m_tapCount; ++i) {
                    amp *= decay;
                    float sign = ((i % 7 == 0) || (i % 11 == 0)) ? ((i % 2 == 0) ? 1.0f : -1.0f) : 0.0f;
                    m_taps[i] = sign * amp * 0.3f;
                }
                break;
            }
            case 2: { // Cinema Space
                m_tapCount = 192;
                float decay = 0.965f;
                float amp = 0.45f;
                m_taps[0] = 0.6f;
                for (size_t i = 1; i < m_tapCount; ++i) {
                    amp *= decay;
                    float sign = ((i % 5 == 0) || (i % 13 == 0) || (i % 17 == 0)) ? ((i % 3 == 0) ? 1.0f : -1.0f) : 0.0f;
                    m_taps[i] = sign * amp * 0.25f;
                }
                break;
            }
            case 3: { // Subwoofer Room Match
                m_tapCount = 64;
                float decay = 0.91f;
                float amp = 0.6f;
                m_taps[0] = 0.8f;
                for (size_t i = 1; i < m_tapCount; ++i) {
                    amp *= decay;
                    float sign = (i % 8 == 0) ? -0.35f : (i % 16 == 0 ? 0.2f : 0.0f);
                    m_taps[i] = sign * amp;
                }
                break;
            }
            default: { // Flat identity
                m_tapCount = 1;
                m_taps[0] = 1.0f;
                break;
            }
        }

        float sumSq = 0.0f;
        for (size_t i = 0; i < m_tapCount; ++i) {
            sumSq += m_taps[i] * m_taps[i];
        }
        if (sumSq > 0.0001f) {
            const float norm = 1.0f / std::sqrt(sumSq);
            for (size_t i = 0; i < m_tapCount; ++i) {
                m_taps[i] *= norm * 0.95f;
            }
        }
    }

    void reset() noexcept {
        m_history.fill(0.0f);
        m_historyIdx = 0;
    }

    [[nodiscard]] inline float processSample(float input) noexcept {
        if (!m_enabled || m_wetDry <= 0.001f) {
            return input;
        }

        m_history[m_historyIdx] = input;

        float convOut = 0.0f;
        size_t readIdx = m_historyIdx;

        for (size_t i = 0; i < m_tapCount; ++i) {
            convOut += m_history[readIdx] * m_taps[i];
            readIdx = (readIdx == 0) ? (IR_MAX_TAPS - 1) : (readIdx - 1);
        }

        m_historyIdx = (m_historyIdx + 1) % IR_MAX_TAPS;

        const float wet = std::clamp(m_wetDry, 0.0f, 1.0f);
        const float dry = 1.0f - wet;
        return input * dry + convOut * wet;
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
    float m_wetDry;
    int m_irProfile;
    size_t m_tapCount;
    size_t m_historyIdx;
    std::array<float, IR_MAX_TAPS> m_taps{};
    std::array<float, IR_MAX_TAPS> m_history{};
};

} // namespace maxxdsp::dsp
