#pragma once

#include <cstdint>
#include <cstddef>
#include <algorithm>
#include <vector>
#include <span>

namespace maxxdsp::audio {

class AudioBufferView {
public:
    constexpr AudioBufferView() noexcept = default;
    constexpr AudioBufferView(float* const* channelPointers, uint32_t numChannels, uint32_t numFrames) noexcept
        : m_channels(channelPointers), m_numChannels(numChannels), m_numFrames(numFrames) {}

    [[nodiscard]] constexpr uint32_t channelCount() const noexcept { return m_numChannels; }
    [[nodiscard]] constexpr uint32_t frameCount() const noexcept { return m_numFrames; }

    [[nodiscard]] constexpr float* channelData(uint32_t channel) noexcept {
        return (channel < m_numChannels) ? m_channels[channel] : nullptr;
    }

    [[nodiscard]] constexpr const float* channelData(uint32_t channel) const noexcept {
        return (channel < m_numChannels) ? m_channels[channel] : nullptr;
    }

    [[nodiscard]] constexpr std::span<float> channelSpan(uint32_t channel) noexcept {
        if (channel < m_numChannels && m_channels[channel]) {
            return {m_channels[channel], m_numFrames};
        }
        return {};
    }

    [[nodiscard]] constexpr std::span<const float> channelSpan(uint32_t channel) const noexcept {
        if (channel < m_numChannels && m_channels[channel]) {
            return {m_channels[channel], m_numFrames};
        }
        return {};
    }

    void clear() noexcept {
        for (uint32_t c = 0; c < m_numChannels; ++c) {
            if (m_channels[c]) {
                std::fill_n(m_channels[c], m_numFrames, 0.0f);
            }
        }
    }

    void copyFrom(const AudioBufferView& src) noexcept {
        const uint32_t chans = std::min(m_numChannels, src.m_numChannels);
        const uint32_t frames = std::min(m_numFrames, src.m_numFrames);
        for (uint32_t c = 0; c < chans; ++c) {
            std::copy_n(src.channelData(c), frames, channelData(c));
        }
    }

    void addFrom(const AudioBufferView& src, float gain = 1.0f) noexcept {
        const uint32_t chans = std::min(m_numChannels, src.m_numChannels);
        const uint32_t frames = std::min(m_numFrames, src.m_numFrames);
        for (uint32_t c = 0; c < chans; ++c) {
            const float* srcPtr = src.channelData(c);
            float* dstPtr = channelData(c);
            for (uint32_t i = 0; i < frames; ++i) {
                dstPtr[i] += srcPtr[i] * gain;
            }
        }
    }

    void applyGain(float gain) noexcept {
        for (uint32_t c = 0; c < m_numChannels; ++c) {
            float* ptr = channelData(c);
            for (uint32_t i = 0; i < m_numFrames; ++i) {
                ptr[i] *= gain;
            }
        }
    }

private:
    float* const* m_channels = nullptr;
    uint32_t m_numChannels = 0;
    uint32_t m_numFrames = 0;
};

class AudioBuffer {
public:
    AudioBuffer() = default;

    AudioBuffer(uint32_t numChannels, uint32_t numFrames) {
        allocate(numChannels, numFrames);
    }

    void allocate(uint32_t numChannels, uint32_t numFrames) {
        m_numChannels = numChannels;
        m_numFrames = numFrames;
        m_data.assign(numChannels * numFrames, 0.0f);
        m_channelPointers.resize(numChannels);
        for (uint32_t c = 0; c < numChannels; ++c) {
            m_channelPointers[c] = m_data.data() + (c * numFrames);
        }
    }

    [[nodiscard]] constexpr uint32_t channelCount() const noexcept { return m_numChannels; }
    [[nodiscard]] constexpr uint32_t frameCount() const noexcept { return m_numFrames; }

    [[nodiscard]] float* channelData(uint32_t channel) noexcept {
        return (channel < m_numChannels) ? m_channelPointers[channel] : nullptr;
    }

    [[nodiscard]] const float* channelData(uint32_t channel) const noexcept {
        return (channel < m_numChannels) ? m_channelPointers[channel] : nullptr;
    }

    [[nodiscard]] AudioBufferView view() noexcept {
        return AudioBufferView(m_channelPointers.data(), m_numChannels, m_numFrames);
    }

    void clear() noexcept {
        std::fill(m_data.begin(), m_data.end(), 0.0f);
    }

private:
    uint32_t m_numChannels = 0;
    uint32_t m_numFrames = 0;
    std::vector<float> m_data;
    std::vector<float*> m_channelPointers;
};

} // namespace maxxdsp::audio
