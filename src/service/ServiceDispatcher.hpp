#pragma once

#include "NamedPipeServer.hpp"
#include "../routing/AudioRouterEngine.hpp"
#include "../device/DeviceEnumerator.hpp"
#include <memory>
#include <string>

namespace maxxdsp::service {

class ServiceDispatcher {
public:
    explicit ServiceDispatcher(std::wstring pipeName = std::wstring(DEFAULT_PIPE_NAME));
    ~ServiceDispatcher();

    // Start background audio router and IPC server
    bool start();

    // Stop background service
    void stop();

    [[nodiscard]] bool isRunning() const noexcept;
    [[nodiscard]] routing::AudioRouterEngine& router() noexcept;

    // Process a command (public for direct unit testing)
    [[nodiscard]] IpcMessage handleCommand(const IpcMessage& request);

private:
    std::wstring m_pipeName;
    std::unique_ptr<NamedPipeServer> m_server;
    std::unique_ptr<routing::AudioRouterEngine> m_router;
    std::unique_ptr<device::DeviceEnumerator> m_enumerator;
};

} // namespace maxxdsp::service
