#pragma once

#include <string>
#include <functional>
#include <memory>

namespace maxxdsp::device {

enum class DeviceEvent : uint8_t {
    DeviceAdded = 0,
    DeviceRemoved,
    DeviceStateChanged,
    DefaultDeviceChanged
};

using DeviceChangeCallback = std::function<void(DeviceEvent event, const std::wstring& deviceId)>;

class DeviceNotificationClient {
public:
    DeviceNotificationClient();
    ~DeviceNotificationClient();

    // Register callback for hardware arrival, removal, and default device changes
    bool registerCallback(DeviceChangeCallback callback);

    // Unregister notification listener
    void unregisterCallback();

    [[nodiscard]] bool isRegistered() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> m_impl;
};

} // namespace maxxdsp::device
