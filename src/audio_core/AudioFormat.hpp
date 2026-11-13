#pragma once

#include <cstdint>
#include <string>

namespace maxxdsp::audio {

enum class SampleFormat : uint8_t {
    Float32 = 0,
    Int16   = 1,
    Int24   = 2,
    Int32   = 3
};

struct AudioFormat {
    uint32_t sampleRate = 48000;
    uint32_t channelCount = 2;
    SampleFormat sampleFormat = SampleFormat::Float32;
    uint32_t channelMask = 0x3; // Default stereo (FL | FR)

    constexpr uint32_t bytesPerSample() const noexcept {
        switch (sampleFormat) {
            case SampleFormat::Int16:   return 2;
            case SampleFormat::Int24:   return 3;
            case SampleFormat::Int32:
            case SampleFormat::Float32: return 4;
            default:                    return 4;
        }
    }

    constexpr uint32_t bytesPerFrame() const noexcept {
        return channelCount * bytesPerSample();
    }

    constexpr uint32_t bytesForFrames(uint32_t frameCount) const noexcept {
        return frameCount * bytesPerFrame();
    }

    bool operator==(const AudioFormat& other) const noexcept = default;
};

} // namespace maxxdsp::audio
