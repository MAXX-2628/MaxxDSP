#pragma once

#include <cstdint>
#include <string>
#include <vector>
#include <algorithm>

namespace maxxdsp::routing {

class MixBus {
public:
    explicit MixBus(uint32_t channelCount, std::string name = "Bus")
        : m_channelCount(channelCount), m_name(std::move(name)) {}

    [[nodiscard]] uint32_t channelCount() const noexcept { return m_channelCount; }
    [[nodiscard]] const std::string& name() const noexcept { return m_name; }

    void setGain(float linearGain) noexcept { m_gain = std::max(0.0f, linearGain); }
    [[nodiscard]] float gain() const noexcept { return m_gain; }

    void setGainDb(float db) noexcept { m_gain = std::pow(10.0f, db / 20.0f); }
    [[nodiscard]] float gainDb() const noexcept {
        return (m_gain > 1.0e-5f) ? (20.0f * std::log10(m_gain)) : -100.0f;
    }

    void setMute(bool mute) noexcept { m_muted = mute; }
    [[nodiscard]] bool isMuted() const noexcept { return m_muted; }

    void setSolo(bool solo) noexcept { m_solo = solo; }
    [[nodiscard]] bool isSolo() const noexcept { return m_solo; }

    // Apply bus gain and mute to planar audio block in-place
    void processBlock(float* const* channels, uint32_t frameCount) const noexcept {
        if (m_muted) {
            for (uint32_t c = 0; c < m_channelCount; ++c) {
                if (channels[c]) {
                    std::fill_n(channels[c], frameCount, 0.0f);
                }
            }
            return;
        }

        if (std::abs(m_gain - 1.0f) < 1.0e-5f) {
            return; // Unity gain pass-through
        }

        for (uint32_t c = 0; c < m_channelCount; ++c) {
            float* ch = channels[c];
            if (!ch) continue;
            for (uint32_t f = 0; f < frameCount; ++f) {
                ch[f] *= m_gain;
            }
        }
    }

private:
    uint32_t m_channelCount;
    std::string m_name;
    float m_gain = 1.0f;
    bool m_muted = false;
    bool m_solo = false;
};

} // namespace maxxdsp::routing
