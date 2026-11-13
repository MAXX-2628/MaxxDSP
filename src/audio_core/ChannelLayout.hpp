#pragma once

#include <cstdint>
#include <string_view>

namespace maxxdsp::audio {

// Standard Microsoft WAVE_FORMAT_EXTENSIBLE speaker bitmasks
namespace SpeakerMask {
    inline constexpr uint32_t FrontLeft            = 0x1;
    inline constexpr uint32_t FrontRight           = 0x2;
    inline constexpr uint32_t FrontCenter          = 0x4;
    inline constexpr uint32_t LowFrequency         = 0x8;
    inline constexpr uint32_t BackLeft             = 0x10;
    inline constexpr uint32_t BackRight            = 0x20;
    inline constexpr uint32_t FrontLeftOfCenter    = 0x40;
    inline constexpr uint32_t FrontRightOfCenter   = 0x80;
    inline constexpr uint32_t BackCenter           = 0x100;
    inline constexpr uint32_t SideLeft             = 0x200;
    inline constexpr uint32_t SideRight            = 0x400;
    inline constexpr uint32_t TopCenter            = 0x800;

    // Standard Layout Combinations
    inline constexpr uint32_t Mono    = FrontCenter;
    inline constexpr uint32_t Stereo  = FrontLeft | FrontRight;
    inline constexpr uint32_t Layout2_1 = FrontLeft | FrontRight | LowFrequency;
    inline constexpr uint32_t Layout4_1 = FrontLeft | FrontRight | BackLeft | BackRight | LowFrequency;
    inline constexpr uint32_t Layout5_1 = FrontLeft | FrontRight | FrontCenter | LowFrequency | SideLeft | SideRight;
    inline constexpr uint32_t Layout7_1 = FrontLeft | FrontRight | FrontCenter | LowFrequency | BackLeft | BackRight | SideLeft | SideRight;
}

enum class ChannelType : uint8_t {
    FrontLeft = 0,
    FrontRight,
    FrontCenter,
    LowFrequency,
    BackLeft,
    BackRight,
    SideLeft,
    SideRight,
    Unknown
};

enum class LayoutPreset : uint8_t {
    Mono = 0,
    Stereo,
    Layout2_1,
    Layout4_1,
    Layout5_1,
    Layout7_1,
    Custom
};

constexpr uint32_t getMaskForPreset(LayoutPreset preset) noexcept {
    switch (preset) {
        case LayoutPreset::Mono:      return SpeakerMask::Mono;
        case LayoutPreset::Stereo:    return SpeakerMask::Stereo;
        case LayoutPreset::Layout2_1: return SpeakerMask::Layout2_1;
        case LayoutPreset::Layout4_1: return SpeakerMask::Layout4_1;
        case LayoutPreset::Layout5_1: return SpeakerMask::Layout5_1;
        case LayoutPreset::Layout7_1: return SpeakerMask::Layout7_1;
        default:                      return SpeakerMask::Stereo;
    }
}

constexpr uint32_t getChannelCountForPreset(LayoutPreset preset) noexcept {
    switch (preset) {
        case LayoutPreset::Mono:      return 1;
        case LayoutPreset::Stereo:    return 2;
        case LayoutPreset::Layout2_1: return 3;
        case LayoutPreset::Layout4_1: return 5;
        case LayoutPreset::Layout5_1: return 6;
        case LayoutPreset::Layout7_1: return 8;
        default:                      return 2;
    }
}

constexpr std::string_view getPresetName(LayoutPreset preset) noexcept {
    switch (preset) {
        case LayoutPreset::Mono:      return "Mono (1.0)";
        case LayoutPreset::Stereo:    return "Stereo (2.0)";
        case LayoutPreset::Layout2_1: return "2.1 Surround";
        case LayoutPreset::Layout4_1: return "4.1 Surround";
        case LayoutPreset::Layout5_1: return "5.1 Surround";
        case LayoutPreset::Layout7_1: return "7.1 Surround";
        default:                      return "Custom";
    }
}

} // namespace maxxdsp::audio
