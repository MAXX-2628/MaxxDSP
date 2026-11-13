#pragma once

#include <string>
#include <vector>
#include <cstdint>
#include <memory>

namespace maxxdsp::device {

enum class EndpointState : uint32_t {
    Active     = 0x1,
    Disabled   = 0x2,
    NotPresent = 0x4,
    Unplugged  = 0x8,
    All        = 0xF
};

struct AudioDeviceInfo {
    std::wstring id;
    std::wstring friendlyName;
    std::wstring description;
    EndpointState state = EndpointState::Active;
    bool isDefaultPlayback = false;
    uint32_t sampleRate = 0;
    uint32_t channelCount = 0;
    uint32_t bitDepth = 0;
};

class DeviceEnumerator {
public:
    DeviceEnumerator();
    ~DeviceEnumerator();

    // Enumerate active or all Windows audio render endpoints
    [[nodiscard]] std::vector<AudioDeviceInfo> enumerateRenderDevices(EndpointState stateMask = EndpointState::Active);

    // Get default render endpoint
    [[nodiscard]] AudioDeviceInfo getDefaultRenderDevice();

    // Set default render endpoint (system-wide for Console, Multimedia, Communications)
    bool setDefaultPlaybackEndpoint(const std::wstring& endpointId);

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace maxxdsp::device
